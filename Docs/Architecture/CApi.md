# C ABI

`Engine/Include/wasp/wasp.h` and `wasp_script.h` form the **stable binary
interface** of Wasp3D.

## Conventions

- Prefix `wasp_` for functions, `Wasp` for types, `WASP_` for macros and enums.
- Fallible functions return `WaspResult`; details are in `wasp_last_error()`
  (thread-local).
- Opaque pointers (`WaspType*`, `WaspField*`, `WaspMethod*`, `WaspBehaviorType*`)
  live as long as the engine.
- `WaspObjectId` is a generational handle; `0` is never valid.
- Strings returned by the engine are views into engine memory, valid until the
  owner changes.
- Main-thread only (for now).
- The engine never owns windows: hosts attach a native surface with
  `wasp_engine_set_render_surface` (see `Docs/Architecture/Rendering.md`). On
  Android, call `wasp_android_set_activity` before `wasp_engine_create`.
- Native game modules: `wasp_engine_create_with_modules` (C++ libraries, ADR 0013).
- Resources: `wasp_resources_set_content_directory`, `wasp_resources_mesh_info`,
  `wasp_resources_reload`, `wasp_resources_audio_clip_info`,
  `wasp_resources_measure_text`, `wasp_resources_cook` (cooks a content
  folder like `WaspCook`; see `Docs/Architecture/Resources.md`).
- Scene files: `wasp_scene_save_text` / `load_text` / `save_file` / `load_file`,
  binary `wasp_scene_save_binary` / `load_binary` / `save_binary_file`
  (see `Docs/Architecture/Serialization.md`). Buffer-returning functions report
  the length first (`buffer = NULL`), then fill a caller-owned buffer.

## Stability rules

| Change | Allowed without version bump? |
|---|---|
| Add a new function | yes |
| Append an enum value / `WASP_CAP_*` / `WASP_FIELD_*` bit | yes |
| Add fields to the **end** of a desc struct that the caller zero-initializes | only with an ADR, because older callers pass a smaller struct |
| Change a signature, reorder or remove anything, change a struct layout | **no**: bump `WASP_API_VERSION` and write an ADR |

`wasp_engine_create` and plugin loading both reject a mismatched
`WASP_API_VERSION`.

## Checklist: adding a C ABI function

1. Declare it in `wasp.h` (or `wasp_script.h`) with `WASP_C_API`, in the matching
   section, with a comment that covers ownership and lifetime.
2. Implement it in `Engine/Source/CApi/CApi.cpp`: validate every pointer
   (`WASP_CHECK_ARG`), convert with `FromC/ToC` (`Source/Internal/CHandles.h`), and
   return `Report(result)`. Never let C++ state leak out.
3. Add a test in `Tests/TestCApi.cpp`.
   Prefer a new struct plus new functions over growing an existing desc struct
   (see [ADR 0007](../Decisions/0007-host-owned-render-surfaces.md): the render
   surface was added that way, leaving `WaspEngineDesc` unchanged).
4. Document it in `CHANGELOG.md`.
