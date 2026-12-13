# 0027: CI on GitHub Actions; one demo scene for every platform host

- Status: accepted
- Date: 2026-12-13

## Context

M1 left three platforms written but never built or run: Linux (no Vulkan
backend yet), macOS/iOS (needs a Mac) and Android (cross-built, never run). The
project is now on GitHub, whose hosted runners cover Windows, Linux and macOS,
and run Android emulators and iOS Simulators. Only the macOS runners have a
(virtual) GPU; elsewhere Vulkan is software only (Mesa's lavapipe, SwiftShader),
and TheForge ignores CPU-type Vulkan devices.

## Decision

- **One workflow, `.github/workflows/ci.yml`**, on every push and pull request:
  - Windows: MSVC (D3D12 and Vulkan, Debug and Release), MinGW (shared and static).
  - Linux: GCC and Clang, a static build, and ASan + UBSan (`WASP_SANITIZERS`).
  - Linux Vulkan: the TheForge backend and the X11 host under Xvfb.
  - macOS: core tests, and the Metal backend with the Cocoa host, which renders.
  - iOS: static core build, Metal device and Simulator builds of the UIKit app.
  - Android: the arm64 TheForge preset, plus an emulator job (x86_64, API 34) that
    runs the unit tests and installs and starts the Gradle-built arm64 APK
    through the image's binary translation.
- **No supported GPU is an error, not a crash.** TheForge crashes in
  `initRenderer` when it finds no usable adapter; the backend first counts adapters
  with a throwaway `RendererContext` and fails engine creation with
  `WASP_ERROR_NOT_SUPPORTED`. Where CI has only software Vulkan (Linux, Android),
  `expect-frames.sh` and the emulator script accept either every frame presented
  or that clean stop, and report the latter as "rendering not verified".
- **Failures explain themselves without signing in.** Every step runs through
  `.github/scripts/ci-run.sh`, which keeps its output; on failure
  `ci-report.sh` turns the error lines into annotations, which the public run
  page shows. (Raw job logs need a signed-in account.)
- **Linux renders through TheForge's Vulkan renderer** with X11 (Xlib) and Wayland
  surfaces both compiled in, as TheForge's own Linux build does. The host picks one
  with `WASP_SURFACE_XLIB` or `WASP_SURFACE_WAYLAND`.
- **One demo scene, many hosts.** `Samples/Common/DemoScene.c` (C, C ABI only)
  builds and animates the scene; each host owns only its window and loop:
  `HelloWaspWindow` (Win32), `HelloWaspX11` (Linux), `HelloWaspCocoa` (macOS),
  `HelloWaspUIKit` (iOS app), `HelloWaspAndroid` (NativeActivity, Gradle). Every host
  accepts `--frames N` (Android: intent extra `frames`) and exits 0 only if every
  frame was presented, which is what CI checks.
- **Android library names keep the `lib` prefix** (`libWasp3D.so`,
  `libWaspScript<Lang>.so`): Android installs only `lib*.so` files from an APK.
  Other platforms keep `Wasp3D.*` / `WaspScript<Lang>.*`. Plugin discovery
  follows the platform's name.
- **Simulator: build only.** FSL builds iOS Metal libraries with
  `xcrun -sdk iphoneos`; Simulator builds (`ios-simulator-metal`) put a generated
  `xcrun` wrapper first on the shader compiler's PATH that switches to the
  Simulator SDK. The app does not run there: TheForge v1.63 creates 2x MSAA
  default textures at startup, which the Simulator's Metal device rejects. We do
  not edit TheForge, so iOS runs need a device.
- **Linux validation layer from the system.** TheForge's prebuilt Linux layer did
  not load with Ubuntu's Vulkan loader; debug builds use the distribution's layer
  when installed and skip validation otherwise.
- A bare file name given to the dynamic library loader means the current
  directory on every platform (as on Windows), not the system library path.

## Consequences

- Every push builds every runtime target with warnings as errors and runs the
  tests on Windows, Linux, macOS and Android (emulator). Rendering is verified on
  macOS in CI and on Windows locally (`ctest -L gpu` needs a GPU).
- Rendering on Linux, Android and iOS still needs real hardware: CI only proves
  those hosts build, start and stop cleanly without a GPU.
- Changes to a host's scene go in one file; a new platform host is a window and a loop.
