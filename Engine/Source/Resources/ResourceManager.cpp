// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Resources/ResourceManager.h>

#include <Wasp3D/Core/Log.h>

#include "AudioLoader.h"
#include "CookedAsset.h"
#include "BuiltinMeshes.h"
#include "FontLoader.h"
#include "GltfLoader.h"
#include "Ktx2Loader.h"
#include "TextureTranscode.h"
#include "Prefab/PrefabFlatten.h"
#include "MaterialLoader.h"
#include "ObjLoader.h"
#include "Platform/FileSystem.h"
#include "TextureLoader.h"

#include <algorithm>
#include <condition_variable>
#include <unordered_map>
#include <deque>
#include <limits>
#include <mutex>
#include <span>
#include <thread>
#include <cmath>
#include <utility>

namespace wasp {

void MeshAsset::ComputeTangents(usize firstIndex) {
    if (firstIndex >= indices.size()) return;
    u32 lo = ~0u, hi = 0;
    for (usize i = firstIndex; i < indices.size(); ++i) lo = std::min(lo, indices[i]), hi = std::max(hi, indices[i]);
    std::vector<f32> tan(usize(hi - lo + 1) * 3, 0.f), bit(usize(hi - lo + 1) * 3, 0.f);
    for (usize t = firstIndex; t + 2 < indices.size(); t += 3) {
        const MeshVertex& a = vertices[indices[t]];
        const MeshVertex& b = vertices[indices[t + 1]];
        const MeshVertex& c = vertices[indices[t + 2]];
        const f32 e1[3] = {b.position[0] - a.position[0], b.position[1] - a.position[1], b.position[2] - a.position[2]};
        const f32 e2[3] = {c.position[0] - a.position[0], c.position[1] - a.position[1], c.position[2] - a.position[2]};
        const f32 du1 = b.uv[0] - a.uv[0], dv1 = b.uv[1] - a.uv[1], du2 = c.uv[0] - a.uv[0], dv2 = c.uv[1] - a.uv[1];
        const f32 det = du1 * dv2 - du2 * dv1;
        if (std::fabs(det) < 1e-12f) continue;
        const f32 r = 1.f / det;
        for (int k = 0; k < 3; ++k) {
            const f32 tk = (e1[k] * dv2 - e2[k] * dv1) * r, bk = (e2[k] * du1 - e1[k] * du2) * r;
            for (int v = 0; v < 3; ++v) {
                tan[usize(indices[t + usize(v)] - lo) * 3 + usize(k)] += tk;
                bit[usize(indices[t + usize(v)] - lo) * 3 + usize(k)] += bk;
            }
        }
    }
    for (u32 i = lo; i <= hi; ++i) {
        MeshVertex& v = vertices[i];
        const f32* n = v.normal;
        f32* t = &tan[usize(i - lo) * 3];
        // Gram-Schmidt against the normal.
        f32 d = n[0] * t[0] + n[1] * t[1] + n[2] * t[2];
        f32 o[3] = {t[0] - n[0] * d, t[1] - n[1] * d, t[2] - n[2] * d};
        f32 len = std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
        if (len < 1e-8f) { // no usable UVs: any perpendicular axis
            const f32 axis[3] = {std::fabs(n[0]) < 0.9f ? 1.f : 0.f, std::fabs(n[0]) < 0.9f ? 0.f : 1.f, 0.f};
            d = n[0] * axis[0] + n[1] * axis[1] + n[2] * axis[2];
            for (int k = 0; k < 3; ++k) o[k] = axis[k] - n[k] * d;
            len = std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
        }
        for (int k = 0; k < 3; ++k) v.tangent[k] = len > 0.f ? o[k] / len : (k == 0 ? 1.f : 0.f);
        const f32* bt = &bit[usize(i - lo) * 3];
        const f32 cross[3] = {n[1] * v.tangent[2] - n[2] * v.tangent[1], n[2] * v.tangent[0] - n[0] * v.tangent[2], n[0] * v.tangent[1] - n[1] * v.tangent[0]};
        v.tangent[3] = cross[0] * bt[0] + cross[1] * bt[1] + cross[2] * bt[2] < 0.f ? -1.f : 1.f;
    }
}

void MeshAsset::ComputeBounds() {
    if (vertices.empty()) {
        for (int i = 0; i < 3; ++i) boundsMin[i] = boundsMax[i] = 0.f;
        return;
    }
    for (int i = 0; i < 3; ++i) {
        boundsMin[i] = std::numeric_limits<f32>::max();
        boundsMax[i] = std::numeric_limits<f32>::lowest();
    }
    for (const MeshVertex& v : vertices)
        for (int i = 0; i < 3; ++i) {
            boundsMin[i] = std::min(boundsMin[i], v.position[i]);
            boundsMax[i] = std::max(boundsMax[i], v.position[i]);
        }
}

// cooked.manifest, parsed: "<kind>:<path>" -> blob path relative to the content directory.
struct CookedContentIndex {
    std::unordered_map<std::string, std::string> blobs;
};

namespace {

constexpr std::string_view kBuiltinPrefix = "builtin:";

std::string CookedKey(ResourceKind kind, std::string_view path) { return CookedKindName(kind) + std::string(":") + std::string(path); }
constexpr const char* kKindNames[] = {"mesh", "texture", "material", "audio clip", "font", "prefab"};
constexpr const char* kKindTitles[] = {"Mesh", "Texture", "Material", "Audio clip", "Font", "Prefab"};
// What an empty path means per kind (empty: no default, the request fails).
constexpr std::string_view kDefaults[] = {"builtin:cube", "builtin:white", "builtin:default", "builtin:silence", "", ""};
static_assert(std::size(kKindNames) == usize(ResourceKind::Count) && std::size(kDefaults) == usize(ResourceKind::Count));

bool EndsWithNoCase(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    for (usize i = 0; i < suffix.size(); ++i) {
        char c = s[s.size() - suffix.size() + i];
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (c != suffix[i]) return false;
    }
    return true;
}

// Outcome of one load; built on any thread, installed on the engine thread.
struct LoadOutput {
    std::shared_ptr<void> data;
    ErrorCode code = ErrorCode::Ok;
    std::string error;
    std::vector<std::string> dependencies; // other files the data was built from (normalized paths)
};

template <class A>
LoadOutput Finish(std::shared_ptr<A> asset, Result r, const std::string& error) {
    LoadOutput out;
    if (r.IsOk()) out.data = std::move(asset);
    else {
        out.code = r.Code();
        out.error = error.empty() ? std::string(r.Message()) : error;
    }
    return out;
}

LoadOutput Fail(ErrorCode code, std::string message) {
    LoadOutput out;
    out.code = code;
    out.error = std::move(message);
    return out;
}

// Everything one load needs; lives on the thread doing the load.
struct LoadContext {
    std::string path;     // normalized; may end in "#fragment"
    std::string file;     // path without the fragment
    std::string fragment; // after '#', or empty
    std::string root;     // content directory ("" or ending in '/')
    const CookedContentIndex* cooked = nullptr;
    std::vector<std::string> dependencies;

