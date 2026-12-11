# Rendering

## Boundary

`RenderBackend` (`Engine/Include/Wasp3D/Render/RenderBackend.h`) is the only
contract between the engine and graphics. The backend is chosen at engine
creation (`WaspEngineDesc.renderBackend`):

| Backend | Status | Use |
|---|---|---|
| `Null` | done | tests, servers, tools; runs the same scene extraction as GPU backends |
| `TheForge` | milestone M1 | D3D12 / Vulkan (Windows, Linux, Android), Metal (macOS, iOS) |

The core never includes TheForge headers. Everything TheForge-specific lives in
`Engine/Source/Render/TheForge/` and `cmake/WaspTheForge.cmake`.

## TheForge

- Submodule `ThirdParty/TheForge`, pinned to **v1.63** (shallow clone). To update,
  check out a new tag in the submodule, rebuild and test, then record the change in
  the changelog.
- Before the first build, run TheForge's `PRE_BUILD` script (`PRE_BUILD.bat` /
  `PRE_BUILD.command`). It downloads art assets and tools. Wasp needs only the
  tools.
- TheForge ships per-platform projects instead of CMake. Its runtime is split into
  **OS** (`Common_3/OS`, `Common_3/Utilities`) and **Renderer**
  (`Common_3/Graphics`, `Common_3/Resources`). See
  `Examples_3/Unit_Tests/PC_VS2019/Libraries/{OS,Renderer}/*.vcxproj` for the
  per-platform source lists and defines.
- Shaders are written in **FSL** (Forge Shading Language) and compiled by
  `Common_3/Tools/ForgeShadingLanguage` (Python) to HLSL / GLSL / MSL at build
  time.
- Windows requires **MSVC**: TheForge does not support MinGW.
- iOS uses TheForge's Metal backend and its iOS Xcode projects as the source-list
  reference. Libraries are static there.

## M1 plan: TheForge backend

1. `cmake/WaspTheForge.cmake`: build static `TheForgeOS` and `TheForgeRenderer`
   libraries from the source lists in the `.vcxproj` files (per platform), with the
   same defines. Remove the `FATAL_ERROR` placeholder.
2. Add a CMake function to run the FSL compiler on `Engine/Shaders/*.fsl` →
   generated shaders + headers in the build tree.
3. `Engine/Source/Render/TheForge/TheForgeRenderBackend.cpp`: renderer/queue/
   swapchain init (`initRenderer`, `initQueue`, `addSwapChain`), and a basic
   forward pass that draws `MeshObject`s through each `Camera` (sorted by
   `priority`, cleared with `clearColor`).
4. Window/surface ownership: the host passes a native window/surface handle
   (HWND, X11/Wayland, NSView/CAMetalLayer, ANativeWindow, UIView/CAMetalLayer)
   through a new `WaspEngineDesc` field (ABI addition plus ADR). The editor or game
   host owns the windows; the engine owns none. This is required on Android and
   iOS, where the OS controls the surface lifecycle.
5. Convert `wasp::Mat4` to TheForge vectormath at this boundary only.

## Later

Render graph, resource system (mesh/material assets: `MeshObjectData::mesh` is
already an asset path), GUI rendering for `Gui*` types, the visibility buffer
from TheForge samples, and multi-viewport for the editor.
