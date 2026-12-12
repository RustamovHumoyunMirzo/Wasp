# 0023: Asset cooking

- Status: accepted
- Date: 2026-12-12

## Context
At runtime the engine parses OBJ and glTF, decodes PNG/JPEG/TGA/KTX2,
generates mip chains and parses text scenes. That is right while editing (files
change, hot reload) and wasteful in a shipped game. A cook step should also
not change how games refer to assets: paths in scenes, prefabs and code must
stay the same.

## Decision
- `CookContent(engine, source, output, report)` (`<Wasp3D/Resources/Cook.h>`)
  and the `WaspCook` tool (`Tools/WaspCook`, desktop builds,
  `WASP_BUILD_TOOLS`) turn a content folder into a shipping folder:
  - every resource, by file extension, is loaded from source and written in
    its decoded form as a blob, `Cooked/<fnv64 of kind:path>.wca`. glTF files
    also cook every part (`#mesh=M`, `#mesh=M&primitive=P`, `#material=K`,
    `#image=I`) in the canonical fragment spelling;
  - `cooked.manifest` (text) maps kind and path to blob;
  - text scenes (`.wscene`) become binary scenes at the same path (prefab
    instances are expanded, as binary scenes always store them);
  - other files are copied; cooked sources, and buffers that cooked glTF files
    read, are not.
- `ResourceManager::SetContentDirectory` reads `cooked.manifest` when present.
  A listed resource loads from its blob (validated: sizes, index ranges, enum
  values); anything not listed loads from its file as before. Blobs keep their
  resource's dependencies, so `Reload` still cascades.
- The blob format is versioned separately from scenes (`kCookedAssetVersion`);
  a mismatch asks for a re-cook. It is not a stable interchange format and not
  part of the C ABI.
- The cook needs the types and behaviors scenes use: the tool takes
  `--plugins` and `--module`, and loads script files of registered languages
  before converting scenes.

## Consequences
- Shipped content skips every parser and decoder, and a source file that is no
  longer valid cannot break a shipped game.
- A request that spells a glTF fragment differently from the canonical form
  (`#primitive=0&mesh=0`) is not found in cooked content.
- No C ABI for cooking yet; the editor will call it in-process or through the tool.
- Next: texture compression per platform (BC/ASTC) once the renderer uploads
  block formats, incremental cooks (hash sources), and packing blobs into one
  archive.