    // Reads another file by its content-relative path, confined to the content
    // directory, and records it as a dependency.
    Result Read(std::string_view relative, std::string& out, std::string* normalizedOut = nullptr) {
        std::string normalized;
        if (relative.starts_with(kBuiltinPrefix) || !ResourceManager::NormalizePath(relative, normalized))
            return {ErrorCode::InvalidArgument, "path must be relative and stay inside the content directory"};
        if (std::find(dependencies.begin(), dependencies.end(), normalized) == dependencies.end()) dependencies.push_back(normalized);
        if (normalizedOut) *normalizedOut = normalized;
        return ReadFile((root + normalized).c_str(), out);
    }
};

// Per kind: built-in names, file extensions (lower case) and the decoder.
bool MakeBuiltin(std::string_view n, MeshAsset& a) { return MakeBuiltinMesh(n, a); }
bool MakeBuiltin(std::string_view n, TextureAsset& a) { return MakeBuiltinTexture(n, a); }
bool MakeBuiltin(std::string_view n, MaterialAsset& a) { return MakeBuiltinMaterial(n, a); }
bool MakeBuiltin(std::string_view n, AudioClipAsset& a) { return MakeBuiltinAudioClip(n, a); }
bool MakeBuiltin(std::string_view, FontAsset&) { return false; } // none yet (needs a font licensed for embedding)
bool MakeBuiltin(std::string_view, PrefabAsset&) { return false; }

bool IsGltf(std::string_view file) { return EndsWithNoCase(file, ".gltf") || EndsWithNoCase(file, ".glb"); }

// Kinds that select a part of a file after '#': glTF meshes, materials, images.
bool AcceptsFragment(ResourceKind kind, const LoadContext& ctx) {
    return (kind == ResourceKind::Mesh || kind == ResourceKind::Texture || kind == ResourceKind::Material) && IsGltf(ctx.file);
}

// "key=N&key=N" into values; false on anything else (unknown keys, bad numbers, repeats).
struct FragmentKey {
    const char* name;
    i32 value = -1;
};
bool ParseFragment(std::string_view fragment, std::span<FragmentKey> keys) {
    while (!fragment.empty()) {
        const usize amp = fragment.find('&');
        const std::string_view part = fragment.substr(0, amp);
        fragment = amp == std::string_view::npos ? std::string_view{} : fragment.substr(amp + 1);
        const usize eq = part.find('=');
        if (eq == std::string_view::npos || eq + 1 >= part.size() || part.size() - eq - 1 > 7) return false;
        FragmentKey* key = nullptr;
        for (FragmentKey& k : keys)
            if (part.substr(0, eq) == k.name) key = &k;
        if (!key || key->value >= 0) return false;
        i32 v = 0;
        for (char c : part.substr(eq + 1)) {
            if (c < '0' || c > '9') return false;
            v = v * 10 + (c - '0');
        }
        key->value = v;
    }
    return true;
}

Result FragmentError(LoadContext& ctx, std::string& e, const char* expected) {
    e = ctx.fragment.empty() ? std::string("select a part of the glTF file with ") + expected
                             : "unknown fragment '#" + ctx.fragment + "' (expected " + expected + ")";
    return {ErrorCode::InvalidArgument, e.c_str()};
}

GltfFileReader GltfReader(LoadContext& ctx) {
    // glTF buffer URIs are relative to the .gltf file.
    const usize slash = ctx.file.rfind('/');
    std::string folder = slash == std::string::npos ? std::string() : ctx.file.substr(0, slash + 1);
    return [&ctx, folder = std::move(folder)](std::string_view uri, std::string& out) -> Result {
        return ctx.Read(folder + std::string(uri), out);
    };
}

Result Parse(LoadContext& ctx, std::string_view b, MeshAsset& a, std::string& e) {
    if (EndsWithNoCase(ctx.file, ".obj")) return ParseObj(b, a, e);
    FragmentKey keys[] = {{"mesh"}, {"primitive"}}; // none: the whole scene
    if (!ParseFragment(ctx.fragment, keys) || (keys[1].value >= 0 && keys[0].value < 0))
        return FragmentError(ctx, e, "#mesh=<index> or #mesh=<index>&primitive=<index>");
    return ParseGltf(b, GltfReader(ctx), a, e, keys[0].value, keys[1].value);
}
// Encoded images: KTX2 by its identifier, anything else through stb_image.
Result DecodeImage(std::string_view b, TextureAsset& a, std::string& e) { return IsKtx2(b) ? ParseKtx2(b, a, e) : ParseImage(b, a, e); }

Result Parse(LoadContext& ctx, std::string_view b, TextureAsset& a, std::string& e) {
    if (EndsWithNoCase(ctx.file, ".tga")) return ParseTga(b, a, e);
    if (!IsGltf(ctx.file)) return DecodeImage(b, a, e);
    FragmentKey keys[] = {{"image"}};
    if (ctx.fragment.empty() || !ParseFragment(ctx.fragment, keys)) return FragmentError(ctx, e, "#image=<index>");
    std::string encoded;
    WASP_TRY(ParseGltfImage(b, GltfReader(ctx), keys[0].value, encoded, e));
    return DecodeImage(encoded, a, e);
}
Result Parse(LoadContext& ctx, std::string_view b, MaterialAsset& a, std::string& e) {
    if (!IsGltf(ctx.file)) return ParseMaterial(b, a, e);
    FragmentKey keys[] = {{"material"}};
    if (ctx.fragment.empty() || !ParseFragment(ctx.fragment, keys)) return FragmentError(ctx, e, "#material=<index>");
    GltfMaterialInfo info;
    WASP_TRY(ParseGltfMaterial(b, GltfReader(ctx), keys[0].value, info, e));
    const usize slash = ctx.file.rfind('/');
    const std::string folder = slash == std::string::npos ? std::string() : ctx.file.substr(0, slash + 1);
    // Embedded images become "<file>#image=I"; external ones are paths of their own.
    auto path = [&](const GltfTextureRef& ref, std::string& out) {
        if (ref.image >= 0) out = ctx.file + "#image=" + std::to_string(ref.image);
        else if (!ref.uri.empty() && (!ResourceManager::NormalizePath(folder + ref.uri, out) || out.starts_with(kBuiltinPrefix))) {
            e = "glTF image '" + ref.uri + "' is outside the content directory";
            return false;
        }
        return true;
    };
    if (!path(info.baseTexture, a.baseTexture) || !path(info.metallicRoughnessTexture, a.metallicRoughnessTexture) ||
        !path(info.normalTexture, a.normalTexture) || !path(info.occlusionTexture, a.occlusionTexture) ||
        !path(info.emissiveTexture, a.emissiveTexture))
        return {ErrorCode::InvalidArgument, e.c_str()};
    a.baseColor = info.baseColor;
    a.metallic = info.metallic;
    a.roughness = info.roughness;
    a.normalScale = info.normalScale;
    a.occlusionStrength = info.occlusionStrength;
    a.emissive = info.emissive;
    a.alphaMode = info.alphaMode;
    a.alphaCutoff = info.alphaCutoff;
    a.doubleSided = info.doubleSided;
    a.sampler = info.sampler;
    a.baseTransform = info.baseTexture.transform;
    a.metallicRoughnessTransform = info.metallicRoughnessTexture.transform;
    a.normalTransform = info.normalTexture.transform;
    a.occlusionTransform = info.occlusionTexture.transform;
    a.emissiveTransform = info.emissiveTexture.transform;
    return Result::Ok();
}
Result Parse(LoadContext&, std::string_view b, AudioClipAsset& a, std::string& e) { return ParseWav(b, a, e); }
Result Parse(LoadContext&, std::string_view b, FontAsset& a, std::string& e) { return ParseFont(b, a, e); }
Result Parse(LoadContext& ctx, std::string_view b, PrefabAsset& a, std::string& e) {
    PrefabSource source;
    source.read = [&ctx](std::string_view path, std::string& out, std::string& normalized) { return ctx.Read(path, out, &normalized); };
    source.gltfReader = [&ctx](std::string_view file) {
        const usize slash = file.rfind('/');
        std::string folder(slash == std::string_view::npos ? std::string_view{} : file.substr(0, slash + 1));
        return GltfFileReader([&ctx, folder = std::move(folder)](std::string_view uri, std::string& out) {
            return ctx.Read(folder + std::string(uri), out);
        });
    };
    return BuildPrefabAsset(ctx.file, b, source, a, e);
}

constexpr std::string_view kMeshExtensions[] = {".obj", ".gltf", ".glb"};
constexpr std::string_view kTextureExtensions[] = {".tga", ".png", ".jpg", ".jpeg", ".ktx2", ".gltf", ".glb"};
constexpr std::string_view kMaterialExtensions[] = {".wmat", ".gltf", ".glb"};
constexpr std::string_view kAudioExtensions[] = {".wav"};
constexpr std::string_view kFontExtensions[] = {".ttf", ".otf", ".ttc"};
constexpr std::string_view kPrefabExtensions[] = {".wprefab", ".gltf", ".glb"};
constexpr std::span<const std::string_view> kExtensions[] = {kMeshExtensions,  kTextureExtensions, kMaterialExtensions,
                                                             kAudioExtensions, kFontExtensions,    kPrefabExtensions};
static_assert(std::size(kExtensions) == usize(ResourceKind::Count));

template <class A>
LoadOutput LoadTyped(LoadContext& ctx) {
    constexpr ResourceKind kind = ResourceKindOf<A>::kKind;
    const std::string& path = ctx.path;
    auto asset = std::make_shared<A>();
    if (path.starts_with(kBuiltinPrefix)) {
        if (!MakeBuiltin(path, *asset)) return Fail(ErrorCode::NotFound, "unknown built-in " + std::string(kKindNames[usize(kind)]) + " '" + path + "'");
        LoadOutput out;
        out.data = std::move(asset);
        return out;
    }
    if (ctx.cooked) {
        if (auto it = ctx.cooked->blobs.find(CookedKey(kind, path)); it != ctx.cooked->blobs.end()) {
            std::string bytes;
            const std::string fullPath = ctx.root + it->second;
            if (Result r = ReadFile(fullPath.c_str(), bytes); !r.IsOk())
                return Fail(r.Code(), "'" + path + "': cooked blob '" + fullPath + "': " + r.Message());
            LoadOutput out;
            std::string error;
            if (Result r = ReadCookedAsset(kind, bytes, out.data, out.dependencies, error); !r.IsOk())
                return Fail(r.Code(), "'" + path + "': '" + it->second + "': " + error);
            return out;
        }
    }
    const auto& extensions = kExtensions[usize(kind)];
    if (std::none_of(extensions.begin(), extensions.end(), [&](std::string_view e) { return EndsWithNoCase(ctx.file, e); })) {
        std::string list;
        for (std::string_view e : extensions) list += (list.empty() ? "" : ", ") + std::string(e);
        return Fail(ErrorCode::NotSupported, "'" + path + "': unsupported " + kKindNames[usize(kind)] + " format (supported: " + list + ")");
    }
    if (!ctx.fragment.empty() && !AcceptsFragment(kind, ctx))
        return Fail(ErrorCode::NotSupported, "'" + path + "': this kind of file has no parts to select with '#'");
    if (!ctx.fragment.empty()) ctx.dependencies.push_back(ctx.file);
    std::string bytes;
    const std::string fullPath = ctx.root + ctx.file;
    if (Result r = ReadFile(fullPath.c_str(), bytes); !r.IsOk()) return Fail(r.Code(), "'" + fullPath + "': " + r.Message());
    std::string error;
    const Result r = Parse(ctx, bytes, *asset, error);
    if (!r.IsOk()) error = "'" + path + "': " + (error.empty() ? std::string(r.Message()) : error);
    LoadOutput out = Finish(std::move(asset), r, error);
    out.dependencies = std::move(ctx.dependencies);
    return out;
}

// Pure: reads and decodes. Safe on the loader thread (touches no shared state).
LoadOutput LoadAssetAsStored(ResourceKind kind, const std::string& path, const std::string& root, const CookedContentIndex* cooked) {
    LoadContext ctx;
    ctx.path = path;
    ctx.root = root;
    ctx.cooked = cooked;
    const usize hash = path.starts_with(kBuiltinPrefix) ? std::string::npos : path.find('#');
    ctx.file = path.substr(0, hash);
    if (hash != std::string::npos) ctx.fragment = path.substr(hash + 1);
    switch (kind) {
    case ResourceKind::Mesh: return LoadTyped<MeshAsset>(ctx);
    case ResourceKind::Texture: return LoadTyped<TextureAsset>(ctx);
    case ResourceKind::Material: return LoadTyped<MaterialAsset>(ctx);
    case ResourceKind::AudioClip: return LoadTyped<AudioClipAsset>(ctx);
    case ResourceKind::Font: return LoadTyped<FontAsset>(ctx);
    case ResourceKind::Prefab: return LoadTyped<PrefabAsset>(ctx);
    case ResourceKind::Count: break;
    }
    return Fail(ErrorCode::Internal, "bad resource kind");
}

// Loads, then puts textures in a format the GPU samples (textureFormats:
// TextureFormatBit mask, or kKeepTextureFormats when cooking).
LoadOutput LoadAsset(ResourceKind kind, const std::string& path, const std::string& root, const CookedContentIndex* cooked,
                     u32 textureFormats) {
    LoadOutput out = LoadAssetAsStored(kind, path, root, cooked);
    if (kind == ResourceKind::Texture && out.data) {
        std::string error;
        if (Result r = FinishTexture(*static_cast<TextureAsset*>(out.data.get()), textureFormats, error); !r.IsOk())
            return Fail(r.Code(), "'" + path + "': " + error);
    }
    return out;
}

} // namespace

struct ResourceManager::Slot {
    std::shared_ptr<void> data;
    std::string path;
    u32 generation = 1;
    u32 revision = 0;
    LoadState state = LoadState::None;
    u64 ticket = 0; // load in flight; results for other tickets are stale
    std::vector<std::string> dependencies;
};

struct ResourceManager::Pool {
    std::vector<Slot> slots;
    std::vector<u32> free;
    std::unordered_map<std::string, u32> byPath;
};

// One background thread, FIFO. Jobs carry everything they need (no shared state).
struct ResourceManager::Loader {
    struct Job {
        ResourceKind kind;
        u32 index;
        u32 generation;
        u64 ticket;
        std::string path, root;
        std::shared_ptr<const CookedContentIndex> cooked;
        u32 textureFormats;
    };
    struct Done {
        Job job;
        LoadOutput output;
    };

