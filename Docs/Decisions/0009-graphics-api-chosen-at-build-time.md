# 0009: The TheForge graphics API is chosen at build time

- Status: accepted
- Date: 2026-12-12

## Context
TheForge v1.63 compiles exactly one graphics API into a binary: `GraphicsConfig.h`
includes D3D12 on Windows unless `FORGE_EXPLICIT_RENDERER_API_VULKAN` is defined,
Vulkan on Linux and Android, and Metal on Apple platforms. Runtime API switching
existed in older TheForge versions and is not available here. Linux and Android
use the Vulkan path, which this Windows-only development machine cannot run
natively; Windows also has Vulkan drivers.

## Decision
- CMake option `WASP_THEFORGE_API` selects the API: `D3D12` (default) or `VULKAN`
  on Windows. Later: forced to `VULKAN` on Linux/Android and `METAL` on Apple.
- One backend source file serves every API. API-specific code is limited to
  `#if defined(WASP_THEFORGE_API_*)` blocks (backend name, Vulkan layer path);
  everything else goes through TheForge's API-neutral interface.
- Presets: `windows-msvc` (D3D12) and `windows-msvc-vulkan` (Vulkan). Both are
  built and tested on Windows, so the Vulkan path is exercised before Linux and
  Android builds exist.
- FSL shaders are compiled for the selected API only.

## Consequences
- A Windows game ships one API; picking Vulkan vs. D3D12 at runtime would mean
  two Wasp3D builds or a TheForge upgrade.
- Vulkan regressions show up on Windows CI, which lowers the risk of the Linux and
  Android ports.
- Each new API adds a source list and runtime files in `WaspTheForge.cmake`, not a
  new backend.
