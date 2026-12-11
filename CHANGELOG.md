# Changelog

All notable changes. Format: [Keep a Changelog](https://keepachangelog.com/), versioning: SemVer.
C ABI changes are always listed with the `WASP_API_VERSION` they belong to.

## [Unreleased]
### Added
- Licensed under GPL-3.0-or-later: `LICENSE`, SPDX headers on all source files,
  ADR 0006, `Docs/ThirdParty.md`, licensing rules for contributors and agents.
- iOS as a game-runtime target (no editor on iOS): `wasp_platform.h` detection macros,
  `WASP_BUILD_SHARED` (static Wasp3D + plugins), `WASP_SCRIPT_PLUGIN_ENTRY` macro,
  `ios-xcode` and `android-arm64` presets, ADR 0005, platform matrix docs.
### Changed
- Rewrote `ConceptTBA.txt`: identity vs. behavior, capabilities, scopes, invariants,
  comparison with inheritance/ECS, and a glossary.
- `ScriptHost::LoadPlugins` returns `NotSupported` where runtime loading is forbidden (iOS).

## [0.1.0] - 2026-12-12
### Added
- Project scaffold: CMake presets, compiler settings, module helpers, docs, agent instructions.
- `Wasp3D` runtime library with stable C ABI v1 (`wasp.h`, `wasp_script.h`) and C++ API.
- Typed-Behavior Architecture: type registry, capabilities, behavior registry with compatibility checks.
- Reflection: fields (ranges, tooltips, flags) and methods bound from member pointers.
- Scene: generational handles, per-type pools, unrestricted hierarchy, world transforms, deferred destruction.
- Built-in types: EmptyObject, Camera, MeshObject, AudioEmitter, GuiElement, GuiText, Button.
- Script plugin loading and the reference `Example` language plugin.
- Null render backend; TheForge v1.63 submodule.
- `WaspTests` (22 tests) and `HelloWasp` C sample.
