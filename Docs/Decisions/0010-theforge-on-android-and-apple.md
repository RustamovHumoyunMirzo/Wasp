# 0010: TheForge on Android (Vulkan) and Apple (Metal)

- Status: accepted (built in CI; macOS renders; Android and iOS rendering need devices, see ADR 0027)
- Date: 2026-12-12

## Context
The backend ran only on Windows. Android and Apple use TheForge's other OS layers,
which assume TheForge's application framework (`AndroidBase.cpp`, `macOSBase.mm`,
…) owns the app. Wasp does not use that framework: the host owns windows and the
main loop (ADR 0007). Specific constraints of TheForge v1.63:

- Android: the file system needs the app's `ANativeActivity` (data is read from
  the APK's assets through the `AAssetManager`) and a `PathStatement.txt` asset
  that maps its resource directories. The Vulkan renderer always uses Android
  Frame Pacing (Swappy) and reads the activity from the framework's global
  `gWindow`. TheForge has an Android renderer only for arm64-v8a.
- Apple: `IGraphics.h` holds Metal (`id<MTL…>`) members, so every file that
  includes it is Objective-C++ with ARC. Time functions live in the framework.
- TheForge v1.63 has no OpenGL / OpenGL ES or Direct3D 11 renderer.

## Decision
- **C ABI:** add `wasp_android_set_activity(void* activity)`, called before
  `wasp_engine_create`. It returns `WASP_ERROR_NOT_SUPPORTED` elsewhere. This is a
  new function rather than a new `WaspEngineDesc` field, because the struct layout
  is frozen (CApi.md).
- **Android data:** the build stages `<build>/assets` (`PathStatement.txt` from
  `Engine/Config/PathStatement.Android.txt`, `CompiledShaders/ANDROID_VULKAN`,
  `GPUConfig/gpu.data`, `GPUConfig/gpu.cfg`) for the host's APK. The validation
  layer `.so` goes next to `Wasp3D.so`, for the APK's native library folder.
- **Framework stand-ins** in `TheForgeOSShim.cpp`: the Android `gWindow` and
  `AndroidAttachToCurrentThread` (fed by the host's surface and activity), and
  the Apple time functions. The rest of TheForge's frameworks stays out.
- **Apple:** TheForge's renderer and the backend file are compiled as
  Objective-C++ with `-fobjc-arc`. The host passes an `NSView*` / `UIView*` whose
  layer is a `CAMetalLayer`.
- **Surfaces:** each build accepts the one surface type its platform uses
  (`WIN32`, `ANDROID`, `COCOA`, `UIKIT`).
- **Device loss:** TheForge reports device loss only on Windows. Elsewhere the
  backend rebuilds the device on a GPU switch request.
- **No OpenGL / D3D11:** Wasp gets no OpenGL or Direct3D 11 renderer through
  TheForge. Vulkan covers Android 10+ and Linux. Metal covers Apple. D3D12 and
  Vulkan cover Windows 10+.

## Consequences
- Android hosts make two calls: set the activity, then the surface. They also
  package `assets/` and the `.so` files. A Gradle sample is still to write.
- Android x86_64 (the emulator) keeps the Null renderer, so GPU checks on Android
  need an arm64 device or an arm64 emulator image.
- The Apple build is unverified until someone builds it on a Mac.
- Shader translation to Metal (FSL → `.metal`) has been checked on Windows.
  Compiling it needs `xcrun metal`.
- Devices without Vulkan or Metal (old Android, GPUs older than D3D12) are not
  supported. Supporting them would need a separate Wasp backend.
