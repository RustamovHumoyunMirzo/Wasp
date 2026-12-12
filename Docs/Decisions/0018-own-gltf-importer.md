# 0018: Our own glTF 2.0 mesh importer

- Status: accepted
- Date: 2026-12-12

## Context
glTF 2.0 is the interchange format DCC tools export: Blender, Maya
exporters, Substance. OBJ has no hierarchy, and its handling of multiple
UV sets and materials is ad hoc. TheForge bundles cgltf 1.4 (MIT), but its
copy was modified to read files through TheForge's file system
(`IFileSystem.h`, a `ResourceDirectory` in `cgltf_options`). Using it would
put TheForge headers in the core, against rule 5 of `AGENTS.md`. It would
also fail to build without the TheForge renderer (MinGW/Null, headless).
cgltf 1.4 is also from 2019. The other choice was to vendor upstream
cgltf, a new downloaded dependency. The project owner chose to write our own.

## Decision
- `Engine/Source/Resources/Json.cpp`: a strict RFC 8259 reader. It builds a
  DOM, decodes `\u` escapes and surrogates to UTF-8, reads numbers
  independently of the C locale, and limits nesting to 128 levels. It is
  internal, and reusable by later engine formats.
- `Engine/Source/Resources/GltfLoader.cpp`: `.gltf` (JSON) and `.glb`
  (binary) into a `MeshAsset`.
  - **Buffers:** the GLB BIN chunk, base64 `data:` URIs, or external files.
    External files are percent-decoded and resolved next to the `.gltf`
    through the resource manager, so they never leave the content directory.
  - **Accessors:** every component type, normalized integers, byte strides,
    and accessors without a buffer view. Each is bounds-checked against its
    view, and each view against its buffer. Indices must be in range, and
    values must be finite.
  - **Primitives:** triangles, strips and fans. Points and lines are skipped.
    POSITION is required; NORMAL and TEXCOORD_0 are optional. Primitives
    without normals get flat normals.
  - **Scene:** the default scene (`scene`, else scene 0). Without scenes,
    the root nodes are used, and without nodes, every mesh. Node TRS or
    matrices are applied, and normals use the cofactor matrix. Mirrored
    transforms flip the winding back to counter-clockwise. Cycles and nodes
    with two parents are errors.
  - **Rejected:** `extensionsRequired` (e.g. Draco, meshopt), sparse
    accessors, and versions other than 2.x.
  - **Ignored:** materials, cameras, lights, skins, morph targets and
    animation.
- One file becomes one baked mesh. Keeping the node hierarchy as Wasp
  objects (a prefab) needs the asset pipeline and comes with it.
- Tests build `.gltf` and `.glb` files in code, so no sample assets with
  licenses to track are needed. They include a deterministic corruption pass
  (400 mutated GLB files must load or fail cleanly).

## Consequences
- `.gltf` and `.glb` work wherever a mesh path is accepted, with hot reload
  of the main file. Changes to an external `.bin` are picked up by reloading
  the `.gltf`.
- About 700 lines to own. The parser handles untrusted bytes. The mutation
  test is a smoke test, not a fuzzer: run a real fuzzer (libFuzzer/ASan,
  in CI) before loading untrusted user content.
- Materials and textures from glTF (`pbrMetallicRoughness.baseColorTexture`)
  are the obvious next step. They need material slots on `MeshObject`, since
  today a mesh has one material.
