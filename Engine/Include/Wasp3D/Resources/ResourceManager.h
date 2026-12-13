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
// Kinds: MeshAsset (.obj), TextureAsset (.tga .png .jpg .ktx2), MaterialAsset (.wmat),
// AudioClipAsset (.wav), FontAsset (.ttf .otf), PrefabAsset (.wprefab .gltf .glb).
// A path may name a part of a file after '#' (ADR 0020): "Meshes/a.glb#mesh=2"
// (one glTF mesh), "#mesh=2&primitive=1", "#material=0", "#image=3".
// Each path is loaded at most once per kind. Request() is asynchronous (a
// background thread reads and decodes; Update() publishes results on the
// engine thread, called by Engine::Tick); Load() is synchronous. A failed load
// is remembered and logged once, until Reload. Call from the engine thread only.
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Math.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/MeshAsset.h>
#include <Wasp3D/Resources/PrefabAsset.h>

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace wasp {

// How a texture's levels are stored (ADR 0024). RGBA8 is 4 bytes per pixel;
// the block formats store 4x4 pixel blocks of 8 or 16 bytes, rows of blocks
// top to bottom. Ktx2Encoded never reaches a renderer: mips[0] holds a KTX2
// file (Basis Universal ETC1S/UASTC, or ASTC other than 4x4) that loading
// transcodes into a format the GPU reads; it exists so cooking can keep the
// compact source.
enum class TextureFormat : u8 {
    RGBA8,
    BC1,       // RGB (8 bytes per block)
    BC3,       // RGBA (16)
    BC4,       // R (8), always linear
    BC5,       // RG (16), always linear
    BC7,       // RGBA (16)
    ETC2_RGB,  // RGB (8)
    ETC2_RGBA, // RGBA (16)
    EAC_R11,   // R (8), always linear
    EAC_RG11,  // RG (16), always linear
    ASTC_4x4,  // RGBA (16)
    Ktx2Encoded,
    Count
};
constexpr u32 TextureFormatBit(TextureFormat f) { return 1u << u32(f); }
WASP_API const char* TextureFormatName(TextureFormat format);
// Bytes of one level of this size (Ktx2Encoded: 0, its size is the file's).
WASP_API usize TextureLevelSize(TextureFormat format, u32 width, u32 height);

// Rows top to bottom, tightly packed; mips[0] is full size, each next level
// halves (at least 1). RGBA8 textures always have the full chain down to 1x1;
// block-compressed ones have the levels their file holds, and sizes that are
// multiples of 4 (other sizes are decoded to RGBA8 at load).
struct TextureAsset {
    u32 width = 0;
    u32 height = 0;
    bool srgb = true; // color data; false for data textures (normal maps, masks)
    TextureFormat format = TextureFormat::RGBA8;
    std::vector<std::vector<u8>> mips;
};

// How a material's alpha is used (glTF's alphaMode).
enum class AlphaMode : u8 {
    Opaque, // alpha ignored
    Mask,   // pixels with alpha < alphaCutoff are discarded
    Blend,  // blended over what is behind (order-independent, after opaque objects)
};
enum class TextureFilter : u8 { Linear, Nearest };
enum class TextureWrap : u8 { Repeat, Clamp, Mirror };
// How a material's textures are sampled (one sampler for all of its maps).
struct SamplerSettings {
    TextureFilter magFilter = TextureFilter::Linear;
    TextureFilter minFilter = TextureFilter::Linear;
    TextureFilter mipFilter = TextureFilter::Linear;
    TextureWrap wrapU = TextureWrap::Repeat;
    TextureWrap wrapV = TextureWrap::Repeat;
    friend bool operator==(const SamplerSettings&, const SamplerSettings&) = default;
};

// Where a material map is read (glTF's KHR_texture_transform):
//   uv' = offset + R(rotation) * (scale * uv), R = [cos sin; -sin cos],
// with uv from UV set 'uvSet' (0: MeshVertex::uv, 1: MeshVertex::uv1).
struct TextureTransform {
    f32 offset[2] = {0.f, 0.f};
    f32 scale[2] = {1.f, 1.f};
    f32 rotation = 0.f; // radians
    u8 uvSet = 0;
    friend bool operator==(const TextureTransform&, const TextureTransform&) = default;
};

// Metallic-roughness PBR material (glTF's model). Text file (.wmat) or a glTF
// material; see Docs/Architecture/Resources.md. Texture paths: empty = none.
struct MaterialAsset {
    Color baseColor{1.f, 1.f, 1.f, 1.f}; // multiplies the object color and the base texture
    std::string baseTexture;             // sRGB color + alpha
    f32 metallic = 0.f;                  // multiplies the texture's blue channel
    f32 roughness = 0.5f;                // multiplies the texture's green channel
    std::string metallicRoughnessTexture; // linear
    std::string normalTexture;           // tangent space, linear
    f32 normalScale = 1.f;               // scales the map's X and Y
    std::string occlusionTexture;        // linear, red channel
    f32 occlusionStrength = 1.f;
    Color emissive{0.f, 0.f, 0.f, 1.f};  // RGB light the surface gives off (may exceed 1)
    std::string emissiveTexture;         // sRGB, multiplies 'emissive'
    AlphaMode alphaMode = AlphaMode::Opaque;
    f32 alphaCutoff = 0.5f;              // AlphaMode::Mask only
    bool doubleSided = false;            // no back-face culling; back faces lit as front faces
    SamplerSettings sampler;
    // Per map, in the order base, metallic-roughness, normal, occlusion, emissive.
    TextureTransform baseTransform, metallicRoughnessTransform, normalTransform, occlusionTransform, emissiveTransform;
};

// PCM audio, decoded once at load: 32-bit float samples in [-1, 1],
// interleaved by channel (frame = one sample per channel).
struct AudioClipAsset {
    u32 sampleRate = 0;
    u32 channels = 0;
    std::vector<f32> samples;

    u64 FrameCount() const { return channels ? samples.size() / channels : 0; }
    f64 DurationSeconds() const { return sampleRate ? f64(FrameCount()) / sampleRate : 0.0; }
};

// A TrueType/OpenType font file (.ttf/.otf). Glyphs are rasterized on demand
// for the pixel size a GUI needs (BakeFontAtlas). Vertical metrics are in font
// units; multiply by FontScale(font, pixelHeight).
struct FontAsset {
    std::vector<u8> data; // the file, read in place by the rasterizer
    i32 ascent = 0;       // above the baseline (positive)
    i32 descent = 0;      // below the baseline (negative)
    i32 lineGap = 0;
};

struct FontGlyph {
    u32 codepoint = 0;
    u16 x = 0, y = 0, width = 0, height = 0; // rectangle in the atlas
    f32 offsetX = 0, offsetY = 0;           // from the pen position to the rectangle's top-left (y down)
    f32 advance = 0;                        // pen advance in pixels
};

// Alpha-only glyph atlas at one pixel size: ASCII and Latin-1 (U+0020-U+007E, U+00A0-U+00FF).
struct FontAtlas {
    f32 pixelHeight = 0;
    f32 ascent = 0, descent = 0, lineGap = 0; // pixels
    u32 width = 0, height = 0;
    std::vector<u8> alpha;          // width * height coverage values
    std::vector<FontGlyph> glyphs;  // sorted by codepoint
    WASP_API const FontGlyph* Find(u32 codepoint) const;
};

// Scale from font units to pixels for a line height of 'pixelHeight'.
WASP_API f32 FontScale(const FontAsset& font, f32 pixelHeight);
// Rasterizes the atlas (pixelHeight 1..512). Thread-safe. The atlas grows up to 4096x4096.
WASP_API Result BakeFontAtlas(const FontAsset& font, f32 pixelHeight, FontAtlas& out);
// Advance width of UTF-8 text in pixels (one line, no kerning yet).
WASP_API f32 MeasureText(const FontAsset& font, std::string_view utf8, f32 pixelHeight);

enum class ResourceKind : u8 { Mesh, Texture, Material, AudioClip, Font, Prefab, Count };

struct CookedContentIndex; // internal: the cooked.manifest of a content directory
enum class LoadState : u8 { None, Loading, Ready, Failed };

template <class Asset>
struct ResourceKindOf;
template <> struct ResourceKindOf<MeshAsset> { static constexpr ResourceKind kKind = ResourceKind::Mesh; };
template <> struct ResourceKindOf<TextureAsset> { static constexpr ResourceKind kKind = ResourceKind::Texture; };
template <> struct ResourceKindOf<MaterialAsset> { static constexpr ResourceKind kKind = ResourceKind::Material; };
template <> struct ResourceKindOf<AudioClipAsset> { static constexpr ResourceKind kKind = ResourceKind::AudioClip; };
template <> struct ResourceKindOf<FontAsset> { static constexpr ResourceKind kKind = ResourceKind::Font; };
template <> struct ResourceKindOf<PrefabAsset> { static constexpr ResourceKind kKind = ResourceKind::Prefab; };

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
using AudioClipHandle = ResourceHandle<AudioClipAsset>;
using FontHandle = ResourceHandle<FontAsset>;
using PrefabHandle = ResourceHandle<PrefabAsset>;

class WASP_API ResourceManager : NonCopyable {
public:
    ResourceManager();
    ~ResourceManager(); // waits for the loader thread

    // UTF-8 folder that relative asset paths resolve against (default: the
    // working directory). Does not unload what is loaded already. If the folder
    // holds a cooked.manifest (written by CookContent, ADR 0023), resources it
    // lists load from their cooked blobs; anything else loads from its file.
    void SetContentDirectory(std::string_view utf8Directory);
    bool HasCookedContent() const { return m_cooked != nullptr; }

    // The texture formats the renderer samples (TextureFormatBit mask; RGBA8 is
    // always included). Textures load in one of these: Basis Universal files
    // are transcoded to the best of them (BC7, ASTC 4x4, ETC2, BC3/BC1, then
    // RGBA8), block-compressed files the GPU cannot read are decoded to RGBA8
    // (ETC2/EAC cannot be, and fail). Set by the renderer at startup; affects
    // textures loaded afterwards. Default: RGBA8 only.
    void SetGpuTextureFormats(u32 mask);
    u32 GpuTextureFormats() const { return m_gpuTextureFormats; }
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
    // Shares the current data: it stays valid after a Reload replaces it.
    template <class A>
    std::shared_ptr<const A> GetShared(ResourceHandle<A> h) const {
        return std::static_pointer_cast<const A>(GetSharedRaw(ResourceKindOf<A>::kKind, {h.index, h.generation}));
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
    // Resources built from 'path' reload too ("a.glb#mesh=1" with "a.glb", a
    // prefab with the prefabs nested in it), transitively.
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

    // Loads 'path' from its source file (never from cooked content) and writes
    // its cooked blob, and optionally the other files it was built from; the
    // resource manager's own state is unchanged. Used by CookContent
    // (<Wasp3D/Resources/Cook.h>).
    Result CookResource(ResourceKind kind, std::string_view path, std::string& outBlob,
                        std::vector<std::string>* outDependencies = nullptr);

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
    std::shared_ptr<const void> GetSharedRaw(ResourceKind kind, RawHandle h) const;
    void ReloadOne(ResourceKind kind, u32 index, Result& result);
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
    std::shared_ptr<const CookedContentIndex> m_cooked; // null: no cooked content
    u32 m_gpuTextureFormats = TextureFormatBit(TextureFormat::RGBA8);
    bool m_async = true;
    std::unique_ptr<Pool[]> m_pools;
    std::unique_ptr<Loader> m_loader;
    u64 m_nextTicket = 1;
    std::string m_error; // backs the last Result message
};

} // namespace wasp
