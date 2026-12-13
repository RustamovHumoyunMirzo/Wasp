# 0024: Basis Universal and GPU block-compressed textures

- Status: accepted
- Date: 2026-12-13

## Context
Every texture was RGBA8 in GPU memory: 4 bytes per pixel, the largest mobile
memory and bandwidth cost there is. GPUs sample block formats directly (BC on
desktop, ASTC and ETC2 on mobile), but no single format works everywhere.
Basis Universal stores one intermediate (ETC1S or UASTC, in KTX2) that is
transcoded at load to whatever the GPU reads. glTF uses it through
`KHR_texture_basisu`. Writing our own transcoder is not realistic: the format
is large and the reference transcoder is Apache-2.0 (GPLv3-compatible).

## Decision
- `TextureAsset` gains a `TextureFormat`: RGBA8, BC1/3/4/5/7, ETC2 RGB/RGBA,
  EAC R11/RG11, ASTC 4x4. Block levels are stored as rows of 4x4 blocks.
- The renderer reports the formats its GPU samples
  (`ResourceManager::SetGpuTextureFormats`). TheForge checks
  `FORMAT_CAP_READ` for the linear and sRGB variants. The Null renderer reports
  RGBA8 only.
- KTX2 files in block formats keep their blocks and levels.
  - When the GPU cannot read the format, or the size is not a multiple of 4,
    BC1–5/BC7 and ASTC 4x4 are decoded to RGBA8 on the CPU, using the
    transcoder's own block decoders.
  - ETC2/EAC has no CPU decoder and fails with a message.
- Basis Universal KTX2 files (and ASTC block sizes other than 4x4) are
  transcoded to the best supported format, in this order:
  1. BC7
  2. ASTC 4x4
  3. ETC2
  4. BC3 / BC1
  5. RGBA8 (with generated mips)
- The Basis Universal transcoder (v2.50, `ThirdParty/basis_universal`, a
  shallow submodule):
  - is compiled as an object library inside Wasp3D, with its own warnings off;
  - leaves out PVRTC, ATC and FXT1;
  - links its zstd calls against the zstd already in Wasp3D.
  
  `TextureTranscode.cpp` is the only engine file that includes its headers.
- Cooking keeps Basis sources encoded (`TextureFormat::Ktx2Encoded`), so one
  cooked folder serves every GPU; block formats are cooked as stored.

## Consequences
- 4–8x less texture memory for block-compressed and Basis content, and one
  Basis file for every platform.
- A new submodule (about 300 MB checked out, shallow) and about 1.5 MB of
  object code.
- Load-time transcoding costs CPU on the loader thread.
- Textures loaded before the renderer reports its formats keep RGBA8 or the
  decoded fallback. A renderer that cannot sample a texture's format logs once
  and uses the default map.
- Not supported: HDR (BC6H, ASTC HDR, UASTC HDR), texture arrays and cube
  maps, `.basis` files, and choosing a target per map (normal maps could
  prefer BC5).
