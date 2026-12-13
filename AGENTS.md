# AGENTS.md — instructions for AI coding agents

Read this file before you change anything. It is the standing briefing for every
session, so the user does not have to re-explain the project. `CLAUDE.md` imports it.

## What Wasp is

Wasp is an **editor-first 3D game engine** built on the **Typed-Behavior
Architecture (TBA)** instead of ECS. Concept: [`ConceptTBA.txt`](ConceptTBA.txt).
Engineering view of it: [`Docs/Architecture/ObjectModel.md`](Docs/Architecture/ObjectModel.md).

- Objects are **strongly typed** (`Camera`, `MeshObject`, `GuiText`, `Button`,
  `AudioEmitter`, `EmptyObject`). Their native fields are their identity: no
  component lists.
- **Behaviors** (logic blocks, native or scripted) attach only to types that have
  the **capabilities** they require. Incompatible attachments are refused at
  design time and at runtime.
- `EmptyObject` is the wild card: the only built-in type with `Capability::Logic`.
- **Any object may parent any other.** Only cycles are rejected.

Runtime = `Wasp3D` shared library (`Wasp3D.dll` / `.so` / `.dylib`). Rendering
uses **TheForge** (`ThirdParty/TheForge`, git submodule pinned to v1.63), one
graphics API per build (`WASP_THEFORGE_API`): Direct3D 12 or Vulkan on
Windows/MSVC, Vulkan on Linux and Android arm64, Metal on macOS/iOS. CI builds all
of them; rendering is verified on Windows (locally) and macOS (CI); Linux, Android
and iOS still need a real GPU/device (status: `Docs/Architecture/Platforms.md`).
TheForge has no OpenGL or D3D11 renderer.
The host owns windows and passes a surface to the engine (ADR 0007).
**Platforms** ([details](Docs/Architecture/Platforms.md)):

| | Windows | Linux | macOS | Android | iOS |
|---|---|---|---|---|---|
| Game runtime | ✅ | ✅ | ✅ | ✅ | ✅ |
| Editor (future) | ✅ | ✅ | ✅ | ✅ | ❌ never |

On iOS, Wasp3D and script plugins are **static** (no runtime code loading): build
with `WASP_BUILD_SHARED=OFF`, and the host registers languages itself.

## Repository map

| Path | What lives there |
|---|---|
| `Engine/Include/wasp/` | **Stable C ABI** (`wasp.h`, `wasp_script.h`) + `wasp_platform.h`. Plugins, editor, foreign languages bind here. |
| `Engine/Include/Wasp3D/` | C++ API (same-toolchain consumers only). Layout mirrors `Engine/Source/`. |
| `Engine/Source/` | Engine implementation. `Internal/` and `Platform/` are private. |
| `Scripting/<Lang>/` | One scripting-language plugin per folder (`WaspScript<Lang>`). `Example/` is the minimal reference; `Lua/` is the real one (Lua 5.4, script API in its `README.md`). |
| `Samples/` | Hosts on the C ABI only. `HelloWasp` (console, Null renderer); `Common/` (the demo scene and its content, shared by every window host); window hosts `HelloWaspWindow` (Win32), `HelloWaspX11` (Linux), `HelloWaspCocoa` (macOS), `HelloWaspUIKit` (iOS app), `HelloWaspAndroid` (NativeActivity + Gradle). Each takes `--frames N`. |
| `.github/` | CI workflow (`workflows/ci.yml`) and its scripts (`scripts/`: step logging, failure annotations, emulator run). |
| `Engine/Shaders/FSL/` | Engine shaders in TheForge's FSL, compiled at build time (`shaders.list`). |
| `Tools/` | Desktop command line tools (`WaspCook`: cooks a content folder for shipping), C++ API. Not built for Android/iOS (`WASP_BUILD_TOOLS`). |
| `Tests/` | Unit tests (`WaspTests`, self-contained framework in `WaspTest.h`); `Tests/GameModule/` is the reference native game module. |
| `Docs/` | Architecture, guides, decision records (ADRs), roadmap. Index: `Docs/README.md`. |
| `cmake/` | Build modules (`WaspOptions`, `WaspCompiler`, `WaspModule`, `WaspTheForge`). |
| `ThirdParty/TheForge/` | Submodule. **Never edit**; adapt in `cmake/WaspTheForge.cmake` or the backend. |
| `ThirdParty/basis_universal/` | Submodule (Basis Universal transcoder, v2.50). **Never edit**; built in `Engine/CMakeLists.txt`, used only by `TextureTranscode.cpp`. |
| `ThirdParty/lua/` | Submodule (Lua 5.4.9). **Never edit**; compiled into `WaspScriptLua` by `Scripting/Lua/CMakeLists.txt`. |