    std::mutex mutex;
    std::condition_variable wake, idle;
    std::deque<Job> jobs;
    std::vector<Done> done;
    usize busy = 0; // jobs taken but not finished
    bool stop = false;
    std::thread thread;

    Loader() : thread([this] { Run(); }) {}
    ~Loader() {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        wake.notify_all();
        thread.join();
    }

    void Push(Job job) {
        {
            std::lock_guard lock(mutex);
            jobs.push_back(std::move(job));
        }
        wake.notify_one();
    }

    void Run() {
        std::unique_lock lock(mutex);
        for (;;) {
            wake.wait(lock, [&] { return stop || !jobs.empty(); });
            if (stop) return;
            Job job = std::move(jobs.front());
            jobs.pop_front();
            ++busy;
            lock.unlock();
            LoadOutput output = LoadAsset(job.kind, job.path, job.root, job.cooked.get(), job.textureFormats);
            lock.lock();
            done.push_back({std::move(job), std::move(output)});
            --busy;
            if (jobs.empty() && busy == 0) idle.notify_all();
        }
    }

    void WaitIdle() {
        std::unique_lock lock(mutex);
        idle.wait(lock, [&] { return jobs.empty() && busy == 0; });
    }

    std::vector<Done> Take() {
        std::lock_guard lock(mutex);
        return std::exchange(done, {});
    }

