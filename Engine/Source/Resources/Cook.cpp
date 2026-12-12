// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Resources/Cook.h>

#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>
#include <Wasp3D/Scripting/ScriptHost.h>
#include <Wasp3D/Serialization/SceneBinary.h>
#include <Wasp3D/Serialization/SceneText.h>

#include "CookedAsset.h"
#include "GltfLoader.h"
#include "Platform/FileSystem.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <set>

namespace wasp {
namespace {

namespace fs = std::filesystem;

fs::path FromUtf8(std::string_view s) { return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size())); }
std::string ToUtf8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string(reinterpret_cast<const char*>(s.data()), s.size());
}

std::string Lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

// FNV-1a 64 of "<kind>:<path>": the blob's file name.
std::string BlobName(ResourceKind kind, std::string_view path) {
    u64 h = 1469598103934665603ull;
    auto mix = [&](std::string_view s) {
        for (char c : s) h = (h ^ u8(c)) * 1099511628211ull;
    };
    mix(CookedKindName(kind));
    mix(":");
    mix(path);
    char name[17];
    std::snprintf(name, sizeof(name), "%016llx", static_cast<unsigned long long>(h));
    return std::string(kCookedFolder) + "/" + name + ".wca";
}

struct Cooker {
    Engine& engine;
    std::string source, output; // ending in '/'
    CookReport& report;
    Result result;
    std::string firstError;
    std::string manifest = "wasp-cooked 1\n";
    std::set<std::string> blobs;
    std::set<std::string> consumed; // files cooked resources were built from

    void Error(std::string message) {
        WASP_LOG_ERROR("cook: %s", message.c_str());
        report.errors.push_back(std::move(message));
        if (result.IsOk()) {
            firstError = report.errors.back();
            result = {ErrorCode::InvalidArgument, firstError.c_str()};
        }
    }
    void Warning(std::string message) {
        WASP_LOG_WARNING("cook: %s", message.c_str());
        report.warnings.push_back(std::move(message));
    }

    bool Write(const std::string& relative, std::string_view bytes) {
        std::error_code ec;
        fs::create_directories(FromUtf8(output + relative).parent_path(), ec);
        if (Result r = WriteFileAtomic((output + relative).c_str(), bytes); !r.IsOk()) {
            Error("'" + relative + "': cannot write: " + r.Message());
            return false;
        }
        return true;
    }

    // Cooks one resource; 'required' false turns a failure into a warning.
    bool Cook(ResourceKind kind, const std::string& path, bool required) {
        std::string blob;
        std::vector<std::string> dependencies;
        if (Result r = engine.Resources().CookResource(kind, path, blob, &dependencies); !r.IsOk()) {
            const std::string message = std::string(CookedKindName(kind)) + " " + r.Message(); // the message starts with the path
            required ? Error(message) : Warning(message);
            return false;
        }
        const std::string name = BlobName(kind, path);
        if (!blobs.insert(name).second) {
            Error("blob name collision for " + std::string(CookedKindName(kind)) + " '" + path + "'");
            return false;
        }
        if (!Write(name, blob)) return false;
        consumed.insert(dependencies.begin(), dependencies.end());
        manifest += std::string(CookedKindName(kind)) + " " + name + " " + path + "\n";
        ++report.resources;
        return true;
    }

    void CookGltf(const std::string& path) {
        Cook(ResourceKind::Mesh, path, true);
        Cook(ResourceKind::Prefab, path, true);
        std::string bytes;
        if (!ReadFile((source + path).c_str(), bytes).IsOk()) return;
        const usize slash = path.rfind('/');
        const std::string folder = slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
        GltfFileReader reader = [&](std::string_view uri, std::string& out) {
            std::string normalized;
            if (!ResourceManager::NormalizePath(folder + std::string(uri), normalized))
                return Result(ErrorCode::InvalidArgument, "path leaves the content directory");
            return ReadFile((source + normalized).c_str(), out);
        };
        GltfSceneInfo info;
        std::string error;
        if (!ParseGltfScene(bytes, reader, info, error).IsOk()) return; // already reported by the prefab cook
        for (usize m = 0; m < info.meshes.size(); ++m) {
            const std::string mesh = path + "#mesh=" + std::to_string(m);
            Cook(ResourceKind::Mesh, mesh, false);
            for (const GltfPrimitiveInfo& p : info.meshes[m].primitives)
                Cook(ResourceKind::Mesh, mesh + "&primitive=" + std::to_string(p.index), false);
        }
        for (usize k = 0; k < info.materialCount; ++k) Cook(ResourceKind::Material, path + "#material=" + std::to_string(k), false);
        for (usize i = 0; i < info.imageCount; ++i) Cook(ResourceKind::Texture, path + "#image=" + std::to_string(i), false);
    }

