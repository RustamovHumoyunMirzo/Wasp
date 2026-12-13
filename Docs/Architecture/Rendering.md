# Rendering

## Boundary

`RenderBackend` (`Engine/Include/Wasp3D/Render/RenderBackend.h`) is the only
contract between the engine and graphics. The backend is chosen at engine
creation (`WaspEngineDesc.renderBackend`):

| Backend | Status | Use |
|---|---|---|
| `Null` | done | tests, servers, tools; runs the same scene extraction as GPU backends, never presents |
| `TheForge` | **Windows (Direct3D 12, Vulkan) and macOS (Metal): built and rendering (M1)**. Linux (Vulkan), Android arm64 (Vulkan), iOS (Metal): built in CI, rendering needs a real GPU to verify ([Platforms](Platforms.md#verification-status)) | games, editor viewports |

TheForge v1.63 has no OpenGL, OpenGL ES or Direct3D 11 renderer, so Wasp has none
([ADR 0010](../Decisions/0010-theforge-on-android-and-apple.md)).

The core never includes TheForge headers. Everything TheForge-specific lives in
`Engine/Source/Render/TheForge/` and `cmake/WaspTheForge.cmake`.

## Surfaces: the host owns the window

The engine creates no windows ([ADR 0007](../Decisions/0007-host-owned-render-surfaces.md)).
A host (game launcher, editor, mobile activity/view controller) passes the native
surface through the C ABI:

```c
WaspRenderSurfaceDesc s = {0};
s.type = WASP_SURFACE_WIN32;   /* ANDROID, COCOA, UIKIT on those platforms; XLIB, WAYLAND reserved */
s.window = hwnd;
s.width = 1280; s.height = 720; s.vsync = 1;
wasp_engine_set_render_surface(engine, &s);   /* NULL detaches */
wasp_engine_resize_render_surface(engine, w, h); /* on WM_SIZE etc.; 0x0 pauses */
wasp_engine_tick(engine, dt);                 /* updates, then renders + presents */
wasp_engine_render_stats(engine, &stats);     /* cameras, meshes, draw calls, presented */
```

Without a surface the backend still runs scene extraction, so stats work headless.
The `Null` backend accepts any surface and never presents.
`Samples/HelloWaspWindow` is the reference host (pure C, Win32).

| Platform | Surface | `window` | Also needed |
|---|---|---|---|
| Windows | `WASP_SURFACE_WIN32` | `HWND` | – |
| Android | `WASP_SURFACE_ANDROID` | `ANativeWindow*` | `wasp_android_set_activity(activity)` **before** `wasp_engine_create`; package `<build>/assets` as APK assets |
| macOS | `WASP_SURFACE_COCOA` | `NSView*` whose layer is a `CAMetalLayer` (e.g. `MTKView`) | – |
| iOS | `WASP_SURFACE_UIKIT` | `UIView*` whose `layerClass` is `CAMetalLayer` | – |

A build accepts only its platform's surface type; anything else returns
`WASP_ERROR_NOT_SUPPORTED`.

## Graphics API selection

TheForge v1.63 compiles one API per binary, so the API is a build option
([ADR 0009](../Decisions/0009-graphics-api-chosen-at-build-time.md)):

| Platform | `WASP_THEFORGE_API` | Presets | Shaders (`CompiledShaders/…`) |
|---|---|---|---|
| Windows | `D3D12` (default) or `VULKAN` | `windows-msvc`, `windows-msvc-vulkan` | `DIRECT3D12`, `VULKAN` |
| Android (arm64-v8a only) | `VULKAN` | `android-arm64-theforge` | `ANDROID_VULKAN` |
| macOS / iOS | `METAL` | `macos-xcode-metal`, `ios-xcode-metal` | `MACOS`, `IOS` |

The backend source is shared. API- and platform-specific lines sit in
`#if defined(WASP_THEFORGE_API_*)` / `WASP_PLATFORM_*` blocks.
`wasp_engine_renderer_name` reports which API is running.

Vulkan needs no SDK: TheForge bundles the headers, volk (loads the system
`vulkan-1.dll` at runtime) and `glslangValidator`. In debug builds TheForge
enables `VK_LAYER_KHRONOS_validation`; the build copies the layer next to the
binaries and the backend points `VK_LAYER_PATH` there (unless already set).

## Device loss

TheForge reports a lost/removed device through `requestReset()`
(`TheForgeOSShim.cpp` records it). At the start of the next frame the backend
tears down and recreates its device-level state (renderer, queue, shaders, mesh
and instance buffers) and then the surface resources, keeping TheForge's
process-wide memory/file-system/log state. `WaspRenderStats.deviceResets` counts
recoveries. If recreation fails, frames are skipped and an error is logged.

Debug builds can simulate it: `WASP_SIMULATE_DEVICE_LOST_AT_FRAME=N` forces
recovery at frame N (used by the `HelloWaspWindowRecoversDevice` test).
TheForge reports device loss only on Windows. On other platforms the backend
rebuilds the device when TheForge requests a GPU switch.

## Android

- Host: call `wasp_android_set_activity(ANativeActivity*)` before
  `wasp_engine_create`, then attach the `ANativeWindow*` as a surface. Detach it
  in `onNativeWindowDestroyed` and attach it again when the window comes back.
- The build stages `<build>/assets` for the APK: `PathStatement.txt` (from
  `Engine/Config/PathStatement.Android.txt`, which maps TheForge's resource
  directories), `CompiledShaders/ANDROID_VULKAN/`, and `GPUConfig/gpu.data` and
  `gpu.cfg`. Package that folder as the APK's assets, and the `.so` files
  (including the debug validation layer) as its native libraries.
- TheForge's Vulkan renderer uses Android Frame Pacing (Swappy, linked
  statically). `TheForgeOSShim.cpp` provides the `gWindow` / `AndroidAttachToCurrentThread`
  that Swappy setup reads.
- Only arm64-v8a: TheForge has no Android x86_64 renderer, so the x86_64 emulator
  build (`android-x86_64`) uses the Null renderer.

## Apple (Metal)

- `IGraphics.h` contains Metal types, so TheForge's renderer, `TheForgeOSShim.cpp`
  and `TheForgeRenderBackend.cpp` compile as Objective-C++ with ARC
  (`wasp_theforge_source_properties` in `WaspTheForge.cmake`).
- Shaders compile with `xcrun metal` at build time, so they need Xcode. FSL calls
  `xcrun -sdk iphoneos`; Simulator builds (`ios-simulator-metal`) put a generated
  `xcrun` wrapper first on its PATH that switches to the Simulator SDK.
- TheForge's C and C++ sources compile as Objective-C / Objective-C++ (as in its
  Xcode project); apps link Metal, MetalKit, QuartzCore, CoreGraphics, CoreVideo,
  IOKit and AppKit or UIKit through `Wasp::TheForge`.
