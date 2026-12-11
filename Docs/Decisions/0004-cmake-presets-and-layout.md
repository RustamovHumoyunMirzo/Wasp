# 0004: CMake with presets, explicit source lists, single bin folder

- Status: accepted
- Date: 2026-12-12

## Decision
CMake ≥ 3.24 with `CMakePresets.json`, explicit source lists (no globbing of
sources), and all runtime outputs in `Build/<preset>/bin`, so that plugins are
discovered next to `Wasp3D` without install steps. Shared libraries have no `lib`
prefix on any platform.

## Consequences
The same commands work on every platform, and every new file is a visible
CMakeLists change.
