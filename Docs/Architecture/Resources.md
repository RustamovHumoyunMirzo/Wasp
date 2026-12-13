# Resources

`Engine::Resources()` (`<Wasp3D/Resources/ResourceManager.h>`; ADRs
[0014](../Decisions/0014-resource-manager.md) and
[0015](../Decisions/0015-async-loading-textures-materials.md)) turns the asset
paths stored in object fields into loaded data.

## Paths

| Kind | Built-ins (empty path = first) | Files |
|---|---|---|
| Mesh (`MeshObject::mesh`) | `builtin:cube`, `builtin:plane`, `builtin:sphere` | `.obj`, `.gltf`, `.glb` |
| Material (`MeshObject::material`) | `builtin:default` (white, no texture) | `.wmat` |
| Texture (from materials) | `builtin:white`, `builtin:black`, `builtin:checker` | `.tga`, `.png`, `.jpg`, `.jpeg` |
| Audio clip (`AudioEmitter::clip`) | `builtin:silence` | `.wav` |
| Font (`GuiText::font`) | none: an empty path is an error | `.ttf`, `.otf`, `.ttc` (first font) |

File paths are relative to the content directory (`EngineConfig::contentDirectory`,
`wasp_resources_set_content_directory`). They are normalized (`\` to `/`, `.`
segments removed). Absolute paths, drive letters and `..` above the content
directory are refused (`INVALID_ARGUMENT`).

## Loading

- `Request<A>(path)` returns a handle at once. A background thread loads the
  data, and `Update()` (run by `Engine::Tick`) publishes it: `State()` goes from
  `Loading` to `Ready` or `Failed`, and `Get()` returns the data once it is ready.
- `Load<A>(path, handle)` loads synchronously and returns a `Result` (it
  waits if the same path is already loading in the background).
- Each path loads once per kind. Failures are logged once and remembered until
  `Reload`.
- `Reload(path)` re-reads every kind loaded under that path. Handles stay the
  same, `Revision()` increments, and renderers re-upload on the next frame. On
  failure the old data stays.
- `Unload(handle)` invalidates every copy of the handle. A background result
  for an unloaded slot is discarded.
- `EngineConfig::asyncResourceLoading = false` (or `SetAsyncLoading(false)`)
  makes requests synchronous. `WaitForAll()` / `PendingCount()` are for loading screens.
- The engine's log sink may be called from the loader thread (calls are serialized).
- A resource may read other files (a prefab its nested prefabs, a `.gltf` its
  buffers). They are recorded as **dependencies**: `Reload` of one of them
  reloads every resource that depends on it, transitively.
- **Path fragments** select parts of a glTF file ([ADR 0020](../Decisions/0020-gltf-materials-and-parts.md)):
  `#mesh=M` (mesh M without node transforms), `#mesh=M&primitive=P`,
  `#material=K` (material kind) and `#image=I` (texture kind, embedded images).
  glTF prefabs use them, and any `mesh`/`material` field can too.

## Cooked content

`CookContent` / `WaspCook` ([ADR 0023](../Decisions/0023-asset-cooking.md))
turn a content folder into a shipping folder: one decoded blob per resource in
`Cooked/`, a `cooked.manifest`, text scenes rewritten as binary scenes at the
same paths, other files copied, cooked sources left out.

```sh
Build/ninja-debug/bin/WaspCook Content Build/ShipContent [--plugins <dir>] [--module <library>]
```

`SetContentDirectory` reads the manifest when there is one
(`HasCookedContent()`): listed resources load from their blobs, anything else
from its file, with the same paths, handles and `Reload`. Fragments are
canonicalized when paths are normalized: keys in the order mesh, primitive,
material, image, with plain numbers. So `#primitive=00&mesh=0` finds the
blob cooked for `#mesh=0&primitive=0`. Basis Universal textures are cooked
encoded and transcoded when they load.
`ResourceManager::CookResource(kind, path, blob)` cooks one resource. C ABI:
`wasp_resources_cook`.

## Formats

- **OBJ**: `v`, `vt`, `vn`, `f` (polygons fan-triangulated, negative indices
  allowed). Faces without normals get flat normals; v is flipped to top-down
  UVs. Other statements are ignored. Data: `MeshAsset` (`MeshVertex {position,
  normal, uv, tangent, uv1}`, `u32` indices, counter-clockwise front faces,
  bounds; `uv1` is a copy of `uv` unless the source has a second set).
  Tangents (xyz + handedness in w) are computed from UVs for every mesh source.
- **glTF 2.0** (own importer, [ADR 0018](../Decisions/0018-own-gltf-importer.md)):
  `.gltf` with base64 `data:` URIs or external buffers (resolved next to the
  file, inside the content directory), and `.glb`. Without a fragment, every triangle primitive in
  the default scene is baked into one mesh with its node transforms. NORMAL,
  TANGENT, TEXCOORD_0 and TEXCOORD_1 are optional (flat normals and computed
  tangents otherwise). Materials: the full metallic-roughness model (see
  Material below), `KHR_materials_emissive_strength`,
  `KHR_texture_transform`, and the sampler of the first texture that has one.
  Textures read UV set 0 or 1 (a texture on a later set is left out).
  `KHR_texture_basisu` sources are preferred over the plain `source`. Not
  supported: skins, morph targets, animation, sparse accessors and required
  extensions (Draco, meshopt).
- **Prefab** (`.wprefab`, `.gltf`, `.glb`): flattened `PrefabAsset`, see
  [Prefabs](Prefabs.md).
- **TGA** (own decoder): true-color 24/32-bit and 8-bit grayscale, uncompressed
  or RLE, any origin. **PNG / JPEG**: through TheForge's bundled `stb_image`
  ([ADR 0016](../Decisions/0016-stb-image-for-png-jpeg.md)). Images are at most
  16384 pixels per side, checked from the header before decoding. **KTX2**
  (own reader, [ADR 0021](../Decisions/0021-ktx2-with-zstd.md), 2D only):
  - 8-bit R/RG/RGB/RGBA/BGRA, UNORM or sRGB, plain or zstd: RGBA8, with
    missing mip levels generated.
  - Block formats BC1/3/4/5/7, ETC2 RGB/RGBA, EAC R11/RG11 and ASTC 4x4 keep
    their blocks and levels.
  - Basis Universal (ETC1S/BasisLZ, UASTC) and other ASTC block sizes are
    transcoded at load to the best format the GPU samples: BC7, ASTC 4x4,
    ETC2, BC3/BC1, else RGBA8
    ([ADR 0024](../Decisions/0024-basis-universal-and-block-formats.md)).

  The renderer reports the formats it samples
  (`ResourceManager::SetGpuTextureFormats`; the Null renderer reports RGBA8
  only). A block format the GPU cannot read, or whose size is not a multiple
  of 4, is decoded to RGBA8; ETC2/EAC cannot be, and fails to load.

  Data: `TextureAsset`: `format`, sRGB unless the file says UNORM (BC4/BC5/EAC
  are always linear), and levels. RGBA8 always has a full box-filtered mip
  chain.
  `builtin:white`, `builtin:checker`, `builtin:normal` (flat normal map).
- **Material** (`.wmat`):

  ```
  wasp-material 1
  baseColor 1 0.8 0.6 1          # multiplies the object's color and the texture
  baseTexture "Textures/a.tga"   # or "builtin:checker"; absent: white
  metallic 0                     # 0..1 (default 0); x texture blue channel
  roughness 0.5                  # 0..1 (default 0.5); x texture green channel
  metallicRoughnessTexture "Textures/mr.png"
  normalTexture "Textures/n.ktx2"   # tangent space, read as linear
  normalScale 1
  occlusionTexture "Textures/ao.png" # red channel
  occlusionStrength 1
  emissive 0 0 0                 # linear RGB, may exceed 1; x emissiveTexture
  emissiveTexture "Textures/e.png"
  alphaMode opaque               # opaque | mask | blend
  alphaCutoff 0.5                # mask only
  doubleSided false
  filter linear                  # linear | nearest (min and mag); mipFilter too
  wrap repeat                    # repeat | clamp | mirror; or wrapU / wrapV
  baseTextureTransform 0 0 2 2 90  # offsetU offsetV scaleU scaleV rotationDegrees
  normalTextureUvSet 1           # 0 (default) or 1; any map: base, metallicRoughness,
                                 # normal, occlusion, emissive
  ```

  Transforms follow `KHR_texture_transform`: uv' = offset + R(rotation) *
  (scale * uv), with R = [cos sin; -sin cos].

  Color textures (base, emissive) are sampled as sRGB, the others as linear
  ([ADR 0022](../Decisions/0022-pbr-materials.md)). `#` starts a comment, and
  unknown keys are skipped with a warning.
- **WAV** (own decoder, [ADR 0017](../Decisions/0017-audio-clips-and-fonts.md)):
  integer PCM 8/16/24/32-bit, float 32/64-bit, WAVE_FORMAT_EXTENSIBLE; any
  channel count up to 32. Data: `AudioClipAsset` (interleaved `f32` in
  [-1, 1], sample rate, channels), decoded in full at load.
- **TrueType / OpenType**: through TheForge's bundled `stb_truetype`, after
  the table directory is checked against the file size. Data: `FontAsset` (the
  file plus vertical metrics). `BakeFontAtlas(font, pixelHeight, atlas)` gives
  an alpha atlas of ASCII and Latin-1 with glyph rectangles, offsets and
  advances. `MeasureText` gives the width of a UTF-8 line.

C ABI: `wasp_resources_set_content_directory`, `wasp_resources_mesh_info`,
`wasp_resources_reload`, `wasp_resources_set_async_loading`,
`wasp_resources_pending_count`, `wasp_resources_wait_all`,
`wasp_resources_audio_clip_info`, `wasp_resources_measure_text`.

## Renderer contract

Backends call `ResolveMeshObject` (`Source/Render/RenderResources.h`). It gives
the mesh, the five material maps (each ready, or the default white / flat
normal texture), the material's numbers and the final color, or false while
the mesh is not ready. A backend keys GPU copies by handle index and re-uploads when the
generation or revision changes. Old meshes are released after the frames in
flight that use them; replacing a texture waits for the GPU. On device loss
everything re-uploads on demand. The Null backend resolves the same paths, so
headless runs report bad ones.

## Next

Compressed audio and streaming (with the audio system); kerning, shaping and
SDF text (with the GUI system); materials as reflected, inspectable objects;
HDR, array and cube textures; incremental cooking and packed archives.
