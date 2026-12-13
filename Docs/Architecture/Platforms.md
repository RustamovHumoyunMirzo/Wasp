# Platforms

## Support matrix

| Platform | Game runtime (`Wasp3D`) | Editor | Graphics (TheForge) | Toolchain |
|---|---|---|---|---|
| Windows 10/11 x64 | ✅ | ✅ | D3D12, Vulkan | MSVC (VS 2022 / 2026). MinGW builds the core only, without TheForge |
| Linux x64 | ✅ | ✅ | Vulkan | GCC 12+ / Clang 16+ |
| macOS (arm64, x64) | ✅ | ✅ | Metal | Xcode / Apple Clang |
| Android (arm64-v8a) | ✅ | ✅ | Vulkan | NDK r26+ (preset `android-arm64`) |
| iOS / iPadOS (arm64) | ✅ | ❌ **not supported** | Metal | Xcode (preset `ios-xcode`) |

**Runtime** means shipped games run there. **Editor** means the Wasp editor
application runs there. iOS is a runtime-only target: games are authored on
another platform and deployed to iOS. Editor code must never be compiled into iOS
builds (`WASP_PLATFORM_HAS_EDITOR` is undefined there).

Detection: `Engine/Include/wasp/wasp_platform.h` defines `WASP_PLATFORM_WINDOWS |
LINUX | MACOS | ANDROID | IOS`, plus `WASP_PLATFORM_APPLE`,
`WASP_PLATFORM_MOBILE`, `WASP_PLATFORM_DYNAMIC_PLUGINS` and
`WASP_PLATFORM_HAS_EDITOR`.

## Linking model

| | Desktop + Android | iOS |
|---|---|---|
| `Wasp3D` | shared library (`.dll`/`.so`/`.dylib`) | static library linked into the app |
| Script language plugins | shared `WaspScript<Lang>` found in the plugin directory | static library; the host calls `wasp_script_register_language(engine, wasp_script_plugin_entry_<Lang>(WASP_API_VERSION))` |
| CMake | `WASP_BUILD_SHARED=ON` (default) | `WASP_BUILD_SHARED=OFF` (forced by the iOS toolchain) |

App Store rules forbid loading code at runtime on iOS, so `ScriptHost::LoadPlugins`
returns `NotSupported` there. Static builds define `WASP_STATIC` and
`WASP_STATIC_PLUGINS` for every consumer. `WASP_SCRIPT_PLUGIN_ENTRY(Name)` gives
each plugin the right entry point in both models, so plugin code is identical
everywhere.

You can test the static model on desktop:
`cmake -B Build/static -DWASP_BUILD_SHARED=OFF` (the test suite runs the same way).

## Licensing note for app stores

Wasp is GPL-3.0-or-later, and a game that links `Wasp3D` is a combined work under
the GPL. The Apple App Store's terms of use add restrictions that the FSF and
others consider incompatible with GPLv3 (precedent: VLC was removed in 2011).
Shipping GPL games on iOS through the App Store therefore carries real legal risk
unless every copyright holder grants an additional permission. See
[ADR 0006](../Decisions/0006-license-gplv3.md). Google Play has no such conflict.

## Scripting constraints per platform

- **iOS**: no JIT (W^X). Script languages must run as interpreters or be
  ahead-of-time compiled (for example, Lua as an interpreter, or C# via AOT).
  Choosing a language (milestone M3) must account for this.
- **Android**: plugins ship inside the APK's native library folder
  (`lib/arm64-v8a/libWaspScript<Lang>.so`). The host passes that folder as
  `pluginDirectory` (see `Samples/HelloWaspAndroid`).

## Rules

- OS-specific code lives in `Engine/Source/Platform/` behind a small interface
  (`DynamicLibrary` is the pattern), and is selected with the `WASP_PLATFORM_*`
  macros, never with raw compiler macros elsewhere.
- Shared library naming: `Wasp3D.*`, `WaspScript<Lang>.*`, no `lib` prefix, except on
  Android, where the package manager installs only `lib*.so` from an APK:
  `libWasp3D.so`, `libWaspScript<Lang>.so` (`WASP_LIBRARY_PREFIX`, ADR 0027).
- File paths crossing the API are UTF-8.
- Every change must keep all five runtime targets buildable. Editor-only code
  must keep Windows, Linux, macOS and Android buildable and must stay out of iOS.
- Mobile targets (Android, iOS) share constraints: no console, the app
  lifecycle (suspend/resume) comes from the host, the file system is sandboxed,
  and thermal/battery budgets apply. Design APIs so the host drives the frame
  (`wasp_engine_tick`) and owns the window/surface.

## Verification status

CI (`.github/workflows/ci.yml`, [ADR 0027](../Decisions/0027-ci-and-platform-hosts.md))
builds every target below on each push, with warnings as errors. Hosted runners
have no real GPU except the Macs; TheForge ignores software Vulkan devices
(lavapipe, SwiftShader), so there the window hosts are checked to stop cleanly.

| Target | Verified |
|---|---|
| Windows (MinGW, shared + static) | ✅ CI and locally: builds, tests pass |
| Windows (MSVC, Debug + Release, D3D12 and Vulkan) | ✅ CI: builds, tests pass. Locally (with a GPU): `HelloWaspWindow` renders, presents and survives a simulated device loss, no debug/validation layer errors |
| Linux x64 (GCC, Clang; shared, static, ASan + UBSan) | ✅ CI: builds, tests pass, `HelloWasp` runs |
| Linux Vulkan (TheForge, `HelloWaspX11`) | ✅ CI: builds with GCC and Clang; on Xvfb the host stops cleanly (only lavapipe). ⏳ rendering on a Linux GPU not verified yet |
| macOS (core and Metal) | ✅ CI (macos-15): builds, tests pass, `HelloWaspCocoa` renders 60 frames and survives a simulated device loss |
| iOS (static core, Metal device and Simulator builds) | ✅ CI: builds. ⏳ not run: the Simulator's Metal rejects the 2x MSAA default textures TheForge v1.63 creates; needs a device |
| Android arm64 (TheForge) | ✅ CI: cross-built; the Gradle APK installs and starts on an x86_64 emulator (API 34, arm64 translation) and stops cleanly (SwiftShader only). ⏳ rendering on a device not verified yet |
| Android x86_64 (core) | ✅ CI: `WaspTests` and `HelloWasp` pass on the emulator |
