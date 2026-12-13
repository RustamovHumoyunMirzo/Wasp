# Third-party components

Wasp is GPL-3.0-or-later, so every dependency must be GPLv3-compatible.
Add a row whenever a dependency is added, updated or removed.

| Component | Version | Location | License | Used for |
|---|---|---|---|---|
| [TheForge](https://github.com/ConfettiFX/The-Forge) | v1.63 | `ThirdParty/TheForge` (submodule) | Apache-2.0 | rendering backend, compiled into `Wasp3D` |

TheForge bundles its own third-party code under `ThirdParty/TheForge/Common_3/*/ThirdParty`.
Before linking any of it into Wasp, check its license here. Not everything there is
usable: TheForge's cgltf is modified to depend on TheForge's file system, so Wasp
has its own glTF importer instead (ADR 0018).

## TheForge's bundled components, as Wasp uses them (Windows: D3D12 and Vulkan; Android: Vulkan; Apple: Metal)

| Component | License | How Wasp uses it |
|---|---|---|
| TheForge utilities bundled in the compiled sources (bstrlib, lz4, zstd, stb_ds, cpu_features, D3D12 Memory Allocator, tinyimageformat) | BSD / MIT / Apache-2.0 family | compiled into `Wasp3D` |
| Basis Universal transcoder v2.50 (`ThirdParty/basis_universal`, git submodule, shallow) | Apache-2.0 | transcodes Basis Universal KTX2 textures to GPU block formats and decodes BC/ASTC blocks on the CPU ([ADR 0024](Decisions/0024-basis-universal-and-block-formats.md)); only `transcoder/basisu_transcoder.cpp` is compiled (PVRTC/ATC/FXT1 left out); its bundled zstd and encoder are not used |
| Lua 5.4.9 (`ThirdParty/lua`, git submodule, shallow) | MIT | interpreter compiled into the `WaspScriptLua` plugin ([ADR 0026](Decisions/0026-lua-first-scripting-language.md)); the standalone `lua`/`luac` programs and the test library are not built |
| zstd (bundled with TheForge, `Common_3/Utilities/ThirdParty/OpenSource/zstd`) | BSD-3-Clause | decompresses KTX2 textures ([ADR 0021](Decisions/0021-ktx2-with-zstd.md)); in builds without TheForge, its decompressor sources are copied at configure time (one include replaced) and compiled into `Wasp3D` |
| DirectX Shader Compiler (`dxcompiler.dll`) | University of Illinois/NCSA | linked (import library), shipped next to the binaries |
| AMD GPU Services (`amd_ags_x64.dll`) | MIT | linked (import library), shipped next to the binaries |
| D3D12 Agility SDK headers | MIT (`LICENSE-CODE.txt`) | compile time |
| D3D12 Agility SDK runtime (`D3D12/D3D12Core.dll`, `d3d12SDKLayers.dll`) | Microsoft Software License Terms | **not linked**. Copied to `bin/D3D12/` and loaded only by hosts that opt in with `WASP_D3D12_AGILITY_SDK_EXPORTS()`; without it the OS D3D12 runtime is used. Whoever distributes a game decides whether to bundle it |
| NVIDIA NVAPI (`nvapi64.lib`) | NVIDIA proprietary | **not linked**: replaced by `Engine/Source/Render/TheForge/TheForgeVendorStubs.c` |
| Microsoft WinPixEventRuntime | Microsoft proprietary | **not linked**: replaced by the same stubs (no PIX markers) |
| `dxil.dll` (DXC signing) | Microsoft proprietary | not shipped; only TheForge's build-time shader compiler uses it, from the submodule |
| stb_image v2.16 (`Common_3/Utilities/ThirdParty/OpenSource/Nothings/stb_image.h`) | Public domain / MIT (dual) | PNG/JPEG texture decoding; compiled into `Wasp3D` in **every** configuration, also without the TheForge renderer (`Engine/Source/Resources/StbImage.c`, ADR 0016) |
| stb_truetype v1.26, Dear ImGui's modified copy (same folder) | MIT / Public domain (dual) | font loading and glyph rasterization; compiled into `Wasp3D` in every configuration (`Engine/Source/Resources/StbTrueType.c`, ADR 0017) |
| volk (Vulkan loader shim) | MIT | compiled into `Wasp3D` (Vulkan builds) |
| Vulkan Memory Allocator | MIT | compiled into `Wasp3D` (Vulkan builds) |
| Vulkan headers | Apache-2.0 (or MIT) | compile time |
| Khronos validation layer (`VkLayer_khronos_validation.dll/.json`) | Apache-2.0 | copied next to the binaries in Windows Vulkan builds; loaded in debug builds (Linux uses the system's layer, nothing is bundled) |
| glslangValidator | BSD-3-Clause / Apache-2.0 family | build time only (Vulkan shaders; Windows and Linux hosts) |
| Android Frame Pacing (Swappy, `agdk/libs/.../libswappy_static.a`, Google AGDK) | Apache-2.0 (`agdk/LICENSE`) | linked statically into `Wasp3D.so` (Android); TheForge's Vulkan renderer requires it |
| Khronos validation layer for Android (`libVkLayer_khronos_validation.so`) | Apache-2.0 | copied next to `libWasp3D.so` (Android builds); loaded in debug builds |
| NDK `android_native_app_glue.h` | Apache-2.0 | compile time only (TheForge's OS header includes it) |
| Apple frameworks (Metal, MetalKit, QuartzCore, …) | system libraries | linked on macOS / iOS (system-library exception) |
| Python 3.6 embeddable (`Tools/python-3.6.0-embed-amd64`), FSL compiler | PSF / Apache-2.0 | build time only |

Build-time only (not distributed): CMake, Ninja, the C/C++ toolchain. MinGW
runtime DLLs copied next to binaries (`libstdc++`, `libgcc_s`, `libwinpthread`)
are covered by the GCC Runtime Library Exception and the MinGW-w64 licenses.
