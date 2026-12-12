# Rendering

## Boundary

`RenderBackend` (`Engine/Include/Wasp3D/Render/RenderBackend.h`) is the only
contract between the engine and graphics. The backend is chosen at engine
creation (`WaspEngineDesc.renderBackend`):

| Backend | Status | Use |
|---|---|---|
| `Null` | done | tests, servers, tools; runs the same scene extraction as GPU backends, never presents |
| `TheForge` | **Windows: Direct3D 12 and Vulkan, done (M1)**. Linux/Android (Vulkan) and macOS/iOS (Metal): next | games, editor viewports |

The core never includes TheForge headers. Everything TheForge-specific lives in
`Engine/Source/Render/TheForge/` and `cmake/WaspTheForge.cmake`.

## Surfaces: the host owns the window

The engine creates no windows ([ADR 0007](../Decisions/0007-host-owned-render-surfaces.md)).
A host (game launcher, editor, mobile activity/view controller) passes the native
surface through the C ABI:

```c
WaspRenderSurfaceDesc s = {0};
s.type = WASP_SURFACE_WIN32;   /* XLIB, WAYLAND, COCOA, ANDROID, UIKIT reserved */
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

## Graphics API selection

TheForge v1.63 compiles one API per binary, so the API is a build option
([ADR 0009](../Decisions/0009-graphics-api-chosen-at-build-time.md)):
`WASP_THEFORGE_API=D3D12` (default, preset `windows-msvc`) or `VULKAN` (preset
`windows-msvc-vulkan`). The backend source is shared; API-specific lines sit in
`#if defined(WASP_THEFORGE_API_VULKAN)` blocks. `wasp_engine_renderer_name`
reports which one is running. FSL shaders are compiled for the selected API
(`CompiledShaders/DIRECT3D12` or `CompiledShaders/VULKAN`).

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

## What the TheForge backend draws (M1)

Files: `Engine/Source/Render/TheForge/TheForgeRenderBackend.cpp` (the backend),
`TheForgeOSShim.cpp` (hooks TheForge's app framework would provide),
`TheForgeVendorStubs.c` (see Licensing below). Shaders: `Engine/Shaders/FSL/`.

Per frame, straight from the typed pools (TBA, no component lookups):

1. Every active `Camera` in every scene, sorted by `priority` (higher renders
   later, on top). The first pass clears color with its `clearColor`; every pass
   clears depth. View = inverse of the camera's world matrix.
2. Every active `MeshObject` with `visible`, grouped by primitive. `mesh` selects a
   built-in primitive: `builtin:cube` (also the fallback for empty and, until the
   M2 resource system, asset paths), `builtin:plane`, `builtin:sphere` (all unit
   size). `color` is the base color until materials exist.
3. One instanced draw per (camera, primitive). Per-instance data (clip transform,
   world 3x3, color) goes into a persistently mapped vertex stream, 128 bytes per
   instance, up to 16384 instances per frame; the pass needs no descriptor sets.
4. Simple directional lighting in the vertex shader.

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
  explicit source list (utilities, OS layer without the app framework, D3D12
  renderer for the selected API, resource loader), following
  `Examples_3/Unit_Tests/PC_VS2019/Libraries/{OS,Renderer}/*.vcxproj`. When
  updating the TheForge tag, re-check those lists.
- **Config without forking**: at configure time the module copies
  `Common_3/Application/Config.h` to `<build>/TheForge/WaspForgeConfig.h`,
  disables subsystems Wasp does not use (UI, fonts, Lua, profiler, zip FS, …),
  relaxes the "VS 2019 only" compiler check, and passes it through TheForge's
  `EXTERNAL_CONFIG_FILEPATH` hook.
- Windows SDK 10.0.26100 defines three IIDs that TheForge also defines; the module
  renames TheForge's copies (`WaspTF_IID_*`) inside its own library.
- **Shaders**: `wasp_add_fsl_shaders(<target> LIST shaders.list)` runs TheForge's
  FSL compiler (with TheForge's embedded Python 3.6) at build time and writes
  `CompiledShaders/<API>/*` next to the binaries. Add a shader by adding a
  `#vert`/`#frag` entry to `Engine/Shaders/FSL/shaders.list` and the `.fsl` file to
  the `DEPENDS` list in `Engine/CMakeLists.txt`.
- **Runtime files** next to the binaries (copied by `wasp_copy_theforge_runtime`):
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

## Next (rest of M1)

1. Linux (Vulkan; `WASP_SURFACE_XLIB` / `WAYLAND`): add TheForge's Linux OS sources
   (`OS/Linux`, `UnixFileSystem.c`, …) and `lin_gpu.data` to `WaspTheForge.cmake`,
   and a surface branch in the backend. Needs a Linux machine or CI to verify.
2. Android (Vulkan; `WASP_SURFACE_ANDROID`): same, plus TheForge's Android OS layer
   and the NDK preset.
3. Metal on macOS / iOS (`COCOA` / `UIKIT`), using TheForge's Xcode projects as the
   source-list reference.

## Later

Render graph, resource system (mesh/material assets: `MeshObjectData::mesh` is
already an asset path), GUI rendering for `Gui*` types, the visibility buffer
from TheForge samples, and multi-viewport for the editor.
