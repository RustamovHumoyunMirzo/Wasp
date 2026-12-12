// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// ResourceManager (ADR 0014, 0015): turns the asset paths stored in object
// fields (MeshObject::mesh, MeshObject::material, ...) into loaded, cached data
// behind generational handles.
//
// Paths are the strings scenes save, so they mean the same on every platform:
//   "builtin:cube" ...      engine-provided data (see Docs/Architecture/Resources.md)
//   "Meshes/crate.obj"      relative to the content directory, '/' separators;
//                           absolute paths and ".." that leave it are refused
//
// Kinds: MeshAsset (.obj), TextureAsset (.tga), MaterialAsset (.wmat).
// Each path is loaded at most once per kind. Request() is asynchronous (a
// background thread reads and decodes; Update() publishes results on the
// engine thread, called by Engine::Tick); Load() is synchronous. A failed load
// is remembered and logged once, until Reload. Call from the engine thread only.
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Math.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/MeshAsset.h>

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace wasp {

// RGBA8, rows top to bottom, tightly packed; mips[0] is full size, each next
// level halves (at least 1) down to 1x1.
struct TextureAsset {
    u32 width = 0;
    u32 height = 0;
    bool srgb = true; // color data; false for data textures (normal maps, masks)
    std::vector<std::vector<u8>> mips;
};

// Text file (.wmat), see Docs/Architecture/Resources.md.
struct MaterialAsset {
    Color baseColor{1.f, 1.f, 1.f, 1.f}; // multiplies the object color and the texture
    std::string baseTexture;             // texture path; empty: white
};

enum class ResourceKind : u8 { Mesh, Texture, Material, Count };
enum class LoadState : u8 { None, Loading, Ready, Failed };

template <class Asset>
struct ResourceKindOf;
template <> struct ResourceKindOf<MeshAsset> { static constexpr ResourceKind kKind = ResourceKind::Mesh; };
template <> struct ResourceKindOf<TextureAsset> { static constexpr ResourceKind kKind = ResourceKind::Texture; };
template <> struct ResourceKindOf<MaterialAsset> { static constexpr ResourceKind kKind = ResourceKind::Material; };

template <class Asset>
struct ResourceHandle {
    u32 index = 0;
    u32 generation = 0;
    constexpr bool IsValid() const { return generation != 0; }
    friend constexpr bool operator==(ResourceHandle, ResourceHandle) = default;
};
using MeshHandle = ResourceHandle<MeshAsset>;
using TextureHandle = ResourceHandle<TextureAsset>;
using MaterialHandle = ResourceHandle<MaterialAsset>;

class WASP_API ResourceManager : NonCopyable {
public:
    ResourceManager();
    ~ResourceManager(); // waits for the loader thread

    // UTF-8 folder that relative asset paths resolve against (default: the
    // working directory). Does not unload what is loaded already.
    void SetContentDirectory(std::string_view utf8Directory);
    const std::string& ContentDirectory() const { return m_contentDirectory; }
    // Off: Request() loads synchronously (deterministic tools and tests).
    void SetAsyncLoading(bool enabled) { m_async = enabled; }
    bool AsyncLoading() const { return m_async; }

    // Starts loading if needed and returns the handle at once (Loading state).
    // Invalid handle only for malformed paths. Empty path: the kind's default.
    template <class A>
    ResourceHandle<A> Request(std::string_view path) {
        const RawHandle h = RequestRaw(ResourceKindOf<A>::kKind, path, false, nullptr);
        return {h.index, h.generation};
    }
    // Loads now (waits for a pending background load of the same path).
    template <class A>
    Result Load(std::string_view path, ResourceHandle<A>& out) {
        Result result;
        const RawHandle h = RequestRaw(ResourceKindOf<A>::kKind, path, true, &result);
        out = {h.index, h.generation};
        return result;
    }
    // Null unless Ready.
    template <class A>
    const A* Get(ResourceHandle<A> h) const {
        return static_cast<const A*>(GetRaw(ResourceKindOf<A>::kKind, {h.index, h.generation}));
    }
    template <class A>
    LoadState State(ResourceHandle<A> h) const { return StateRaw(ResourceKindOf<A>::kKind, {h.index, h.generation}); }
    // Increments whenever the data behind the handle changes (load, Reload).
    template <class A>
    u32 Revision(ResourceHandle<A> h) const { return RevisionRaw(ResourceKindOf<A>::kKind, {h.index, h.generation}); }
    template <class A>
    bool IsAlive(ResourceHandle<A> h) const { return Get(h) != nullptr; }
    // Frees the data; the handle and every copy of it become invalid.
    template <class A>
    void Unload(ResourceHandle<A> h) { UnloadRaw(ResourceKindOf<A>::kKind, {h.index, h.generation}); }
    // Ready resources of a kind.
    template <class A>
    u32 Count() const { return CountRaw(ResourceKindOf<A>::kKind); }

    // Re-reads every kind loaded (or failed) under 'path', synchronously. Handles
    // stay the same, revisions increment; on failure the previous data stays.
    Result Reload(std::string_view path);
    // Publishes finished background loads (engine thread, once per tick).
    void Update();
    // Finishes every pending load, then publishes them.
    void WaitForAll();
    u32 PendingCount() const;

    // Convenience for the common mesh calls (also used by the C ABI).
    Result LoadMesh(std::string_view path, MeshHandle& out) { return Load(path, out); }
    MeshHandle AcquireMesh(std::string_view path) { return Request<MeshAsset>(path); }
    const MeshAsset* Get(MeshHandle h) const { return Get<MeshAsset>(h); }
    u32 MeshCount() const { return Count<MeshAsset>(); }

    // "Meshes\\a.obj" -> "Meshes/a.obj"; false for paths that leave the content directory.
    static bool NormalizePath(std::string_view path, std::string& out);

private:
    struct RawHandle {
        u32 index = 0;
        u32 generation = 0;
    };
    struct Loader;

    RawHandle RequestRaw(ResourceKind kind, std::string_view path, bool wait, Result* result);
    const void* GetRaw(ResourceKind kind, RawHandle h) const;
    LoadState StateRaw(ResourceKind kind, RawHandle h) const;
    u32 RevisionRaw(ResourceKind kind, RawHandle h) const;
    void UnloadRaw(ResourceKind kind, RawHandle h);
    u32 CountRaw(ResourceKind kind) const;

    struct Slot;
    struct Pool;
    Pool& PoolOf(ResourceKind kind);
    const Pool& PoolOf(ResourceKind kind) const;
    const Slot* Find(ResourceKind kind, RawHandle h) const;

    std::string m_contentDirectory;
    bool m_async = true;
    std::unique_ptr<Pool[]> m_pools;
    std::unique_ptr<Loader> m_loader;
    u64 m_nextTicket = 1;
    std::string m_error; // backs the last Result message
};

} // namespace wasp
