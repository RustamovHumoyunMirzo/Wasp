# 0012: Scene binary format (.wsceneb)

- Status: accepted
- Date: 2026-12-12

## Context
Text scenes (ADR 0011) suit version control but not shipping: every load
parses numbers and strings, and the files are larger than they need to be. A
shipped game needs a format that loads quickly and refuses damaged input
safely. It must not become a second source of truth next to reflection.

## Decision
- A binary twin of the text format, written and read by
  `Engine/Source/Serialization/SceneBinary.cpp` through the same reflection walk.
  `SerializationCommon.h` holds the rules both formats share (which fields are
  saved, the order of objects), so the two cannot drift apart.
- Layout: magic `WSCB`, version, a string table (type, field and behavior names,
  each stored once), then objects in pre-order. Each object stores its type name
  index, its parent as an earlier object index, its fields as
  (name, value type, payload) and its behaviors. Object references are object
  indices, so no ids are needed. Everything is little-endian; the engine
  refuses to build on big-endian hosts. Every target is little-endian.
- Fields carry their own value type. Unknown fields can then be skipped, as
  in the text format, and a type change is detected instead of misread.
- The loader is defensive. Every read is bounds-checked, element counts are
  checked against the data size before anything is allocated, and indices are
  range-checked. Loading is all or nothing and errors name the byte offset. A
  test truncates the data at every length and flips every byte. That fuzzing
  is a regression guard: it does not prove the format is secure.
- `LoadSceneFile` / `wasp_scene_load_file` read either format, recognized by
  the magic. Saving is explicit: `SaveSceneBinaryFile` / `wasp_scene_save_binary_file`.
  `wasp_scene_save_binary` follows the buffer-query contract of `save_text`.

## Consequences
- One serializer change (for example, a new value type) has to be made in both
  formats; the shared header and the round-trip tests keep them in step.
- Binary output is deterministic, so build systems can cache it.
- Not yet: compression and streaming large scenes. The editor's "cook"
  step (text to binary) comes with the asset pipeline.
