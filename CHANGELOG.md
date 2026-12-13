# Changelog

All notable changes. Format: [Keep a Changelog](https://keepachangelog.com/), versioning: SemVer.
C ABI changes are always listed with the `WASP_API_VERSION` they belong to.

## [Unreleased]
### Added
- CI on GitHub Actions (`.github/workflows/ci.yml`, ADR 0027): Windows MSVC
  (D3D12, Vulkan) and MinGW, Linux GCC/Clang/static/ASan+UBSan and Vulkan, macOS
  (core, Metal), iOS (static, Metal device and Simulator builds), Android NDK and
  an emulator job. Failed steps publish their errors as run-page annotations.
- `WASP_SANITIZERS` CMake option (GCC/Clang).
- Platform hosts sharing one demo scene (`Samples/Common`): `HelloWaspX11`
  (Linux), `HelloWaspCocoa` (macOS), `HelloWaspUIKit` (iOS app), `HelloWaspAndroid`
  (NativeActivity + Gradle). The GPU smoke tests use the platform's host.
- Linux TheForge backend (Vulkan; Xlib and Wayland surfaces) and presets
  `linux-vulkan`, `macos-metal`, `ios-simulator-metal`.
### Changed
- Android libraries carry the `lib` prefix (`libWasp3D.so`,
  `libWaspScript<Lang>.so`) so APKs install them; plugin discovery follows.
- A bare file name passed to the dynamic library loader means the current
  directory on every platform.
- Engine creation with the TheForge backend fails with `WASP_ERROR_NOT_SUPPORTED`
  ("no supported GPU") instead of crashing when only software Vulkan exists.
- The root build no longer overrides output directories a parent build (Gradle)
  already set.
- Lua 5.4 scripting, the first real language (M3, ADR 0026):
  - New plugin `WaspScriptLua` (`Scripting/Lua`, plain C on the C ABI); new
    submodule `ThirdParty/lua` (v5.4.9, MIT).
  - One generic reflection binding: every engine object's fields and methods,
    plus helpers (`children`, `destroy`, `addBehavior`, ...); scenes create and
    find objects.
  - `wasp.behavior(name, {requires, types, properties})` declares behaviors;
    properties are typed `WaspPropertyDesc`s, so the editor and scene files see them.
  - Vector, quaternion and color types with arithmetic.
  - Errors are logged with file, line and traceback; a failing instance stops
    until its script is reloaded.
  - Hot reload: changed script files re-run, live instances keep their state.
  - HelloWaspWindow turns and bobs its pyramid with `Content/Scripts/Bobber.lua`.
- GPU block-compressed textures and Basis Universal (ADR 0024):
  - `TextureFormat` (BC1/3/4/5/7, ETC2/EAC, ASTC 4x4) on `TextureAsset`.
  - KTX2 block formats are kept as blocks.
  - Basis Universal KTX2 (ETC1S, UASTC) is transcoded to the best format the
    GPU samples (`SetGpuTextureFormats`), else to RGBA8.
  - CPU decoding of BC/ASTC blocks the GPU cannot read.
  - Cooking keeps Basis sources encoded.
  - New submodule `ThirdParty/basis_universal` (v2.50, Apache-2.0). The
    sample's pyramid uses a UASTC texture.
- Order-independent transparency (ADR 0025): blended objects use weighted
  blended OIT with a composite pass instead of back-to-front sorting.
- Texture transforms and a second UV set (ADR 0025):
  - `TextureTransform` per material map.
  - Import of `KHR_texture_transform` and glTF `TEXCOORD_1`.
  - `.wmat` keys `<map>TextureTransform` and `<map>TextureUvSet`.
  - `MeshVertex::uv1`.
  - Material constants move to per-material constant buffers.
- C ABI (API v1, additive): `wasp_resources_cook`.
- Asset cooking (ADR 0023): `CookContent` (`<Wasp3D/Resources/Cook.h>`) and
  the `WaspCook` tool (`Tools/`, `WASP_BUILD_TOOLS`) write a shipping content
  folder: a decoded blob per resource (every kind, every glTF part), a
  `cooked.manifest`, text scenes as binary scenes, other files copied.
  `ResourceManager` loads listed resources from their blobs
  (`HasCookedContent`, `CookResource`); `ScriptHost::HandlesFile`.
- PBR materials (ADR 0022): `MaterialAsset` follows glTF's metallic-roughness
  model (metallic, roughness, normal, occlusion and emissive maps, alpha
  modes, double-sided, sampler settings); new `.wmat` keys; full glTF
  material import (with `KHR_materials_emissive_strength`, samplers, and the
  plain source of `KHR_texture_basisu` textures, now the Basis source). `MeshVertex` gains tangents
  (glTF TANGENT, or computed). `builtin:normal`.
- TheForge renderer: per-pixel GGX lighting, normal mapping, alpha mask and
  blend (now order-independent), double-sided materials, per-material samplers,
  sRGB/linear texture views. `HelloWaspWindow` shows a KTX2 normal-mapped
  floor, a metal cube and a glass ball.
- KTX2 textures (ADR 0021): own reader, 8-bit formats, zstd supercompression
  via TheForge's bundled zstd (compiled into non-TheForge builds too). Basis
  Universal and block-compressed formats are now supported (see above).
- glTF materials and textures (ADR 0020): `#material=K` and `#image=I`
  resources (base color factor and texture; images embedded in the file or
  external), `#mesh=M&primitive=P` meshes; glTF prefabs give every primitive
  its own `MeshObject` with its material. `HelloWaspWindow` places the gem as a
  glTF prefab with a textured material.
- Prefabs (ADR 0019, `Docs/Architecture/Prefabs.md`): `.wprefab` files and glTF
  node hierarchies as prefabs; instances linked to their prefab with overrides
  computed by diff (fields, behaviors, removed and added objects); nested
  prefabs and variants; in-place propagation when a prefab changes (kept
  overrides and object ids); `InstantiatePrefab`, `CreatePrefab`,
  `ApplyPrefabInstance`, `RevertPrefabOverride`, `UnpackPrefabInstance`,
  override queries. Scene text format version 2 (`instance` blocks); version 1
  files still load and are still written when a scene has no instances.
- Resources: `ResourceKind::Prefab`, dependency tracking with cascading
  `Reload`, `#mesh=N` fragments for single glTF meshes, `GetShared`.
- C ABI (API v1, additive): `wasp_prefab_instantiate`, `wasp_prefab_create`,
  `wasp_prefab_apply`, `wasp_prefab_revert`, `wasp_prefab_unpack`,
  `wasp_prefab_instance_root`, `wasp_prefab_is_override`.
- glTF 2.0 meshes (`.gltf` with data URIs or external buffers, `.glb`): our
  own strict JSON parser and importer, bounds-checked, with node transforms,
  strips/fans and flat normals (ADR 0018). `HelloWaspWindow` shows a glTF gem.
- Audio clip resources: WAV (PCM 8/16/24/32-bit, float, extensible) decoded to
  float samples by our own decoder; `builtin:silence` (ADR 0017).
- Font resources: TTF/OTF/TTC through the `stb_truetype` bundled with TheForge,
  with the table directory validated first; `BakeFontAtlas` (ASCII + Latin-1
  alpha atlas) and `MeasureText` (ADR 0017).
- C ABI: `wasp_resources_audio_clip_info`, `wasp_resources_measure_text`.
- PNG and JPEG textures through the `stb_image` bundled with TheForge (ADR 0016;
  static, wrapped, PNG/JPEG only, size checked before decoding). Listed in
  `Docs/ThirdParty.md`.
- Asynchronous resource loading, textures and materials (ADR 0015): generic
  `ResourceManager` (`Request`/`Load`/`Reload`/`Unload` for meshes, textures,
  materials; background loader thread, `Update` in `Engine::Tick`,
  `WaitForAll`, `PendingCount`, `EngineConfig::asyncResourceLoading`); TGA
  decoder with mip generation; built-in textures; `.wmat` material files.
  Textured, material-colored rendering in the TheForge backend. C ABI
  `wasp_resources_set_async_loading`/`pending_count`/`wait_all`.
- Scene text format `.wscene` (ADR 0011, `Docs/Architecture/Serialization.md`):
  reflection-driven save/load of objects, hierarchy, behaviors and object
  references; all-or-nothing loading with line-numbered errors; loading under a
  parent object. C++ `SaveSceneText`/`LoadSceneText`/`...File`, C ABI
  `wasp_scene_save_text`/`load_text`/`save_file`/`load_file`. `HelloWasp` saves
  and reloads its scene.
- `Platform/FileSystem`: UTF-8 paths on all platforms, atomic file replace.
- Binary scene format `.wsceneb` (ADR 0012): same reflection walk as text,
  bounds-checked all-or-nothing loader (truncation/bit-flip tested);
  `LoadSceneFile` reads both. C ABI `wasp_scene_save_binary`/`load_binary`/
  `save_binary_file`.
- Native game modules (ADR 0013, `Docs/Guides/AddingAGameModule.md`): C++ types
  and behaviors registered before the type registry locks, from shared libraries
  (`EngineConfig::gameModules`) or linked ones (`staticGameModules`, iOS);
  toolchain/ABI tag check; `WASP_GAME_MODULE`, `wasp_add_game_module` (CMake),
  C ABI `wasp_engine_create_with_modules`.
- Resource system (ADR 0014, `Docs/Architecture/Resources.md`): `ResourceManager`
  with generational `MeshHandle`s, portable content-relative asset paths,
  built-in primitives as resources, Wavefront OBJ meshes, hot reload with
  revisions. C ABI `wasp_resources_set_content_directory`/`mesh_info`/`reload`.
- **TheForge render backend (Direct3D 12, Windows/MSVC)**, milestone M1: TheForge
  v1.63 built as a CMake static library (`cmake/WaspTheForge.cmake`, ADR 0008),
  FSL shaders compiled at build time (`Engine/Shaders/FSL`), instanced forward pass
  per `Camera` (priority, `clearColor`, reverse-Z) over built-in primitives
  (`builtin:cube|plane|sphere`). `windows-msvc` preset enables it.
- C ABI (`WASP_API_VERSION` 1, additive, ADR 0007): `WaspSurfaceType`,
  `WaspRenderSurfaceDesc`, `wasp_engine_set_render_surface`,
  `wasp_engine_resize_render_surface`, `WaspRenderStats`,
  `wasp_engine_render_stats`, `wasp_engine_renderer_name`.
- `WASP_D3D12_AGILITY_SDK_EXPORTS()` in `wasp_platform.h` for hosts that opt into
  the D3D12 Agility SDK.
- `MeshObject.color` field (base color until materials exist).
- `Samples/HelloWaspWindow` (Win32 C host) and the `HelloWaspWindowRenders` GPU
  test (label `gpu`); `CApiRenderSurfaceAndStats` unit test.
- `DynamicLibrary::ThisModuleDirectory()` (Windows + POSIX).
- Vulkan for the TheForge backend on Windows: `WASP_THEFORGE_API` option
  (`D3D12`/`VULKAN`, ADR 0009), `windows-msvc-vulkan` presets, Khronos validation
  layer copied and found via `VK_LAYER_PATH`.
- Device-lost recovery in the TheForge backend; `WaspRenderStats.deviceResets`
  (appended before any release); debug hook `WASP_SIMULATE_DEVICE_LOST_AT_FRAME`;
  `HelloWaspWindowRecoversDevice` GPU test.
- `Engine/Config/gpu.cfg`: Wasp's GPU selection rules (prefer the higher preset GPU).
- `Platform/Environment` helpers (`SetEnvironmentIfUnset`, `GetEnvironment`).
- Android: `android-x86_64` preset (emulator) next to `android-arm64`; both now
  build the tests and samples. Cross-built with NDK r27, 0 warnings.
- TheForge backend on Android arm64 (Vulkan, preset `android-arm64-theforge`):
  Android OS layer, Swappy, APK asset staging (`<build>/assets`,
  `Engine/Config/PathStatement.Android.txt`), `WASP_SURFACE_ANDROID`. Cross-built;
  not run yet (ADR 0010).
- C ABI: `wasp_android_set_activity` (additive; `WASP_ERROR_NOT_SUPPORTED` off Android).
- TheForge backend on macOS / iOS (Metal, presets `macos-xcode-metal`,
  `ios-xcode-metal`): Objective-C++ build, `WASP_SURFACE_COCOA` / `UIKIT`. Not built
  yet (needs a Mac).
- The FSL build step uses a system Python 3 on non-Windows hosts.
- Fixed: a failed TheForge initialization left its use count raised.
- Licensed under GPL-3.0-or-later: `LICENSE`, SPDX headers on all source files,
  ADR 0006, `Docs/ThirdParty.md`, licensing rules for contributors and agents.
- iOS as a game-runtime target (no editor on iOS): `wasp_platform.h` detection macros,
  `WASP_BUILD_SHARED` (static Wasp3D + plugins), `WASP_SCRIPT_PLUGIN_ENTRY` macro,
  `ios-xcode` and `android-arm64` presets, ADR 0005, platform matrix docs.
### Changed
- Fragment paths are canonicalized (key order mesh, primitive, material,
  image, plain numbers), so cooked glTF parts are found with any spelling.
- Cooked asset format version 2 (uv1, texture transforms, texture formats).
  `MeshVertex` is 56 bytes.
- `MeshObject::material` is used: material color multiplies the object color.
  `HelloWaspWindow` shows a striped TGA pyramid and a checker ground.
- TheForge backend draws any mesh resource (uploaded on first use, re-uploaded
  on reload, deferred release), 32-bit indices, 32-byte vertices with UVs.
  `HelloWaspWindow` renders an OBJ pyramid from its `Content/` folder.
- Rewrote `ConceptTBA.txt`: identity vs. behavior, capabilities, scopes, invariants,
  comparison with inheritance/ECS, and a glossary.
- `ScriptHost::LoadPlugins` returns `NotSupported` where runtime loading is forbidden (iOS).
- Tests run from the directory of their executable (fixes multi-config MSVC builds).
- `RenderBackend` interface: `SetSurface`, `ResizeSurface`; `RenderStats` gains
  `drawCalls` and `presented`.

## [0.1.0] - 2026-12-12
### Added
- Project scaffold: CMake presets, compiler settings, module helpers, docs, agent instructions.
- `Wasp3D` runtime library with stable C ABI v1 (`wasp.h`, `wasp_script.h`) and C++ API.
- Typed-Behavior Architecture: type registry, capabilities, behavior registry with compatibility checks.
- Reflection: fields (ranges, tooltips, flags) and methods bound from member pointers.
- Scene: generational handles, per-type pools, unrestricted hierarchy, world transforms, deferred destruction.
- Built-in types: EmptyObject, Camera, MeshObject, AudioEmitter, GuiElement, GuiText, Button.
- Script plugin loading and the reference `Example` language plugin.
- Null render backend; TheForge v1.63 submodule.
- `WaspTests` (22 tests) and `HelloWasp` C sample.