- The iOS Simulator cannot run the backend: TheForge v1.63 creates 2x MSAA default
  textures at startup, which the Simulator's Metal device rejects.
- TheForge's time functions live in its Apple app framework. The shim
  re-implements them.

## What the TheForge backend draws (M1)

Files: `Engine/Source/Render/TheForge/TheForgeRenderBackend.cpp` (the backend),
`TheForgeOSShim.cpp` (hooks TheForge's app framework would provide),
`TheForgeVendorStubs.c` (see Licensing below). Shaders: `Engine/Shaders/FSL/`.

Per frame, straight from the typed pools (TBA, no component lookups):

1. Every active `Camera` in every scene, sorted by `priority` (higher renders
   later, on top). The first pass clears color with its `clearColor`; every pass
   clears depth. View = inverse of the camera's world matrix.
2. Every active `MeshObject` with `visible`, grouped by mesh. `mesh` is a
   resource path (`Docs/Architecture/Resources.md`): `builtin:cube` (also for
   empty), `builtin:plane`, `builtin:sphere`, or an asset such as
   `Meshes/pyramid.obj`, and `material` a `.wmat` or glTF material
   (metallic-roughness PBR, [ADR 0022](../Decisions/0022-pbr-materials.md)).
   Meshes and textures upload on first use and again after `Reload`. Objects
   whose mesh is still loading or failed draw nothing; maps still loading use
   the default (white, or a flat normal map).
3. One instanced draw per (camera, mesh, material, sampler, pipeline).
   - Textures keep one GPU copy per color space in use (color maps sRGB, data
     maps linear). They upload in their own format: RGBA8 or a block format
     the GPU samples. At startup the backend reports those formats to the
     ResourceManager (`FORMAT_CAP_READ`,
     [ADR 0024](../Decisions/0024-basis-universal-and-block-formats.md)).
   - Each distinct material (five maps plus its constants) gets a `PerBatch`
     descriptor set. The constants (`MaterialData.h.fsl`: factors, plus a UV
     matrix, offset and UV set per map) are a 256-byte slot of one
     persistently mapped buffer, bound by range.
   - Each `SamplerSettings` value gets a `Persistent` set
     (`Engine/Shaders/FSL/Wasp.srt.h`).
   - The caches flush, after waiting for the GPU, when full or when a texture
     is replaced.
   - Per-instance data (clip transform, world transform, color, camera
     position) goes into a persistently mapped vertex stream: 144 bytes per
     instance, up to 16384 instances per frame. The vertex layout uses 14
     attributes (TheForge allows 15), including a second UV set.
4. Four mesh pipelines: opaque or transparent, back-face culled or
   double-sided.
   - Opaque and alpha-masked objects (`clip()` below the cutoff) draw first.
   - Blended objects use weighted blended order-independent transparency
     ([ADR 0025](../Decisions/0025-oit-material-constants-texture-transforms.md)),
     with no sorting:
     - they accumulate into an RGBA16F target (weighted premultiplied color)
       and an R8 target (revealage), depth-tested against the opaque depth
       without depth writes (`MeshOit.frag.fsl`);
     - a fullscreen pass (`OitComposite.frag.fsl`) blends the average over the
       opaque image.
   - Cameras without transparent objects skip both passes.
5. Per-pixel lighting (`MeshShading.h.fsl`, shared by both fragment shaders),
   with texture transforms applied per map: Cook-Torrance GGX specular,
   Lambert diffuse, normal mapping (tangent frame from the vertex tangent),
   occlusion and emissive; one fixed sun and a sky/ground ambient term with an
   analytic environment BRDF, until light objects exist.

Conventions at the boundary: `wasp::Mat4` is column-major, right-handed;
`Camera::Projection()` returns a regular 0..1 depth projection and the backend
flips it to **reverse-Z** (D32 float, clear 0, `GEQUAL`). Front faces are
counter-clockwise; back faces are culled. The swapchain is sRGB, so colors in
Wasp are linear.

Frames in flight: 2 (TheForge `GpuCmdRing` + fences); the instance stream is
double-buffered.

## TheForge build integration

- Submodule `ThirdParty/TheForge`, pinned to **v1.63** (shallow). Never edited.
  TheForge's `PRE_BUILD` script is **not** needed: the shader compiler, its
  embedded Python and DXC are part of the checkout.
- `cmake/WaspTheForge.cmake` builds the static library `Wasp::TheForge` from an
  explicit source list (utilities, the platform's OS layer without the app
  framework, the renderer for the selected API, resource loader), following
  TheForge's own projects: `Examples_3/Unit_Tests/PC_VS2019/Libraries`,
  `Android_VS2019/Libraries` and `macOS_Xcode/The-Forge`. When updating the
  TheForge tag, re-check those lists.
- **Config without forking**: at configure time the module copies
  `Common_3/Application/Config.h` to `<build>/TheForge/WaspForgeConfig.h`,
  disables subsystems Wasp does not use (UI, fonts, Lua, profiler, zip FS, …),
  relaxes the "VS 2019 only" compiler check, and passes it through TheForge's
  `EXTERNAL_CONFIG_FILEPATH` hook.
- Windows SDK 10.0.26100 defines three IIDs that TheForge also defines; the module
  renames TheForge's copies (`WaspTF_IID_*`) inside its own library.
- **Shaders**: `wasp_add_fsl_shaders(<target> LIST shaders.list)` runs TheForge's
  FSL compiler at build time and writes `CompiledShaders/<API>/*` into the data
  folder (next to the binaries, or `<build>/assets` on Android). On Windows hosts
  it uses TheForge's embedded Python 3.6; on other hosts a system Python 3. Add a shader by adding a
  `#vert`/`#frag` entry to `Engine/Shaders/FSL/shaders.list` and the `.fsl` file to
  the `DEPENDS` list in `Engine/CMakeLists.txt`.
- **Runtime files** (copied by `wasp_copy_theforge_runtime`; on Android the data
  goes to `<build>/assets` instead, see above). On Windows, next to the binaries:
  `CompiledShaders/`, `gpu.data` (TheForge's GPU database), `gpu.cfg` (Wasp's GPU
  selection rules, `Engine/Config/gpu.cfg`: prefers the GPU with the higher preset,
  usually the discrete one), `amd_ags_x64.dll`; for D3D12 also `dxcompiler.dll` and
  `D3D12/` (the Agility SDK, used only if the host opts in; see below); for Vulkan
  `VkLayer_khronos_validation.dll/.json`. The backend finds them through the directory of the binary that
  contains Wasp3D (`DynamicLibrary::ThisModuleDirectory()`).
- **D3D12 Agility SDK**: D3D12 reads `D3D12SDKVersion`/`D3D12SDKPath` exports from
  the *executable* only. A host opts in with `WASP_D3D12_AGILITY_SDK_EXPORTS()`
  (`<wasp/wasp_platform.h>`); otherwise the OS's D3D12 runtime is used.
- **Logging**: TheForge warnings and errors are forwarded to Wasp's log (so host
  log callbacks see them). TheForge also prints its own log to stdout and the
  debugger; v1.63 has no switch for that. Debug builds also print TheForge's
  memory-leak report at shutdown and write `Wasp.memleaks`. One warning appears
  on every start: TheForge reminds that shader hot-reload (`ReloadServer`) is
  disabled; Wasp disables it on purpose.
