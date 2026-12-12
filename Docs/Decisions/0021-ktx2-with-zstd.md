# 0021: KTX2 textures, uncompressed formats with zstd, own reader

- Status: accepted
- Date: 2026-12-12

## Context
KTX2 is the container glTF uses for GPU-ready textures (`KHR_texture_basisu`)
and that tools such as `toktx` write. It can hold any VkFormat, a full mip
chain, and "supercompression" (zstd or BasisLZ). TheForge bundles
`tinyktx`, which reads KTX 1 only, and the zstd library (its decompressor is
already compiled into TheForge builds). Basis Universal payloads (UASTC,
ETC1S/BasisLZ) need the Basis transcoder, a new dependency that needs the
user's approval (AGENTS.md).

## Decision
- Our own KTX2 reader (`Engine/Source/Resources/Ktx2Loader.cpp`): header,
  level index and level data, with every offset and size checked against the
  file. 2D only (no arrays, cube maps or 3D).
- Formats: 8-bit R, RG, RGB, RGBA and BGRA (BGR), UNORM or sRGB. The sRGB
  flag comes from the VkFormat. Data is widened to RGBA8 like every other
  image. Mip levels in the file are used; missing ones (`levelCount` 0 or a
  partial chain) are generated.
- Supercompression: none or zstd, through TheForge's bundled zstd (BSD). Builds
  without TheForge compile the same zstd sources: a copy is made at
  configure time, with the one line that pulls in TheForge's logging header
  replaced by a static assert.
- Refused with a clear message: Basis Universal (vkFormat 0 / BasisLZ), BC,
  ETC2 and ASTC block formats. glTF textures with `KHR_texture_basisu` use the
  plain `source` image when there is one.

## Consequences
- KTX2 normal maps and data textures load without a decode step; zstd files
  are small.
- GPU block-compressed formats and Basis need more work: a GPU upload path
  for block formats per backend, and the Basis transcoder (to ask for).
- zstd is shared with TheForge; updating TheForge updates it.