## Build and test (do this before you say "done")

```sh
cmake --preset ninja-debug
cmake --build --preset ninja-debug
ctest --preset ninja-debug
Build/ninja-debug/bin/HelloWasp        # smoke test through the C ABI
```

Run `WaspTests` from `Build/<preset>/bin` (it loads plugins from the working
directory). Cook content for shipping with
`Build/ninja-debug/bin/WaspCook <content dir> <output dir>`.

Rendering changes also need the MSVC build (TheForge does not build with MinGW):

```sh
cmake --preset windows-msvc                  # WASP_WITH_THEFORGE=ON
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug            # includes the `gpu`-labelled HelloWaspWindow tests
cmake --preset windows-msvc-vulkan           # same three steps for Vulkan
```

Android (needs `ANDROID_NDK_HOME`; cross-build only, nothing runs on Windows):
`cmake --preset android-arm64-theforge` + `cmake --build --preset android-arm64-theforge`.
Linux (`linux-vulkan`) and Apple presets (`macos-metal`, `ios-xcode-metal`,
`ios-simulator-metal`) need those hosts.

**CI** (GitHub Actions, `.github/workflows/ci.yml`) covers everything this machine
cannot: Linux (GCC, Clang, static, sanitizers, Vulkan), macOS, iOS and the Android
emulator. Read results at the repository's Actions page; a failed step's errors
appear as annotations on the run page (no sign-in needed). Keep every job green.

