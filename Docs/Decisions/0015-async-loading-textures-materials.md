# 0015: Asynchronous loading, textures and materials

- Status: accepted (extends ADR 0014)
- Date: 2026-12-12

## Context
ADR 0014 loaded meshes synchronously on first use, so a new path in a scene
stalled the frame that first drew it. M2 also needs textures and materials.
A material is what `MeshObject::material` names; until now the field was not used.

## Decision
- `ResourceManager` keeps one generic store for every kind (mesh, texture,
  material), with typed handles (`ResourceHandle<A>`). `Request<A>(path)` returns
  at once in the `Loading` state, and a background thread reads and decodes the
  file. `Update()` (called at the start of `Engine::Tick`) publishes results on
  the engine thread, so resources never change during a frame. `Load<A>()` is
  the synchronous form, and `EngineConfig::asyncResourceLoading = false` makes
  every request synchronous (tools, tests). `WaitForAll()` and `PendingCount()`
  serve loading screens.
- Loader jobs are pure functions of (kind, path, full path): they touch no
  shared state, so the only synchronization is the job and result queues. A result
  carries a ticket, and Update ignores it if the slot was unloaded or reloaded
  in the meantime.
- Textures: `TextureAsset` holds RGBA8 with a full mip chain generated on load.
  Its format is TGA (uncompressed and RLE), with our own decoder. Built-ins
  are `builtin:white`, `builtin:black` and `builtin:checker`. PNG and JPEG need a
  decoder dependency, which is a separate decision (`stb_image` is already in
  the tree, inside TheForge; done in ADR 0016).
- Materials: a small text file (`.wmat`: `baseColor`, `baseTexture`), versioned
  like scenes, with unknown keys skipped. `builtin:default` is white with no texture.
- Rendering: `ResolveMeshObject` (shared by all backends) gives a mesh, a
  ready texture and color = object color × material color. While a material
  or texture is loading, the object draws untextured instead of disappearing.
  The TheForge backend batches by (camera, mesh, texture) and gives each
  texture a descriptor set (`Wasp.srt.h`, a `PerBatch` set of up to 1024).
  It samples with TheForge's static anisotropic sampler and uploads sRGB data
  as `R8G8B8A8_SRGB`.

## Consequences
- Scenes appear progressively: meshes as they finish, then their textures.
- Replacing a texture (reload, or a slot reused after unload) waits for the
  GPU queue to go idle before rewriting its descriptor set. That is acceptable
  for hot reload and rare unloads; streaming worlds will need per-frame sets or
  bindless instead.
- TheForge 1.63 on D3D12 uploaded a 1×1 texture as black. The backend widens
  textures below 4×4 by replicating pixels, and sampling is unchanged.
- Not yet: materials as reflected objects visible in the editor inspector,
  normal and other maps, and a PBR shading model.
