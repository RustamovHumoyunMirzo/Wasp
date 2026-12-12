# 0011: Scene text format (.wscene)

- Status: accepted
- Date: 2026-12-12

## Context
M2 needs scene files that a team can keep in git: small diffs, mergeable, and
readable without tools. The file must also follow reflection (rule 1): a field
added to a type, or a property registered by a script behavior, has to be saved
and loaded without serializer changes. TBA lets any object parent any other, so
the hierarchy is part of the data. The roadmap also asks for a binary format for
shipped games; that is a separate step.

## Decision
- A line-based text format, `wasp-scene <version>` (version 1), written and read
  by `Engine/Source/Serialization/SceneText.cpp` through reflection only. There
  is no per-type code. It is our own format, with no new dependency.
- One field per line, `name value`. Children nest inside their parent's
  `object <Type>` … `end` block, and behaviors sit in `behavior <Name>` … `end`
  blocks in attach order. Diffs then show the field that changed, and the nesting
  shows the hierarchy.
- Values are written by `ValueType`: `true`/`false`; integers; the shortest float
  text that reads back to the same value (`0.1`, `1000`); space-separated
  components for vectors and colors; quoted strings with C-style escapes; `@id`
  or `none` for object references. Only referenced objects get an `id` line, so
  adding an object does not renumber every other one.
- Every field that is not `Transient` and has a setter is saved, defaults
  included. A file then means the same thing after a default changes.
- Loading is all or nothing: on error, every object the call created is
  destroyed, and the message names the line. Unknown fields only warn, so files
  from newer builds still load. Unknown types or behaviors are errors, because
  dropping them silently would lose content.
- A file loads into an existing scene, optionally under a parent object. That
  call also covers instantiating a saved hierarchy (the start of prefabs).
- C ABI: `wasp_scene_save_text` / `load_text` / `save_file` / `load_file`
  (additive). Files are replaced atomically (written to `.tmp`, then renamed).

## Consequences
- New fields and behavior properties serialize automatically. `Transient` is how
  a field opts out.
- IDs are positional (pre-order among referenced objects), not persistent GUIDs.
  When the editor needs stable identities across sessions (references between
  scenes, prefab overrides), a persistent object GUID becomes a reflected field
  and replaces them. That needs a format version bump.
- Renaming a field drops its value on load, with a warning. Renames will need
  aliases in reflection before games ship.
- Reading floats relies on the C runtime and maps the locale's decimal point to
  '.', so a host's locale cannot corrupt files.
- Still to do: a binary format for runtime loading, and asset references once
  the resource system exists.