Warnings are errors (`WASP_WARNINGS_AS_ERRORS=ON`). Fix them, do not silence them
(TheForge's own sources are exempt). On this Windows machine both MinGW g++ 15
(default Ninja presets, Null renderer) and MSVC 14.50 Build Tools (`windows-msvc`)
are installed. Static check: configure with `-DWASP_BUILD_SHARED=OFF`.

## Architectural rules (non-negotiable)

1. **Reflection is the single source of truth.** A field or method is declared
   once, in its type's registration (`Engine/Source/Objects/BuiltinTypes.cpp`). The
   editor inspector, serialization, the C ABI and **every scripting language**
   discover it from there. Never hand-write a per-type binding for one language.
   That rule is what makes one change apply to all languages.
2. **Script plugins and foreign hosts use only the C ABI** (`<wasp/...>`). They must
   not include `<Wasp3D/...>`.
3. **C ABI stability.** Additive changes only: append functions, append enum
   values, never reorder or change existing signatures or struct layouts. A breaking
   change requires bumping `WASP_API_VERSION` plus an ADR. Keep `wasp::Value` ≡
   `WaspValue`, `ErrorCode` ≡ `WaspResult`, `Capability::*` ≡ `WASP_CAP_*`.
4. **TBA invariants**: native data structs are plain data (no virtuals); a derived
   type's data struct inherits its parent's (single inheritance, base at offset 0).
   Capabilities only accumulate down the hierarchy. Compatibility checks go through
   `wasp::CanAttach`, never ad-hoc `if (type == ...)`.
5. **No graphics API types outside `Engine/Source/Render/<Backend>/`.** The core
   never includes TheForge headers.
6. **Engine code does not throw.** Fallible functions return `wasp::Result`; the C
   ABI converts it to `WaspResult` + `wasp_last_error()`. `WASP_ASSERT` is for
   internal invariants only, never for validating C-ABI input.
7. **Handles, not pointers**, across frames: `ObjectId` is generational; re-resolve
   records after any callback, because behaviors can create objects and reallocate
   storage.
8. **Platform code** lives in `Engine/Source/Platform/` behind a small interface,
   selected with the `WASP_PLATFORM_*` macros (`<wasp/wasp_platform.h>`). Runtime
   features must keep all five targets buildable. Editor code must never compile
   into iOS builds. Both linking models (shared, and static as used on iOS) must
   work: check with `-DWASP_BUILD_SHARED=OFF`.

## Common tasks (follow the guide, then update the docs it lists)

- New object type → [`Docs/Guides/AddingAnObjectType.md`](Docs/Guides/AddingAnObjectType.md)
- New behavior (C++) → [`Docs/Guides/AddingABehavior.md`](Docs/Guides/AddingABehavior.md)
- New scripting language → [`Docs/Guides/AddingAScriptingLanguage.md`](Docs/Guides/AddingAScriptingLanguage.md)
- Game's own C++ types/behaviors → [`Docs/Guides/AddingAGameModule.md`](Docs/Guides/AddingAGameModule.md)
- Assets / resource paths / materials / cooking → [`Docs/Architecture/Resources.md`](Docs/Architecture/Resources.md)
- New C ABI function → [`Docs/Architecture/CApi.md`](Docs/Architecture/CApi.md) checklist
- Rendering / TheForge work → [`Docs/Architecture/Rendering.md`](Docs/Architecture/Rendering.md)
- Scene files / serialization → [`Docs/Architecture/Serialization.md`](Docs/Architecture/Serialization.md)
  (never write per-type save code: it all goes through reflection)
- Prefabs (instances, overrides, nesting) → [`Docs/Architecture/Prefabs.md`](Docs/Architecture/Prefabs.md)
- Style → [`Docs/Guides/CodingStandards.md`](Docs/Guides/CodingStandards.md)

## Licensing

Wasp is **GPL-3.0-or-later** ([`LICENSE`](LICENSE), [ADR 0006](Docs/Decisions/0006-license-gplv3.md)).

- Every new source, header and CMake file starts with the SPDX header used in
  existing files (`SPDX-License-Identifier: GPL-3.0-or-later` +
  `SPDX-FileCopyrightText: 2026 The Wasp Authors`). C files and `Engine/Include/wasp/`
  use `/* */` comments.
- Third-party dependencies must be **GPLv3-compatible** (MIT, BSD, zlib, Apache-2.0,
  LGPL, GPLv3). Never add GPLv2-only or proprietary code. Record each dependency
  and its license in `Docs/ThirdParty.md`.
- This includes code that TheForge bundles: NVAPI and WinPixEventRuntime are
  proprietary and replaced by stubs (`TheForgeVendorStubs.c`, ADR 0008). Check
  every vendor library TheForge pulls in for a new platform the same way.
- Never copy code from sources with unknown or incompatible licenses.

## Maintenance duties for every change

- Add or adjust tests in `Tests/` for any behavior change.
- New source files must be added **explicitly** to the target's `CMakeLists.txt` (no globbing of sources).
- Update the matching doc in `Docs/`. Record significant design decisions as an ADR
  in `Docs/Decisions/` (copy `0000-template.md`).
- Add a line under `## [Unreleased]` in `CHANGELOG.md`.
- Keep this file current when the layout, commands or rules change: it is how the
  next session learns the project.

## Working agreements

- Plan → small, verifiable steps → build + test → report honestly (what ran, what
  did not).
- Do not edit `ThirdParty/`. Do not commit `Build/`.
- Prefer extending existing systems over adding parallel ones. Ask before adding a
  new third-party dependency.
- Current status and next milestones: [`Docs/Roadmap.md`](Docs/Roadmap.md).
