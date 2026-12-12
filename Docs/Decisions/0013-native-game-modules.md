# 0013: Native game modules

- Status: accepted
- Date: 2026-12-12

## Context
Script plugins (ADR 0002) add behaviors through the stable C ABI. Games also
need their own object *types*: native data structs such as `Turret : MeshObject`.
A type's layout must be known before the type registry is finalized (TBA rule:
plain data, single inheritance). A C description of struct layouts would be a
second reflection system, and rule 1 forbids that.

## Decision
- A game module is C++ code built against `<Wasp3D/...>`. It defines a
  `GameModule` with `WASP_GAME_MODULE(Name, registerTypes, registerBehaviors)`.
  `registerTypes` runs after the built-ins and before `TypeRegistry::Finalize`.
  `registerBehaviors` runs once behaviors can be registered, before script plugins.
- Loading: `EngineConfig::gameModules` (shared library paths) or
  `EngineConfig::staticGameModules` (linked modules for static builds and iOS,
  which has no runtime code loading). C hosts use `wasp_engine_create_with_modules`.
  Any failure (load, ABI, registration) fails engine creation: a game without
  its types is not runnable.
- Because modules share C++ class layouts with Wasp3D, they must use the same
  compiler family and version, the same standard library, the same MSVC STL
  debug level and the same C++ API version. `kGameModuleAbiTag` encodes all of
  these. Wasp3D compares the module's copy with its own and refuses a mismatch
  (`WASP_ERROR_VERSION_MISMATCH`) instead of crashing later.
- The module library stays loaded until everything that points into its code
  (type operations, behavior callbacks, scenes) is gone: it is the engine's
  first member, so it is destroyed last.

## Consequences
- Game types serialize, appear to scripts and (later) to the inspector with no
  extra code, like built-ins.
- C++ modules are not a stable ABI. They are rebuilt with the engine, which
  is the norm for native game code. Plugins written in other languages keep
  using the C ABI.
- Hot reload of native modules is not supported: types are fixed for an
  engine's lifetime. Hot reload stays the job of the script languages.
