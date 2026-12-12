# 0008: Build TheForge as a CMake static library; link only GPL-compatible vendor code

- Status: accepted
- Date: 2026-12-12

## Context
TheForge v1.63 ships Visual Studio, Xcode and Gradle projects, not CMake. Its
`Application/Config.h` turns on subsystems Wasp does not use (UI, fonts, Lua,
profiler, zip file system), and its compiler whitelist accepts only VS 2019.
Its D3D12 renderer also references vendor libraries: DXC (NCSA), AMD AGS (MIT),
NVIDIA NVAPI and Microsoft WinPixEventRuntime (both proprietary), and loads the
D3D12 Agility SDK (Microsoft license) when the executable exports its version.
Wasp is GPL-3.0-or-later ([ADR 0006](0006-license-gplv3.md)) and must not
link proprietary code. The submodule must stay unmodified.

## Decision
- `cmake/WaspTheForge.cmake` compiles an explicit TheForge source list into a
  static library linked privately into Wasp3D. TheForge's app framework
  (`WindowsBase.cpp`, windows, input, UI) is excluded; `TheForgeOSShim.cpp`
  provides the hook the renderer needs (`requestReset`).
- Configuration goes through TheForge's own `EXTERNAL_CONFIG_FILEPATH` hook, using a
  copy of the pinned `Config.h` that is edited at configure time (subsystems off,
  compiler check relaxed to "VS 2019 or newer"). No TheForge file is edited.
- Shaders are FSL, compiled at build time with TheForge's compiler and embedded
  Python; binaries are copied next to the runtime.
- Vendor code: DXC and AMD AGS are linked. NVAPI and WinPixEventRuntime are
  **not linked**; `TheForgeVendorStubs.c` (Wasp's own code, written from the
  public signatures) returns "not available", the path TheForge already takes on
  machines without them. `dxil.dll` is not shipped (shaders are precompiled). The
  Agility SDK is not linked; it loads only in hosts that opt in with
  `WASP_D3D12_AGILITY_SDK_EXPORTS()`.

## Consequences
- Updating the TheForge tag means re-checking the source list, the config
  edits (string replacements fail silently if TheForge renames a flag), and the
  three IIDs renamed for Windows SDK 10.0.26100.
- No NVIDIA driver info in logs and no PIX markers in captures. A developer who
  needs PIX markers can link WinPixEventRuntime locally; that build must not be
  distributed.
- Whether a distributed game may bundle the Agility SDK runtime with a GPLv3
  engine is a distribution question for whoever ships it (see
  `Docs/ThirdParty.md`). The engine works without it.
- The same module will grow Vulkan (Linux, Android) and Metal (Apple) source
  lists; each new vendor library gets the same license check.
