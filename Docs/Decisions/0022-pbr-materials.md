# 0022: Metallic-roughness PBR materials

- Status: accepted
- Date: 2026-12-12

## Context
Materials had a base color and one texture, lit per vertex. glTF, the format
most assets arrive in, describes surfaces with the metallic-roughness model:
base color, metallic and roughness factors and maps, normal, occlusion and
emissive maps, alpha modes and samplers. Using the same model means imports
lose nothing and `.wmat` files mean what artists expect.

## Decision
- `MaterialAsset` is glTF's model: `baseColor`/`baseTexture`, `metallic`,
  `roughness`, `metallicRoughnessTexture` (B = metal, G = rough),
  `normalTexture` + `normalScale`, `occlusionTexture` + `occlusionStrength`,
  `emissive` (may exceed 1) + `emissiveTexture`, `alphaMode` (opaque, mask
  with `alphaCutoff`, blend), `doubleSided`, and `SamplerSettings` (filters and
  wraps). `.wmat` gains a key per field; the format version stays 1, because
  old files still mean the same.
- Defaults for `.wmat`: dielectric (`metallic 0`), `roughness 0.5`.
  glTF materials keep glTF's defaults (1 and 1).
- Meshes carry tangents (`MeshVertex::tangent`, xyz + handedness). glTF
  TANGENT is used when present; otherwise tangents are computed per primitive
  from UVs.
- Renderer: per-pixel Cook-Torrance (GGX, Smith, Schlick) with Lambert
  diffuse, one fixed sun and a sky/ground ambient term weighted by an
  analytic environment BRDF, until light objects exist. Color maps are sampled
  as sRGB, data maps as linear (one GPU copy per color space in use).
  One descriptor set per distinct texture set; samplers live in their own set,
  one per `SamplerSettings` value. Four pipelines: opaque or blended, culled or
  double-sided. Blended objects draw after opaque ones, back to front per
  camera, without depth writes.

## Consequences
- glTF and `.wmat` materials render as authored (no texture transforms, no
  second UV set yet).
- `MeshVertex` grows to 48 bytes, and the instance stream to 176 bytes. The
  vertex layout uses all 15 vertex attributes TheForge allows, so more
  per-instance data needs a buffer instead.
- Lighting is a placeholder model; it changes when light objects and image-based
  lighting arrive, without changing materials.
- Sorting blended objects by object origin is approximate (intersecting
  transparent objects can sort wrong).
