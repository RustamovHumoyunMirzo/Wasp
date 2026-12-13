# Building

## Requirements

- CMake ≥ 3.24, Ninja
- A C++20 compiler: MSVC 19.38+ (VS 2022 17.8+ / VS 2026), GCC 12+, Clang 16+
- Git (submodules)

```sh
git clone <repo> Wasp && cd Wasp
git submodule update --init --depth 1   # TheForge, Basis Universal, Lua
```

## Presets

| Preset | Generator | Notes |
|---|---|---|
| `ninja-debug` / `ninja-release` | Ninja | any host compiler on PATH |
| `windows-msvc` | Visual Studio 18 2026, x64 | MSVC; turns on the TheForge backend with Direct3D 12. Build presets `windows-msvc-debug` / `-release` |
| `windows-msvc-vulkan` | Visual Studio 18 2026, x64 | same with Vulkan (`WASP_THEFORGE_API=VULKAN`). Build presets `windows-msvc-vulkan-debug` / `-release` |
| `macos-xcode` | Xcode | |
| `macos-xcode-metal` | Xcode | same with the TheForge backend on Metal (not built yet) |
| `ios-xcode` | Xcode, iOS arm64 | runtime only, static libraries, no tests/samples |
| `ios-xcode-metal` | Xcode, iOS arm64 | same with the TheForge backend on Metal (not built yet) |
| `android-arm64` | Ninja + NDK toolchain | devices. Needs `ANDROID_NDK_HOME`. Builds `Wasp3D.so`, the script plugin, `WaspTests` and `HelloWasp`; package the `.so` files with Gradle. Build preset of the same name |
| `android-x86_64` | Ninja + NDK toolchain | same for the x86_64 emulator; run `WaspTests`/`HelloWasp` with `adb push` + `adb shell`. Null renderer only: TheForge has no x86_64 Android renderer |
| `android-arm64-theforge` | Ninja + NDK toolchain | `android-arm64` with the TheForge backend (Vulkan). Also stages `<build>/assets` for the APK (see `Docs/Architecture/Rendering.md`) |

```sh
cmake --preset ninja-debug
cmake --build --preset ninja-debug
ctest --preset ninja-debug
```

All binaries go to `Build/<preset>/bin/` (`bin/<Config>/` with Visual Studio):
`Wasp3D`, `WaspScript*` plugins, `HelloWasp`, `WaspTests`, and with TheForge also
`HelloWaspWindow`, `CompiledShaders/`, `gpu.data`, `dxcompiler.dll`,
`amd_ags_x64.dll` and `D3D12/`.

```sh
cmake --preset windows-msvc
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug          # add -LE gpu on machines without a desktop/GPU
Build/windows-msvc/bin/Debug/HelloWaspWindow   # renders until closed; --frames N to auto-exit
```

## Options

| Option | Default | Meaning |
|---|---|---|
| `WASP_BUILD_TESTS` | ON | build `WaspTests` |
| `WASP_BUILD_SAMPLES` | ON | build `Samples/` |
| `WASP_BUILD_TOOLS` | ON (OFF on Android and iOS) | build `Tools/` (`WaspCook`) |
| `WASP_BUILD_SHARED` | ON (OFF on iOS) | shared `Wasp3D` + plugins. OFF = static libraries + host-registered languages (the iOS model, testable on desktop) |
| `WASP_WITH_THEFORGE` | OFF (ON in the `*-msvc*`, `*-theforge` and `*-metal` presets) | build the TheForge render backend: Windows (MSVC, not MinGW), Android arm64, macOS, iOS. Configuration stops with an explanation elsewhere (Linux for now) |
| `WASP_WARNINGS_AS_ERRORS` | ON | `-Werror` / `/WX` on Wasp targets (not third-party) |
| `WASP_ENABLE_ASSERTS` | OFF | keep `WASP_ASSERT` in release builds |
| `WASP_THEFORGE_API` | platform default | graphics API compiled into the TheForge backend, one per build: `D3D12` (default) or `VULKAN` on Windows, `VULKAN` on Android, `METAL` on Apple |
| `WASP_THEFORGE_DIR` | `ThirdParty/TheForge` | TheForge checkout |

## Windows notes

- **MinGW**: the build copies the toolchain's `libstdc++-6.dll`,
  `libgcc_s_seh-1.dll` and `libwinpthread-1.dll` into `bin/`. Otherwise a
  different MinGW on PATH (Git's, for example) can be picked up, and the program
  fails with `0xc0000139`.
- **MSVC**: to install it, open the Visual Studio Installer and add the
  "Desktop development with C++" workload (MSVC v14x + Windows SDK). Then use the
  `windows-msvc` preset or a "Developer PowerShell" with the Ninja presets.
  Verified with MSVC 14.50 (Build Tools 18) and Windows SDK 10.0.26100.
- **TheForge** builds only with MSVC. Its first build takes a few minutes; shaders
  are compiled by TheForge's FSL compiler with its embedded Python (no system
  Python needed). Details and licensing: `Docs/Architecture/Rendering.md`.
- Debugging crashes without Visual Studio: `cdb.exe` from the Windows SDK
  (`C:\Program Files (x86)\Windows Kits\10\Debuggers\x64`), e.g.
  `cdb -g -G -c "kn 25; q" HelloWaspWindow.exe --frames 5`. The D3D12 debug layer
  writes validation messages to the debugger output.

## Tests

`Tests/` holds one executable built from many files, with a self-registering
framework (`WaspTest.h`):

```cpp
WASP_TEST(MyFeatureWorks) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    WASP_CHECK(...);
}
```

Tests run from their executable's folder so that they can load plugins. Add a new
test file to `Tests/CMakeLists.txt`. Tests that need a GPU and a desktop session
carry the `gpu` label (`HelloWaspWindowRenders`, and in Debug
`HelloWaspWindowRecoversDevice`); exclude them with `ctest -LE gpu`.
