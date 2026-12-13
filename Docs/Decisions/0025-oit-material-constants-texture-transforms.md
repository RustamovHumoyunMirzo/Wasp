# 0025: Order-independent transparency, material constants, texture transforms

- Status: accepted
- Date: 2026-12-13

## Context
Three limitations remained from ADR 0022:
- Blended objects were sorted by their centre, so intersecting or large
  transparent surfaces drew in the wrong order.
- Material numbers travelled per instance in the vertex stream, which used all
  15 vertex attributes TheForge allows. That left no room for a second UV set
  or for texture transforms.
- glTF's `TEXCOORD_1` and `KHR_texture_transform` were ignored.

## Decision
- **Material constants.**
  - Each material descriptor set (`PerBatch`) holds a constant buffer
    `gMaterial` (`MaterialData.h.fsl`, 192 bytes): factors, plus a 2x2 UV
    matrix, offset and UV set per map.
  - The constants live in one persistently mapped buffer of 256-byte slots,
    one per set, written when the set is created. Sets are bound with
    descriptor ranges.
  - The material key includes the constants.
  - The per-instance data shrinks to 144 bytes (clip and world transforms,
    color, eye). The vertex layout is 14 attributes, including `uv1`.
- **Texture transforms.**
  - `MaterialAsset` gains a `TextureTransform` per map: offset, scale,
    rotation, UV set 0/1, with uv' = offset + R(rotation)(scale * uv).
  - They are read from glTF (`KHR_texture_transform` and `texCoord`, which
    can be overridden) and from `.wmat` (`<map>TextureTransform`,
    `<map>TextureUvSet`).
  - `MeshVertex` gains `uv1`: glTF `TEXCOORD_1`, or a copy of `uv`.
  - Texture coordinate sets past 1 are left out.
- **Transparency.** Weighted blended order-independent transparency (McGuire
  and Bavoil 2013):
  - Blended surfaces write weighted premultiplied color to an RGBA16F target
    (blend ONE/ONE) and revealage to an R8 target (ZERO/ONE_MINUS_SRC_COLOR).
    They are depth-tested against the opaque depth, without depth writes.
  - The weight depends on view distance.
  - A fullscreen pass composites the result over the opaque image.
  - Sorting is gone.

## Consequences
- Intersecting transparent surfaces blend without popping, and transparent
  draws batch like opaque ones.
- WBOIT is an approximation: overlapping layers with very different alpha
  and colors blend by weight, not exactly in order, and very high alpha
  approaches but never reaches full occlusion between layers.
- There are two extra screen-sized targets, and a composite pass per camera
  that has transparent objects.
- The cooked asset format is now version 2: vertices carry `uv1`, materials
  their transforms, and textures their format.