    void CookScene(const std::string& path) {
        Scene* scene = engine.CreateScene("cook");
        std::string bytes;
        Result r = ReadFile((source + path).c_str(), bytes);
        if (r.IsOk()) r = LoadSceneFile(*scene, (source + path).c_str());
        std::vector<u8> binary;
        if (r.IsOk()) r = SaveSceneBinary(*scene, binary);
        if (!r.IsOk()) Error("scene '" + path + "': " + r.Message());
        else if (Write(path, std::string_view(reinterpret_cast<const char*>(binary.data()), binary.size()))) ++report.scenes;
        engine.DestroyScene(scene);
    }

    void Copy(const std::string& path) {
        std::string bytes;
        if (Result r = ReadFile((source + path).c_str(), bytes); !r.IsOk()) {
            Error("'" + path + "': cannot read: " + r.Message());
            return;
        }
        if (Write(path, bytes)) ++report.copied;
    }
};

} // namespace

Result CookContent(Engine& engine, std::string_view sourceDirectory, std::string_view outputDirectory, CookReport& report) {
    report = {};
    static thread_local std::string error;
    std::error_code ec;
    const fs::path sourceRoot = fs::weakly_canonical(FromUtf8(sourceDirectory), ec);
    const fs::path outputRoot = fs::weakly_canonical(FromUtf8(outputDirectory), ec);
    if (sourceDirectory.empty() || !fs::is_directory(sourceRoot, ec)) {
        error = "cook: source directory '" + std::string(sourceDirectory) + "' does not exist";
        return {ErrorCode::NotFound, error.c_str()};
    }
    if (outputDirectory.empty()) {
        error = "cook: no output directory";
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    // The output must not be the source or inside it (it would cook its own output).
    const std::string src = ToUtf8(sourceRoot) + "/", out = ToUtf8(outputRoot) + "/";
    if (out.starts_with(src) || src.starts_with(out)) {
        error = "cook: the output directory must not contain or be inside the source directory";
        return {ErrorCode::InvalidArgument, error.c_str()};
    }

    // Stale cooked data from an earlier run goes first.
    fs::remove_all(outputRoot / kCookedFolder, ec);
    fs::remove(outputRoot / kCookedManifestName, ec);
    fs::create_directories(outputRoot, ec);

    ResourceManager& resources = engine.Resources();
    const std::string previousContent = resources.ContentDirectory();
    const bool previousAsync = resources.AsyncLoading();
    resources.SetContentDirectory(src);
    resources.SetAsyncLoading(false);

    Cooker cooker{engine, src, out, report, Result::Ok(), {}, "wasp-cooked 1\n", {}, {}};

    // Every file, sorted, so the manifest and logs are deterministic.
    std::vector<std::string> files;
    for (auto it = fs::recursive_directory_iterator(sourceRoot, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        files.push_back(ToUtf8(fs::relative(it->path(), sourceRoot, ec)));
    }
    std::sort(files.begin(), files.end());

    std::vector<std::string> scenes, buffers;
    for (const std::string& path : files) {
        const std::string lower = Lower(path);
        auto ends = [&](std::string_view e) { return lower.ends_with(e); };
        if (lower == Lower(kCookedManifestName) || lower.starts_with(Lower(kCookedFolder) + "/")) continue; // a cooked folder used as source
        if (ends(".tga") || ends(".png") || ends(".jpg") || ends(".jpeg") || ends(".ktx2")) cooker.Cook(ResourceKind::Texture, path, true);
        else if (ends(".obj")) cooker.Cook(ResourceKind::Mesh, path, true);
        else if (ends(".wmat")) cooker.Cook(ResourceKind::Material, path, true);
        else if (ends(".wav")) cooker.Cook(ResourceKind::AudioClip, path, true);
        else if (ends(".ttf") || ends(".otf") || ends(".ttc")) cooker.Cook(ResourceKind::Font, path, true);
        else if (ends(".wprefab")) cooker.Cook(ResourceKind::Prefab, path, true);
        else if (ends(".gltf") || ends(".glb")) cooker.CookGltf(path);
        else if (ends(".bin")) buffers.push_back(path); // glTF buffers: decided below
        else if (ends(".wscene")) scenes.push_back(path);
        else {
            if (engine.Scripts().HandlesFile(path)) {
                if (Result r = engine.Scripts().LoadFile(src + path); !r.IsOk())
                    cooker.Warning("script '" + path + "' did not load (" + r.Message() + "); scenes that use its behaviors will fail");
            }
            cooker.Copy(path);
        }
    }
    // A .bin that a cooked glTF read is part of it; any other .bin is data, copied.
    for (const std::string& path : buffers)
        if (!cooker.consumed.contains(path)) cooker.Copy(path);
    for (const std::string& path : scenes) cooker.CookScene(path);
    cooker.Write(kCookedManifestName, cooker.manifest);

    resources.SetContentDirectory(previousContent);
    resources.SetAsyncLoading(previousAsync);
    WASP_LOG_INFO("cook: %u resources, %u scenes, %u files copied, %u errors, %u warnings", report.resources, report.scenes,
                  report.copied, u32(report.errors.size()), u32(report.warnings.size()));
    if (!cooker.result.IsOk()) {
        error = cooker.firstError;
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    return Result::Ok();
}

} // namespace wasp
