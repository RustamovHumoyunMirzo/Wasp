# 0016: stb_image from TheForge for PNG and JPEG

- Status: accepted
- Date: 2026-12-12

## Context
Textures were TGA only (ADR 0015). PNG and JPEG are what artists export.
Writing an inflate and a JPEG decoder ourselves is a lot of code to get right.
TheForge already ships `stb_image.h` (public domain or MIT, GPLv3-compatible)
in `Common_3/Utilities/ThirdParty/OpenSource/Nothings`. The project owner
chose to use that copy rather than download another one.

## Decision
- PNG and JPEG textures decode through TheForge's `stb_image.h` (v2.16).
  Nothing new is downloaded or vendored. The submodule is present in every
  configuration, including builds without the TheForge renderer.
- `Engine/Source/Resources/StbImage.c` is the only file that compiles it. It
  builds as an object library without the engine's warnings-as-errors flags
  (third-party code). It uses `STB_IMAGE_STATIC`, so no stb symbol leaves the
  file and nothing can clash with a game's own copy. The engine calls three
  `wasp_stbi_*` wrapper functions. The core still never includes TheForge
  headers: `stb_image.h` is a standalone header.
- Attack surface kept small: only PNG and JPEG are compiled in
  (`STBI_ONLY_PNG`, `STBI_ONLY_JPEG`, no stdio, no HDR). Dimensions are read
  from the header and checked against 16384 before any pixels are decoded.
  Decodes are serialized, because stb keeps its last error in a global.
- TGA keeps our own decoder, which has stricter checks and is already tested.

## Consequences
- `.png`, `.jpg` and `.jpeg` work wherever a texture path is accepted.
- v2.16 (2017) predates several upstream fixes for crashes found by fuzzing
  malformed files. Content from the game's own content directory is trusted.
  Before Wasp loads untrusted images (mods, downloads), update stb_image
  (TheForge update or a separate vendored copy) and fuzz the decoder.
- If TheForge drops or moves `stb_image.h`, the include path in
  `Engine/CMakeLists.txt` is the one place to change.
