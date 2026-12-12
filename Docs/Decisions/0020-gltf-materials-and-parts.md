# 0020: glTF materials, images and primitives as addressable parts

- Status: accepted
- Date: 2026-12-12

## Context
ADR 0018 imported glTF geometry only, and ADR 0019 made glTF files prefab
sources. A glTF mesh is a list of primitives, and each can have its own
material. A `MeshObject` has one `mesh` and one `material` field: a string
path, declared once in reflection. Giving it material slots (an array of
paths) would need array values throughout reflection, serialization, the C ABI
and every scripting language, for a gain an object per primitive also gives.

## Decision
- Parts of a glTF file are resources addressed with path fragments, joined with `&`:
  - `#mesh=M`: all of mesh M's triangles;
  - `#mesh=M&primitive=P`: one primitive;
  - `#material=K`: a `MaterialAsset` with `baseColorFactor`, plus
    `baseColorTexture` (TEXCOORD_0 only) as a texture path;
  - `#image=I`: a texture decoded from an image embedded in a buffer view or
    `data:` URI.

  An image stored as an external file is referenced by its own path, inside
  the content directory.
- glTF prefabs give a mesh node one `MeshObject` per triangle primitive. The
  node shows the first primitive, and each further primitive becomes a child
  named "<node> part <P>". Each object gets its primitive's material. A
  mesh with one primitive keeps the plain `#mesh=M` path.
- Parts depend on their file, so reloading the file reloads its meshes,
  materials and textures.

## Consequences
- No change to reflection, the C ABI or the scene format. Any tool that can set
  a string field can use any glTF part.
- More objects for multi-material meshes, and one draw per part, which the
  renderer instances anyway.
- Not imported yet: metallic, roughness, normal, occlusion and emissive maps;
  alpha modes; samplers; texture transforms; KTX2/Basis images. They will
  come with a PBR material model. (Done in ADR 0021 and ADR 0022, except
  texture transforms and Basis.)