- Windows requires **MSVC** (the `windows-msvc` preset turns the backend on).
  TheForge does not support MinGW.

### Licensing

Wasp is GPLv3, so only GPL-compatible vendor code is linked
([ADR 0008](../Decisions/0008-theforge-static-build-and-vendor-libraries.md)).
TheForge's D3D12 renderer references NVIDIA NVAPI and Microsoft
WinPixEventRuntime unconditionally; both are proprietary. Wasp does not link them:
`TheForgeVendorStubs.c` provides "not available" implementations, the same path
TheForge takes on machines without those runtimes. Effect: no NVIDIA driver
version line in the log and no PIX capture markers. See `Docs/ThirdParty.md`.

## Linux (Vulkan)

- TheForge's Linux OS layer (`OS/Linux`, `UnixFileSystem.c`, cpu_features) as in
  its SteamOS project. Xlib and Wayland surfaces are both compiled in; the host
  picks one with `WASP_SURFACE_XLIB` (`Display*` + `Window`) or
  `WASP_SURFACE_WAYLAND` (`wl_display*` + `wl_surface*`). Needs the X11 and Wayland
  client headers (`libx11-dev`, `libwayland-dev`); `libvulkan` is loaded at runtime.
- GPU rules: TheForge's desktop `gpu.data` (the Windows list).
- Debug builds use the system's Khronos validation layer when installed
  (`vulkan-validationlayers`); TheForge's prebuilt one does not load with every
  distribution's loader, so it is not bundled.
- FSL runs a copy of TheForge's bundled `glslangValidator` (checked in without the
  executable bit).

## No supported GPU

TheForge ignores CPU/software Vulkan devices (Mesa's lavapipe, SwiftShader) and
crashes when no adapter is left. The backend counts usable adapters with a
throwaway `RendererContext` first; with none, engine creation fails with
`WASP_ERROR_NOT_SUPPORTED` and "no supported GPU". CI relies on this on its
GPU-less Linux and Android runners.

## Next

1. Render on real hardware: an arm64 Android device, an iOS device, a Linux GPU.

## Later

Render graph, light objects, shadows and image-based lighting, GUI rendering for `Gui*` types, the visibility buffer
from TheForge samples, and multi-viewport for the editor.