    usize Pending() {
        std::lock_guard lock(mutex);
        return jobs.size() + busy + done.size();
    }
};

ResourceManager::ResourceManager() : m_pools(new Pool[usize(ResourceKind::Count)]) {}
ResourceManager::~ResourceManager() { m_loader.reset(); } // joins before the pools go

ResourceManager::Pool& ResourceManager::PoolOf(ResourceKind kind) { return m_pools[usize(kind)]; }
const ResourceManager::Pool& ResourceManager::PoolOf(ResourceKind kind) const { return m_pools[usize(kind)]; }

const ResourceManager::Slot* ResourceManager::Find(ResourceKind kind, RawHandle h) const {
    const Pool& pool = PoolOf(kind);
    if (h.generation == 0 || h.index >= pool.slots.size()) return nullptr;
    const Slot& slot = pool.slots[h.index];
    return slot.generation == h.generation && slot.state != LoadState::None ? &slot : nullptr;
}

void ResourceManager::SetContentDirectory(std::string_view utf8Directory) {
    m_contentDirectory.assign(utf8Directory);
    std::replace(m_contentDirectory.begin(), m_contentDirectory.end(), '\\', '/');
    if (!m_contentDirectory.empty() && m_contentDirectory.back() != '/') m_contentDirectory.push_back('/');

    m_cooked.reset();
    std::string manifest;
    const std::string manifestPath = m_contentDirectory + kCookedManifestName;
    if (!ReadFile(manifestPath.c_str(), manifest).IsOk()) return; // no cooked content
    auto index = std::make_shared<CookedContentIndex>();
    std::string error;
    if (!ParseCookedManifest(manifest, index->blobs, error)) {
        WASP_LOG_ERROR("'%s' ignored (resources load from their source files): %s", manifestPath.c_str(), error.c_str());
        return;
    }
    WASP_LOG_INFO("Cooked content: %u resources in '%s'", u32(index->blobs.size()), manifestPath.c_str());
    m_cooked = std::move(index);
}

Result ResourceManager::CookResource(ResourceKind kind, std::string_view rawPath, std::string& outBlob,
                                     std::vector<std::string>* outDependencies) {
    outBlob.clear();
    std::string path;
    if (rawPath.starts_with(kBuiltinPrefix) || !NormalizePath(rawPath, path)) {
        m_error = "cannot cook '" + std::string(rawPath) + "': not a content file path";
        return {ErrorCode::InvalidArgument, m_error.c_str()};
    }
    LoadOutput output = LoadAsset(kind, path, m_contentDirectory, nullptr, kKeepTextureFormats);
    if (!output.data) {
        m_error = std::move(output.error);
        return {output.code, m_error.c_str()};
    }
    WriteCookedAsset(kind, output.data.get(), output.dependencies, outBlob);
    if (outDependencies) *outDependencies = std::move(output.dependencies);
    return Result::Ok();
}

void ResourceManager::SetGpuTextureFormats(u32 mask) { m_gpuTextureFormats = mask | TextureFormatBit(TextureFormat::RGBA8); }

bool ResourceManager::NormalizePath(std::string_view path, std::string& out) {
    out.clear();
    if (path.starts_with(kBuiltinPrefix)) {
        out.assign(path);
        return true;
    }
    if (path.empty() || path[0] == '/' || path[0] == '\\' || path.find(':') != std::string_view::npos) return false; // absolute / drive / scheme
    std::vector<std::string_view> parts;
    usize start = 0;
    while (start <= path.size()) {
        usize end = path.find_first_of("/\\", start);
        if (end == std::string_view::npos) end = path.size();
        const std::string_view part = path.substr(start, end - start);
        if (part == "..") {
            if (parts.empty()) return false; // leaves the content directory
            parts.pop_back();
        } else if (!part.empty() && part != ".") {
            parts.push_back(part);
        }
        start = end + 1;
    }
    if (parts.empty()) return false;
    for (usize i = 0; i < parts.size(); ++i) {
        if (i) out.push_back('/');
        out.append(parts[i]);
    }
    // A glTF part fragment gets one spelling: keys in a fixed order, plain
    // numbers ("#primitive=01&mesh=0" -> "#mesh=0&primitive=1"), so every
    // spelling names the same resource (and the same cooked blob).
    if (const usize hash = out.find('#'); hash != std::string::npos) {
        FragmentKey keys[] = {{"mesh"}, {"primitive"}, {"material"}, {"image"}};
        if (ParseFragment(std::string_view(out).substr(hash + 1), keys)) {
            std::string fragment;
            for (const FragmentKey& k : keys)
                if (k.value >= 0) fragment += (fragment.empty() ? "" : "&") + std::string(k.name) + "=" + std::to_string(k.value);
            if (!fragment.empty()) out = out.substr(0, hash + 1) + fragment;
        }
    }
    return true;
}

ResourceManager::RawHandle ResourceManager::RequestRaw(ResourceKind kind, std::string_view rawPath, bool wait, Result* result) {
    if (result) *result = Result::Ok();
    std::string path;
    if (rawPath.empty() && kDefaults[usize(kind)].empty()) {
        m_error = std::string("a ") + kKindNames[usize(kind)] + " path is required (there is no default " + kKindNames[usize(kind)] + ")";
        if (result) *result = {ErrorCode::InvalidArgument, m_error.c_str()};
        return {};
    }
    if (!NormalizePath(rawPath.empty() ? kDefaults[usize(kind)] : rawPath, path)) {
        m_error = std::string(kKindNames[usize(kind)]) + " path '" + std::string(rawPath) +
                  "' must be relative to the content directory (no drive, no leading '/', no '..' above it)";
        if (result) *result = {ErrorCode::InvalidArgument, m_error.c_str()};
        return {};
    }
    Pool& pool = PoolOf(kind);
    u32 index;
    if (auto it = pool.byPath.find(path); it != pool.byPath.end()) {
        index = it->second;
    } else {
        if (!pool.free.empty()) {
            index = pool.free.back();
            pool.free.pop_back();
        } else {
            index = u32(pool.slots.size());
            pool.slots.emplace_back();
        }
        Slot& slot = pool.slots[index];
        slot.path = path;
        slot.state = LoadState::Loading;
        slot.ticket = m_nextTicket++;
        pool.byPath.emplace(path, index);
        if (m_async && !wait) {
            if (!m_loader) m_loader = std::make_unique<Loader>();
            m_loader->Push({kind, index, slot.generation, slot.ticket, path, m_contentDirectory, m_cooked, m_gpuTextureFormats});
        } else {
            LoadOutput output = LoadAsset(kind, path, m_contentDirectory, m_cooked.get(), m_gpuTextureFormats);
            Slot& s = pool.slots[index];
            s.dependencies = std::move(output.dependencies);
            if (output.data) {
                s.data = std::move(output.data);
                s.state = LoadState::Ready;
                ++s.revision;
            } else {
                s.state = LoadState::Failed;
                m_error = std::move(output.error);
                WASP_LOG_ERROR("%s not loaded: %s", kKindTitles[usize(kind)], m_error.c_str());
                if (result) *result = {output.code, m_error.c_str()};
            }
            s.ticket = 0;
        }
    }
    Slot& slot = pool.slots[index];
    if (wait && slot.state == LoadState::Loading) {
        WaitForAll();
    }
    const Slot& s = pool.slots[index];
    if (result && result->IsOk() && s.state == LoadState::Failed) {
        m_error = "'" + path + "' failed to load earlier (see log); call Reload to retry";
        *result = {ErrorCode::NotFound, m_error.c_str()};
    }
    return {index, slot.generation};
}

void ResourceManager::Update() {
    if (!m_loader) return;
    for (Loader::Done& done : m_loader->Take()) {
        Pool& pool = PoolOf(done.job.kind);
        if (done.job.index >= pool.slots.size()) continue;
        Slot& slot = pool.slots[done.job.index];
        if (slot.generation != done.job.generation || slot.ticket != done.job.ticket) continue; // unloaded or superseded
        slot.ticket = 0;
        slot.dependencies = std::move(done.output.dependencies);
        if (done.output.data) {
            slot.data = std::move(done.output.data);
            slot.state = LoadState::Ready;
            ++slot.revision;
        } else {
            slot.state = LoadState::Failed;
            WASP_LOG_ERROR("%s not loaded: %s", kKindTitles[usize(done.job.kind)], done.output.error.c_str());
        }
    }
}

void ResourceManager::WaitForAll() {
    if (!m_loader) return;
    m_loader->WaitIdle();
    Update();
}

u32 ResourceManager::PendingCount() const { return m_loader ? u32(m_loader->Pending()) : 0; }

const void* ResourceManager::GetRaw(ResourceKind kind, RawHandle h) const {
    const Slot* slot = Find(kind, h);
    return slot && slot->state == LoadState::Ready ? slot->data.get() : nullptr;
}

std::shared_ptr<const void> ResourceManager::GetSharedRaw(ResourceKind kind, RawHandle h) const {
    const Slot* slot = Find(kind, h);
    return slot && slot->state == LoadState::Ready ? slot->data : nullptr;
}

LoadState ResourceManager::StateRaw(ResourceKind kind, RawHandle h) const {
    const Slot* slot = Find(kind, h);
    return slot ? slot->state : LoadState::None;
}

u32 ResourceManager::RevisionRaw(ResourceKind kind, RawHandle h) const {
    const Slot* slot = Find(kind, h);
    return slot ? slot->revision : 0;
}

void ResourceManager::UnloadRaw(ResourceKind kind, RawHandle h) {
    if (!Find(kind, h)) return;
    Pool& pool = PoolOf(kind);
    Slot& slot = pool.slots[h.index];
    pool.byPath.erase(slot.path);
    const u32 generation = slot.generation + 1 == 0 ? 1 : slot.generation + 1;
    slot = {};
    slot.generation = generation; // a pending load for the old generation is discarded in Update
    pool.free.push_back(h.index);
}

u32 ResourceManager::CountRaw(ResourceKind kind) const {
    u32 count = 0;
    for (const Slot& slot : PoolOf(kind).slots)
        if (slot.state == LoadState::Ready) ++count;
    return count;
}

void ResourceManager::ReloadOne(ResourceKind kind, u32 index, Result& result) {
    Pool& pool = PoolOf(kind);
    const std::string path = pool.slots[index].path;
    LoadOutput output = LoadAsset(kind, path, m_contentDirectory, m_cooked.get(), m_gpuTextureFormats);
    Slot& slot = pool.slots[index];
    slot.ticket = 0; // a background load still running is now stale
    if (output.data) {
        slot.data = std::move(output.data);
        slot.dependencies = std::move(output.dependencies);
        slot.state = LoadState::Ready;
        ++slot.revision;
        WASP_LOG_INFO("Reloaded %s '%s'", kKindNames[usize(kind)], path.c_str());
    } else {
        if (!output.dependencies.empty()) slot.dependencies = std::move(output.dependencies);
        if (!slot.data) slot.state = LoadState::Failed; // otherwise the old data stays in use
        m_error = std::move(output.error);
        WASP_LOG_ERROR("%s not reloaded: %s", kKindTitles[usize(kind)], m_error.c_str());
        if (result.IsOk()) result = {output.code, m_error.c_str()};
    }
}

Result ResourceManager::Reload(std::string_view rawPath) {
    std::string path;
    if (!NormalizePath(rawPath, path)) {
        m_error = "invalid resource path '" + std::string(rawPath) + "'";
        return {ErrorCode::InvalidArgument, m_error.c_str()};
    }
    // Breadth-first over "built from" edges; each resource reloads once, after
    // everything it depends on in this wave.
    struct Item {
        ResourceKind kind;
        u32 index;
    };
    std::vector<std::string> changed{path};
    std::vector<std::string> done;
    bool found = false;
    Result result;
    for (usize next = 0; next < changed.size(); ++next) {
        const std::string current = changed[next];
        std::vector<Item> items;
        for (usize k = 0; k < usize(ResourceKind::Count); ++k) {
            const Pool& pool = PoolOf(ResourceKind(k));
            for (u32 i = 0; i < pool.slots.size(); ++i) {
                const Slot& slot = pool.slots[i];
                if (slot.state == LoadState::None || slot.path.empty()) continue;
                const bool direct = next == 0 && slot.path == current;
                const bool dependent = std::find(slot.dependencies.begin(), slot.dependencies.end(), current) != slot.dependencies.end();
                if (direct || dependent) items.push_back({ResourceKind(k), i});
            }
        }
        for (const Item& item : items) {
            const std::string slotPath = PoolOf(item.kind).slots[item.index].path;
            const std::string key = std::to_string(usize(item.kind)) + ":" + slotPath;
            if (std::find(done.begin(), done.end(), key) != done.end()) continue;
            done.push_back(key);
            found = true;
            ReloadOne(item.kind, item.index, result);
            if (std::find(changed.begin(), changed.end(), slotPath) == changed.end()) changed.push_back(slotPath);
        }
    }
    if (!found) {
        m_error = "'" + path + "' is not loaded";
        return {ErrorCode::NotFound, m_error.c_str()};
    }
    return result;
}

} // namespace wasp
