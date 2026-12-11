# Architecture overview

## Layers

```
┌───────────────────────────────────────────────────────────────────┐
│ Editor (Win/Linux/macOS/Android) · Games (+ iOS) · Tools          │
├──────────────────────────────┬────────────────────────────────────┤
│ Scripting plugins            │ Foreign hosts (C#, Python, Rust…)  │
│ WaspScript<Lang>.dll         │                                    │
├──────────────────────────────┴────────────────────────────────────┤
│ Stable C ABI   Engine/Include/wasp/   (wasp.h, wasp_script.h)     │
├───────────────────────────────────────────────────────────────────┤
│ C++ API        Engine/Include/Wasp3D/ (same-toolchain consumers)  │
├───────────────────────────────────────────────────────────────────┤
│ Wasp3D runtime (shared library)                                   │
│  Runtime   Engine: owns everything, drives the frame              │
│  Scene     objects, hierarchy, typed pools, behavior slots        │
│  TBA       capabilities, behaviors, compatibility rules           │
│  Reflection TypeInfo / FieldInfo / MethodInfo / Value             │
│  Objects   built-in types: data structs + typed wrappers          │
│  Scripting ScriptHost: loads language plugins                     │
│  Render    RenderBackend interface: Null today, TheForge next     │
│  Core      types, Result, log, assert, math, handles              │
│  Platform  dynamic libraries (later: files, threads, windows)     │
├───────────────────────────────────────────────────────────────────┤
│ TheForge (ThirdParty/, render backend only)                       │
└───────────────────────────────────────────────────────────────────┘
```

Dependencies point **down** only. `Core` depends on nothing. Nothing in the core
includes TheForge or a scripting VM.

Platforms: game runtime on Windows, Linux, macOS, Android and iOS; editor on all
of those except iOS. See [Platforms](Platforms.md).

## Two public APIs, on purpose

| | C ABI (`<wasp/wasp.h>`) | C++ API (`<Wasp3D/Wasp3D.h>`) |
|---|---|---|
| Consumers | script plugins, editor process, any language with FFI | editor (same toolchain), native game modules, tests |
| Stability | versioned (`WASP_API_VERSION`), additive only | may change freely between versions |
| Style | opaque handles + reflection | typed wrappers (`Camera::Native().fovDegrees`) |

## Frame flow (`Engine::Tick`)

1. For each scene, `Scene::Update(dt)`:
   1. behaviors that have not started get `onStart`, then every live behavior on an
      active object gets `onUpdate` (in slot order);
   2. destroys and behavior removals requested during the loop are applied;
   3. `UpdateTransforms()` resolves world matrices down the hierarchy.
2. `ScriptHost::Update(dt)`: per-language housekeeping (GC, hot reload).
3. `RenderBackend::RenderFrame(scenes)`: the backend walks the typed pools.

## Start-up / shutdown order

Start-up: types registered → `TypeRegistry::Finalize()` (locked) → behavior registry →
render backend → script plugins (which register behaviors).

Shutdown runs in reverse: scenes first (behavior instances may live in plugin
memory), then languages, then the libraries that hold them, then the renderer.
