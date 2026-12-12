// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Resources/ResourceManager.h>

#include <Wasp3D/Core/Log.h>

#include "BuiltinMeshes.h"
#include "ObjLoader.h"
#include "Platform/FileSystem.h"

#include <algorithm>
#include <limits>

namespace wasp {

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

namespace {
constexpr std::string_view kBuiltinPrefix = "builtin:";
constexpr std::string_view kDefaultMesh = "builtin:cube";

bool EndsWithNoCase(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    for (usize i = 0; i < suffix.size(); ++i) {
        char c = s[s.size() - suffix.size() + i];
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (c != suffix[i]) return false;
    }
    return true;
}
} // namespace

ResourceManager::ResourceManager() = default;
ResourceManager::~ResourceManager() = default;

void ResourceManager::SetContentDirectory(std::string_view utf8Directory) {
    m_contentDirectory.assign(utf8Directory);
    std::replace(m_contentDirectory.begin(), m_contentDirectory.end(), '\\', '/');
    if (!m_contentDirectory.empty() && m_contentDirectory.back() != '/') m_contentDirectory.push_back('/');
    m_failed.clear(); // a new directory may contain what was missing
}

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
    return true;
}

Result ResourceManager::LoadInto(const std::string& path, MeshAsset& out) {
    std::string& error = m_error;
    if (path.starts_with(kBuiltinPrefix)) {
        if (MakeBuiltinMesh(path, out)) return Result::Ok();
        error = "unknown built-in mesh '" + path + "' (builtin:cube, builtin:plane, builtin:sphere)";
        return {ErrorCode::NotFound, error.c_str()};
    }
    if (!EndsWithNoCase(path, ".obj")) {
        error = "'" + path + "': unsupported mesh format (supported: .obj)";
        return {ErrorCode::NotSupported, error.c_str()};
    }
    std::string text;
    const std::string full = m_contentDirectory + path;
    if (Result r = ReadFile(full.c_str(), text); !r.IsOk()) {
        error = "'" + full + "': " + r.Message();
        return {r.Code(), error.c_str()};
    }
    std::string parseError;
    if (Result r = ParseObj(text, out, parseError); !r.IsOk()) {
        error = "'" + path + "': " + parseError;
        return {r.Code(), error.c_str()};
    }
    return Result::Ok();
}

Result ResourceManager::LoadMesh(std::string_view rawPath, MeshHandle& out) {
    out = {};
    std::string path;
    if (!NormalizePath(rawPath.empty() ? kDefaultMesh : rawPath, path)) {
        m_error = "mesh path '" + std::string(rawPath) + "' must be relative to the content directory (no drive, no leading '/', no '..' above it)";
        return {ErrorCode::InvalidArgument, m_error.c_str()};
    }
    if (auto it = m_meshByPath.find(path); it != m_meshByPath.end()) {
        out = {it->second, m_meshes[it->second].generation};
        return Result::Ok();
    }
    if (auto it = m_failed.find(path); it != m_failed.end()) {
        m_error = it->second;
        return {ErrorCode::NotFound, m_error.c_str()};
    }

    auto mesh = std::make_unique<MeshAsset>();
    if (Result r = LoadInto(path, *mesh); !r.IsOk()) {
        WASP_LOG_ERROR("Mesh not loaded: %s", r.Message());
        m_failed.emplace(path, m_error);
        return r;
    }
    u32 index;
    if (!m_freeMeshes.empty()) {
        index = m_freeMeshes.back();
        m_freeMeshes.pop_back();
    } else {
        index = u32(m_meshes.size());
        m_meshes.emplace_back();
    }
    Slot& slot = m_meshes[index];
    slot.mesh = std::move(mesh);
    slot.path = path;
    slot.revision = 1;
    m_meshByPath.emplace(path, index);
    out = {index, slot.generation};
    return Result::Ok();
}

MeshHandle ResourceManager::AcquireMesh(std::string_view path) {
    MeshHandle handle;
    (void)LoadMesh(path, handle); // failures are logged once and cached
    return handle;
}

const MeshAsset* ResourceManager::Get(MeshHandle handle) const {
    if (!handle.IsValid() || handle.index >= m_meshes.size()) return nullptr;
    const Slot& slot = m_meshes[handle.index];
    return slot.generation == handle.generation ? slot.mesh.get() : nullptr;
}

u32 ResourceManager::Revision(MeshHandle handle) const { return IsAlive(handle) ? m_meshes[handle.index].revision : 0; }

Result ResourceManager::Reload(std::string_view rawPath) {
    std::string path;
    if (!NormalizePath(rawPath.empty() ? kDefaultMesh : rawPath, path)) return {ErrorCode::InvalidArgument, "invalid mesh path"};
    m_failed.erase(path);
    auto it = m_meshByPath.find(path);
    if (it == m_meshByPath.end()) {
        MeshHandle unused;
        return LoadMesh(path, unused); // was failed or never loaded
    }
    auto mesh = std::make_unique<MeshAsset>();
    WASP_TRY(LoadInto(path, *mesh)); // on failure the old data stays
    Slot& slot = m_meshes[it->second];
    slot.mesh = std::move(mesh);
    ++slot.revision;
    WASP_LOG_INFO("Mesh reloaded: %s", path.c_str());
    return Result::Ok();
}

void ResourceManager::Unload(MeshHandle handle) {
    if (!IsAlive(handle)) return;
    Slot& slot = m_meshes[handle.index];
    m_meshByPath.erase(slot.path);
    slot.mesh.reset();
    slot.path.clear();
    slot.revision = 0;
    if (++slot.generation == 0) slot.generation = 1;
    m_freeMeshes.push_back(handle.index);
}

u32 ResourceManager::MeshCount() const { return u32(m_meshByPath.size()); }

} // namespace wasp
