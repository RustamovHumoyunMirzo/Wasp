# Roadmap

## M0: Core runtime foundation ✅ (current)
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

## M1: TheForge rendering
- [ ] Install MSVC (Windows) and build the TheForge OS and Renderer libraries from CMake
- [ ] FSL shader compilation in the build
- [ ] TheForge backend: device, swapchain, forward pass drawing `MeshObject`s per `Camera`
- [ ] Host-provided native window handle (ABI addition + ADR)
- [ ] Linux (Vulkan), macOS (Metal), Android (Vulkan) and iOS (Metal) runtime builds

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
