// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// ResourceManager (ADR 0014): turns the asset paths stored in object fields
// (MeshObject::mesh, ...) into loaded, cached data behind generational handles.
//
// Paths are the strings scenes save, so they must mean the same on every
// platform and machine:
//   "builtin:cube" | "builtin:plane" | "builtin:sphere"   engine-provided meshes
//   "Meshes/crate.obj"     relative to the content directory, '/' separators;
//                          absolute paths and ".." that leave the directory are refused
// Each path is loaded at most once; a failed load is remembered (and logged
// once) until Reload. Loading is synchronous for now (async streaming: later).
// Not thread-safe: use it from the thread that ticks the engine.
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/MeshAsset.h>

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace wasp {

struct MeshHandle {
    u32 index = 0;
    u32 generation = 0;
    constexpr bool IsValid() const { return generation != 0; }
    friend constexpr bool operator==(MeshHandle, MeshHandle) = default;
};

class WASP_API ResourceManager : NonCopyable {
public:
    ResourceManager();
    ~ResourceManager();

    // UTF-8 folder that relative asset paths resolve against (default: the
    // working directory). Does not unload what is loaded already.
    void SetContentDirectory(std::string_view utf8Directory);
    const std::string& ContentDirectory() const { return m_contentDirectory; }

    // Loads (or finds) the mesh. Empty path means "builtin:cube" (MeshObject default).
    Result LoadMesh(std::string_view path, MeshHandle& out);
    // Same, for per-frame use: no Result, failures are logged once and give an invalid handle.
    MeshHandle AcquireMesh(std::string_view path);

    // Null for invalid or unloaded handles.
    const MeshAsset* Get(MeshHandle handle) const;
    // Increments whenever the data behind the handle changes (Reload).
    u32 Revision(MeshHandle handle) const;
    bool IsAlive(MeshHandle handle) const { return Get(handle) != nullptr; }

    // Re-reads a loaded (or failed) path from disk. The handle stays the same,
    // its revision increments, so renderers re-upload.
    Result Reload(std::string_view path);
    // Frees the data; the handle and any copy of it become invalid.
    void Unload(MeshHandle handle);

    u32 MeshCount() const; // loaded meshes

    // "Meshes\\a.obj" -> "Meshes/a.obj"; false for paths that leave the content directory.
    static bool NormalizePath(std::string_view path, std::string& out);

private:
    struct Slot {
        std::unique_ptr<MeshAsset> mesh;
        std::string path;
        u32 generation = 1;
        u32 revision = 0;
    };
    Result LoadInto(const std::string& path, MeshAsset& out);

    std::string m_contentDirectory;
    std::vector<Slot> m_meshes;
    std::vector<u32> m_freeMeshes;
    std::unordered_map<std::string, u32> m_meshByPath;
    std::unordered_map<std::string, std::string> m_failed; // path -> message (log once)
    std::string m_error; // backs the last Result message
};

} // namespace wasp
