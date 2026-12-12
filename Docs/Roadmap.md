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

## M1: TheForge rendering (current)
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
- [ ] Run Android on an arm64 device or emulator image; Android host sample (NativeActivity + Gradle)
- [ ] Build and run on a Mac (macOS and iOS); Cocoa / UIKit host samples
- [ ] Linux (Vulkan): OS source list, Xlib / Wayland surfaces

## M2: Assets and serialization
- [ ] Reflection-driven scene serialization (text format for diffs + binary for runtime)
- [ ] Resource system: meshes, materials, textures, audio clips, fonts (handles, async loading)
- [ ] Native game modules (register types/behaviors from a game DLL before `Finalize`)

## M3: First real scripting language
- [ ] Choose (Lua / C# / other: ADR; must run without JIT on iOS), implement the generic binder per `AddingAScriptingLanguage.md`
- [ ] Hot reload of scripts; editor-visible script properties

## M4: Editor
- [ ] Editor shell (Windows, Linux, macOS, Android; never iOS): viewport, hierarchy, inspector from reflection
- [ ] "Add Behavior" filtered by `CompatibleWith`, undo/redo via reflected field sets
- [ ] Play-in-editor

## Ongoing
- [ ] CI (Windows MSVC + MinGW, Linux GCC/Clang, macOS, Android NDK, iOS static), sanitizers
- [ ] Job system (TheForge threading), multithreaded scene update
- [ ] Physics, audio and GUI systems backing the existing capabilities
