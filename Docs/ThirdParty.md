# Third-party components

Wasp is GPL-3.0-or-later, so every dependency must be GPLv3-compatible.
Add a row whenever a dependency is added, updated or removed.

| Component | Version | Location | License | Used for |
|---|---|---|---|---|
| [TheForge](https://github.com/ConfettiFX/The-Forge) | v1.63 | `ThirdParty/TheForge` (submodule) | Apache-2.0 | rendering backend (milestone M1) |

TheForge bundles its own third-party code under `ThirdParty/TheForge/Common_3/*/ThirdParty`.
Before linking any of it into Wasp, check its license here.

Build-time only (not distributed): CMake, Ninja, the C/C++ toolchain. MinGW
runtime DLLs copied next to binaries (`libstdc++`, `libgcc_s`, `libwinpthread`)
are covered by the GCC Runtime Library Exception and the MinGW-w64 licenses.
