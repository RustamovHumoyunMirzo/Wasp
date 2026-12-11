# 0005: Platform targets: runtime on five platforms, editor on four

- Status: accepted
- Date: 2026-12-12

## Context
Games built with Wasp must ship on desktop and mobile. The editor is a heavy
authoring tool, and iOS forbids runtime code loading and JIT, which an editor
(and hot-reloaded plugins) depends on.

## Decision
- Game runtime: Windows, Linux, macOS, Android, iOS.
- Editor: Windows, Linux, macOS, Android. **No iOS editor.**
- On iOS, Wasp3D and script plugins are linked statically and the host registers
  languages itself (`WASP_BUILD_SHARED=OFF`, `WASP_SCRIPT_PLUGIN_ENTRY`).

## Consequences
- Plugin code is identical for both linking models; only the host differs.
- Scripting languages must offer an interpreter or AOT mode for iOS.
- Editor-only code must be excluded from iOS builds (`WASP_PLATFORM_HAS_EDITOR`).
