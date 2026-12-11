# 0003: TheForge as the renderer, behind a RenderBackend boundary

- Status: accepted
- Date: 2026-12-12

## Context
Wasp needs D3D12, Vulkan and Metal across Windows, Linux, macOS, Android and iOS with
industry-grade performance. TheForge provides this but has no CMake build, and on
Windows it requires MSVC.

## Decision
Use TheForge (submodule, pinned tag) only inside the render backend. The core
talks to `RenderBackend`, and a `Null` backend keeps the core testable on every
toolchain.

## Consequences
- The core builds and tests anywhere, including MinGW and CI without GPUs.
- Wasp maintains the CMake adaptation of TheForge (`cmake/WaspTheForge.cmake`),
  which must be refreshed when the pinned tag changes.
