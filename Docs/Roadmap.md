# Roadmap

## M0: Core runtime foundation ✅
- [x] Build system (CMake presets, warnings as errors, MinGW runtime handling)
- [x] `Wasp3D` shared library, stable C ABI v1, C++ API
- [x] TBA object model: types, capabilities, behaviors, compatibility rules
- [x] Reflection (fields, methods, ranges, flags), `Value` ≡ `WaspValue`
- [x] Scene: generational handles, typed pools, unrestricted hierarchy, transforms, deferred destroy
- [x] Built-in types: EmptyObject, Camera, MeshObject, AudioEmitter, GuiElement, GuiText, Button
- [x] Scripting plugin system + reference `Example` language (C)
- [x] Null render backend, unit tests, C sample host
- [x] TheForge submodule (v1.63)
- [x] Platform layer: detection macros, static linking model for iOS (runtime-only target)

## M1: TheForge rendering (remaining steps need hardware with a real GPU: arm64 Android device, iOS device, Linux GPU)
- [x] MSVC build; TheForge built as a CMake static library (D3D12), no TheForge edits (ADR 0008)
- [x] FSL shader compilation in the build (`wasp_add_fsl_shaders`)
- [x] TheForge backend: device, swapchain, reverse-Z depth, instanced forward pass drawing `MeshObject`s per `Camera` (priority, clear color), built-in cube/plane/sphere
- [x] Host-provided render surface: `wasp_engine_set_render_surface` / `resize` / `render_stats` (ADR 0007)
- [x] `HelloWaspWindow` C host + GPU smoke test (`ctest -L gpu`)
- [x] Proprietary vendor libraries (NVAPI, PIX) replaced by stubs; license check documented
- [x] Vulkan backend on Windows (`WASP_THEFORGE_API=VULKAN`, ADR 0009), validated with the Khronos layer
- [x] Device-lost recovery (renderer recreated in place; debug simulation hook + GPU test)
- [x] Android arm64 (Vulkan) backend: OS layer, APK asset staging, `wasp_android_set_activity` (ADR 0010); cross-built, 0 warnings
- [x] macOS / iOS (Metal) backend: source lists, Objective-C++ build, Cocoa/UIKit surfaces, presets; FSL to Metal translation checked
- [x] Shared demo scene (`Samples/Common`) and one host per platform: Win32, X11, Cocoa, UIKit, Android NativeActivity (ADR 0027)
- [x] Android host sample (NativeActivity + Gradle, `Samples/HelloWaspAndroid`); in CI the runtime tests run on the x86_64 emulator and the arm64 APK installs and starts
- [x] macOS: Metal backend built and `HelloWaspCocoa` renders in CI (macos-15 runner)
- [x] iOS: Metal device and Simulator builds of `HelloWaspUIKit` in CI
- [x] Linux (Vulkan): OS source list, Xlib / Wayland surfaces, `HelloWaspX11`; built with GCC and Clang in CI
- [x] No supported GPU (software Vulkan, which TheForge ignores) is a clean engine-creation error, not a crash
- [ ] Render on an arm64 Android device (hosted emulators only have SwiftShader)
- [ ] Run on an iOS device (the Simulator rejects TheForge v1.63's 2x MSAA default textures)
- [ ] Render on a Linux GPU (CI has only Mesa's lavapipe)

## M2: Assets and serialization ✅
- [x] Reflection-driven scene text format (`.wscene`, ADR 0011): hierarchy, behaviors, object references, C ABI, atomic files
- [x] Binary scene format (`.wsceneb`, ADR 0012), read by the same `LoadSceneFile`
- [x] Native game modules (ADR 0013): C++ types and behaviors from a game library (or linked, static builds), ABI-tag checked
- [x] Resource system, first slice (ADR 0014): `ResourceManager`, portable asset paths, OBJ meshes, built-ins as resources, hot reload, renderer uploads
- [x] Async loading, textures (TGA, mips), materials (`.wmat`), textured rendering (ADR 0015)
- [x] PNG/JPEG textures via TheForge's bundled stb_image (ADR 0016)
- [x] Audio clips (WAV, own decoder) and fonts (TTF/OTF via TheForge's stb_truetype, glyph atlas, text measuring) (ADR 0017)
- [x] glTF 2.0 meshes (`.gltf`/`.glb`), own JSON parser and importer (ADR 0018)
- [x] Prefabs (ADR 0019): `.wprefab` and glTF sources, linked instances, diff-based overrides, nesting, variants, apply/revert/unpack, live propagation on reload, C ABI
- [x] glTF materials and textures (base color factor and texture; embedded and external images), one object per primitive (ADR 0020)
- [x] PBR materials (ADR 0022): metallic-roughness, normal/occlusion/emissive maps, alpha modes, samplers, tangents; full glTF material import
- [x] KTX2 textures with zstd (ADR 0021)
- [x] Asset pipeline (ADR 0023): `WaspCook` / `CookContent`, cooked blobs for every resource kind, text to binary scenes, cooked content loaded transparently; `wasp_resources_cook`
- [x] GPU block-compressed textures and Basis Universal transcoding (ADR 0024)
- [x] Order-independent transparency, texture transforms, second UV set (ADR 0025)

## M3: First real scripting language (done)
- [x] Choose (Lua / C# / other: ADR; must run without JIT on iOS), implement the generic binder per `AddingAScriptingLanguage.md`: Lua 5.4 (ADR 0026, `Scripting/Lua`)
- [x] Hot reload of scripts; editor-visible script properties (declared properties are `WaspPropertyDesc`s)

## M4: Editor
- [ ] Editor shell (Windows, Linux, macOS, Android; never iOS): viewport, hierarchy, inspector from reflection
- [ ] "Add Behavior" filtered by `CompatibleWith`, undo/redo via reflected field sets
- [ ] Play-in-editor

## Ongoing
- [x] CI (Windows MSVC + MinGW, Linux GCC/Clang, macOS, Android NDK + emulator, iOS), sanitizers (`.github/workflows/ci.yml`, ADR 0027)
- [ ] Job system (TheForge threading), multithreaded scene update
- [ ] Physics, audio and GUI systems backing the existing capabilities
