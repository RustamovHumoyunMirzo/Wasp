# 0007: Host-owned render surfaces, attached through additive C ABI functions

- Status: accepted
- Date: 2026-12-12

## Context
The TheForge backend needs a native surface to present to (HWND, X11/Wayland
window, NSView/UIView with a CAMetalLayer, ANativeWindow). On Android and iOS the
OS owns that surface and destroys and recreates it with the app lifecycle. The
editor will need several viewports. The M1 plan proposed a new `WaspEngineDesc`
field, but appending to a caller-allocated desc struct changes its size, which the
C ABI rules only allow with care, and it would fix the surface at engine creation.

## Decision
- The engine never creates windows. Hosts own them and attach a surface with
  `wasp_engine_set_render_surface(engine, const WaspRenderSurfaceDesc*)` (NULL
  detaches) and report size changes with `wasp_engine_resize_render_surface`.
- `WaspRenderSurfaceDesc` is a new struct (`type`, `window`, `display`, `width`,
  `height`, `vsync`), so `WaspEngineDesc` keeps its layout and `WASP_API_VERSION`
  stays 1. `WaspSurfaceType` lists every planned platform now (WIN32, XLIB,
  WAYLAND, COCOA, ANDROID, UIKIT); a backend returns `WASP_ERROR_NOT_SUPPORTED` for
  types it cannot use yet.
- `wasp_engine_render_stats` and `wasp_engine_renderer_name` let hosts and tests
  check what was rendered without GPU readback.
- `RenderBackend` gains `SetSurface`/`ResizeSurface`; the Null backend accepts any
  surface and never presents.

## Consequences
- Mobile surface loss/recreation maps to detach/attach calls; no engine restart.
- One surface per engine for now. Multi-viewport (editor) will add functions that
  take a viewport handle rather than change these.
- Hosts are responsible for calling resize on every size change; 0x0 pauses
  presentation (minimized windows).
