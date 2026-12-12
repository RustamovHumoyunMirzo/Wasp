# 0019: Prefabs: linked instances with overrides computed by diff

- Status: accepted
- Date: 2026-12-12

## Context
An editor-first engine needs reusable object hierarchies. Changes to them must
reach every placed copy, without wiping per-copy edits. The common designs
are:

1. Copy on instantiate (no link). Simple, but edits to the source never propagate.
2. Instances store an explicit override list, updated by every edit path
   (Unity's property modifications). Every way of changing a field (inspector,
   scripts in any language, the C ABI, undo) must record an override. That is
   easy to miss, and it contradicts "reflection is the single source of truth".
3. Instances keep a link and the prefab state they were last synced to;
   overrides are the **difference** between live objects and that state.

## Decision
Option 3.

- **Files.** A `.wprefab` file is the scene text format, version 2, with
  instance blocks (`instance`, `override <node>`, `remove`,
  `behavior-override`, `remove-behavior`, added behaviors and children).
  Scenes use the same blocks, so nesting, variants and scene instances share
  one grammar, one parser (`SceneDocument`) and one flattener (`ApplyInstance`).
  glTF files are prefab sources too: their node hierarchy is built on the fly,
  with `#mesh=N` path fragments to address single meshes.
- **Identity.** Objects inside a prefab are addressed by node paths built from
  file ids (`3`, `10/2`). Ids are kept on apply, so paths stay stable.
- **Resolution.** Nested prefabs and variants are flattened when the prefab
  loads, on the loader thread, into a `PrefabAsset` whose values stay text. Each
  instance is created with one generic routine that goes through reflection, so
  no per-type code exists. Dependencies are recorded per resource, and `Reload`
  cascades to dependents.
- **Overrides.** Computed by comparing live values with the prefab's values
  (floats at float precision). They are written only on save or on query.
- **Sync.** In place, against old and new flattened prefab. A field follows the
  prefab only where it still equals the old prefab value. Objects keep their
  generational ids.
- **Binary scenes** expand instances. They are the shipped, cooked form.

## Consequences
- Every edit path produces overrides automatically, including scripts in any
  language and the C ABI. Saving costs a diff per instance, proportional to the
  prefab size.
- Setting a value back to the prefab's value removes the override. That is the
  usual expectation, but it means "override with the same value" cannot be pinned.
- Behaviors are matched by name and order. Reordering two same-named
  behaviors in a prefab can move their overrides.
- Scene text files with instances need format version 2. Files without
  instances are still written as version 1.
- Prefabs are files in the content directory, written atomically. Apply on a glTF
  prefab is refused, because a variant `.wprefab` is the way to customize one.
