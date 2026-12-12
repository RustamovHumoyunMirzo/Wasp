# Resources

`Engine::Resources()` (`<Wasp3D/Resources/ResourceManager.h>`,
[ADR 0014](../Decisions/0014-resource-manager.md)) turns the asset paths stored
in object fields into loaded data.

## Paths

| Path | Meaning |
|---|---|
| `builtin:cube`, `builtin:plane`, `builtin:sphere` | engine meshes (unit size); an empty `mesh` means `builtin:cube` |
| `Meshes/crate.obj` | file under the content directory (`EngineConfig::contentDirectory`, `wasp_resources_set_content_directory`) |

Paths are normalized (`\` to `/`, `.` segments removed). Absolute paths, drive
letters and `..` above the content directory are refused (`INVALID_ARGUMENT`).

## Meshes

- Formats: Wavefront OBJ: `v`, `vt`, `vn`, `f` (polygons are fan-triangulated,
  negative indices allowed). Faces without normals get flat normals; v is
  flipped to top-down UVs. Other statements are ignored.
- Data: `MeshAsset` with `MeshVertex {position, normal, uv}`, `u32` indices
  (counter-clockwise front faces) and bounds.
- `LoadMesh(path, handle)` returns a `Result`. `AcquireMesh(path)` is for
  per-frame use: on failure it logs once and returns an invalid handle.
  Renderers skip meshes that fail.
- `Reload(path)` re-reads the file. The handle stays the same, `Revision()`
  increments, and renderers re-upload on the next frame. On failure the old
  data stays. `Unload(handle)` invalidates every copy of the handle.

C ABI: `wasp_resources_set_content_directory`, `wasp_resources_mesh_info`,
`wasp_resources_reload`.

## Renderer contract

A backend keys its GPU copy by `MeshHandle::index`, and re-uploads when the
handle's generation or revision changes. It frees an old copy only after every
frame in flight that could use it has finished. On device loss it drops
everything and re-uploads on demand. The Null backend resolves paths too, so
headless runs report bad paths.

## Next

Asynchronous loading, textures and materials, audio clips, fonts; asset
import and cooking (binary meshes), glTF.
