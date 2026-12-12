# 0017: Audio clips (own WAV decoder) and fonts (stb_truetype from TheForge)

- Status: accepted
- Date: 2026-12-12

## Context
`AudioEmitter::clip` and `GuiText::font` are asset paths, but the resource
system loaded neither. No audio or GUI system exists yet. Their resources come
first so that both systems can be written against loaded data. ADR 0016
settled the dependency policy: prefer code already in the tree.

## Decision
- **Audio clips: WAV only, own decoder** (`AudioLoader.cpp`). WAV is a small
  container. Integer PCM 8/16/24/32-bit, IEEE float 32/64-bit and
  WAVE_FORMAT_EXTENSIBLE are decoded into `AudioClipAsset`: interleaved `f32`
  in [-1, 1], with the sample rate and channel count. Truncated data chunks
  load the whole frames that are present. Clips decode fully at load (no
  streaming). Compressed formats (Ogg Vorbis, MP3) need a decoder dependency
  and wait for the audio system, which will also decide on streaming.
  `builtin:silence` is the default for an empty path.
- **Fonts: TheForge's bundled `stb_truetype.h`** (v1.26 as modified by Dear
  ImGui; MIT or public domain), compiled in `StbTrueType.c` next to
  stb_image: static, wrapped by `wasp_stbtt_*`, no engine warning flags.
  stb_truetype trusts font data. Before the font reaches it, `ParseFont` checks
  that every table in the sfnt directory lies inside the file and that the
  required tables are present. Glyph data inside those tables is still trusted
  (game content only; see ADR 0016).
- `FontAsset` keeps the file bytes and the vertical metrics. `BakeFontAtlas`
  rasterizes ASCII and Latin-1 into an alpha atlas at one pixel size (grows
  128 → 4096). `MeasureText` gives the advance width of a UTF-8 line. Kerning,
  other scripts, shaping and SDF glyphs are later work for the GUI system.
- Fonts have **no built-in default**. A usable one would have to be embedded
  in the binary, and its license recorded. An empty font path is an error.
- The resource manager's per-kind code moved into overloads
  (`MakeBuiltin`/`Parse`) plus one template, so a new kind adds functions, not
  switch cases.
- C ABI (additive): `wasp_resources_audio_clip_info`,
  `wasp_resources_measure_text`.

## Consequences
- Nothing plays sound or draws text yet: these are the inputs for the audio
  and GUI systems on the roadmap.
- Decoded audio is 4 bytes per sample: a 3-minute stereo 48 kHz clip is about
  66 MB. Long music needs streaming, which comes with the audio system.
