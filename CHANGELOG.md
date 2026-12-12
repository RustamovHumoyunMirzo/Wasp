# Changelog

All notable changes. Format: [Keep a Changelog](https://keepachangelog.com/), versioning: SemVer.
C ABI changes are always listed with the `WASP_API_VERSION` they belong to.

## [Unreleased]
### Added
- **TheForge render backend (Direct3D 12, Windows/MSVC)**, milestone M1: TheForge
  v1.63 built as a CMake static library (`cmake/WaspTheForge.cmake`, ADR 0008),
  FSL shaders compiled at build time (`Engine/Shaders/FSL`), instanced forward pass
  per `Camera` (priority, `clearColor`, reverse-Z) over built-in primitives
  (`builtin:cube|plane|sphere`). `windows-msvc` preset enables it.
- C ABI (`WASP_API_VERSION` 1, additive, ADR 0007): `WaspSurfaceType`,
  `WaspRenderSurfaceDesc`, `wasp_engine_set_render_surface`,
  `wasp_engine_resize_render_surface`, `WaspRenderStats`,
  `wasp_engine_render_stats`, `wasp_engine_renderer_name`.
- `WASP_D3D12_AGILITY_SDK_EXPORTS()` in `wasp_platform.h` for hosts that opt into
  the D3D12 Agility SDK.
- `MeshObject.color` field (base color until materials exist).
- `Samples/HelloWaspWindow` (Win32 C host) and the `HelloWaspWindowRenders` GPU
  test (label `gpu`); `CApiRenderSurfaceAndStats` unit test.
- `DynamicLibrary::ThisModuleDirectory()` (Windows + POSIX).
- Vulkan for the TheForge backend on Windows: `WASP_THEFORGE_API` option
  (`D3D12`/`VULKAN`, ADR 0009), `windows-msvc-vulkan` presets, Khronos validation
  layer copied and found via `VK_LAYER_PATH`.
- Device-lost recovery in the TheForge backend; `WaspRenderStats.deviceResets`
  (appended before any release); debug hook `WASP_SIMULATE_DEVICE_LOST_AT_FRAME`;
  `HelloWaspWindowRecoversDevice` GPU test.
- `Engine/Config/gpu.cfg`: Wasp's GPU selection rules (prefer the higher preset GPU).
- `Platform/Environment` helpers (`SetEnvironmentIfUnset`, `GetEnvironment`).
- Android: `android-x86_64` preset (emulator) next to `android-arm64`; both now
  build the tests and samples. Cross-built with NDK r27, 0 warnings.
- TheForge backend on Android arm64 (Vulkan, preset `android-arm64-theforge`):
  Android OS layer, Swappy, APK asset staging (`<build>/assets`,
  `Engine/Config/PathStatement.Android.txt`), `WASP_SURFACE_ANDROID`. Cross-built;
  not run yet (ADR 0010).
- C ABI: `wasp_android_set_activity` (additive; `WASP_ERROR_NOT_SUPPORTED` off Android).
- TheForge backend on macOS / iOS (Metal, presets `macos-xcode-metal`,
  `ios-xcode-metal`): Objective-C++ build, `WASP_SURFACE_COCOA` / `UIKIT`. Not built
  yet (needs a Mac).
- The FSL build step uses a system Python 3 on non-Windows hosts.
- Fixed: a failed TheForge initialization left its use count raised.
- Licensed under GPL-3.0-or-later: `LICENSE`, SPDX headers on all source files,
  ADR 0006, `Docs/ThirdParty.md`, licensing rules for contributors and agents.
- iOS as a game-runtime target (no editor on iOS): `wasp_platform.h` detection macros,
  `WASP_BUILD_SHARED` (static Wasp3D + plugins), `WASP_SCRIPT_PLUGIN_ENTRY` macro,
  `ios-xcode` and `android-arm64` presets, ADR 0005, platform matrix docs.
### Changed
- Rewrote `ConceptTBA.txt`: identity vs. behavior, capabilities, scopes, invariants,
  comparison with inheritance/ECS, and a glossary.
- `ScriptHost::LoadPlugins` returns `NotSupported` where runtime loading is forbidden (iOS).
- Tests run from the directory of their executable (fixes multi-config MSVC builds).
- `RenderBackend` interface: `SetSurface`, `ResizeSurface`; `RenderStats` gains
  `drawCalls` and `presented`.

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
