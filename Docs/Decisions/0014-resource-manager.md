# 0014: Resource manager and asset paths

- Status: accepted
- Date: 2026-12-12

## Context
`MeshObject::mesh` and similar fields store asset paths, and scenes save those
strings. The renderer drew only three hard-coded primitives. M2 needs loaded
assets that every backend can share, with paths that mean the same thing on
every machine and platform.

## Decision
- `ResourceManager` (owned by `Engine`) maps paths to cached CPU data behind
  generational handles (`MeshHandle`). Each path is loaded once. Failures are
  cached and logged once, so a per-frame lookup cannot flood the log; `Reload`
  retries.
- Path rules: `builtin:*` names engine data. Every other path is relative to
  the content directory, uses `/`, and must not leave it: absolute paths, drive
  letters and `..` above the root are refused. That keeps scenes portable and
  stops a scene file from reading arbitrary files.
- Built-in primitives are ordinary resources (`Source/Resources/BuiltinMeshes.cpp`),
  so backends have one code path for all meshes.
- Mesh data: `MeshVertex` (position, normal, uv; 32 bytes) and 32-bit indices.
  The first format is Wavefront OBJ, with our own parser and no dependency.
- Hot reload: `Reload` keeps the handle and increments its revision. Backends
  key GPU copies by (handle, revision) and re-upload. Replaced GPU buffers are
  released only after every frame in flight that could use them has finished.
- Loading is synchronous and single-threaded for now.

## Consequences
- Renderers no longer own geometry; the TheForge backend uploads on first use
  and after device recovery.
- Planned next: asynchronous loading, then textures, materials, audio clips
  and fonts as more resource kinds behind the same path rules. After that, an
  asset pipeline (import, then a cooked binary mesh format) and glTF import.
  glTF needs a dependency decision.
- Per-frame path lookups hash a string per visible mesh. Caching the handle
  next to the object is the planned optimization once profiling asks for it.
