# Wasp

**Wasp** is an editor-first, cross-platform 3D game engine built on the
**Typed-Behavior Architecture (TBA)**. Objects are strongly typed (`Camera`,
`MeshObject`, `Button`, …). Logic comes as **behaviors** that attach only where the
type's capabilities allow. Any object can parent any other.

- Runtime: `Wasp3D` shared library with a stable C ABI and a C++ API
- Rendering: [TheForge](https://github.com/ConfettiFX/The-Forge) (D3D12 / Vulkan / Metal), in progress
- Scripting: language plugins that bind generically through reflection
- Game runtime: Windows, Linux, macOS, Android, iOS
- Editor (planned): Windows, Linux, macOS, Android (no iOS editor)

```sh
git submodule update --init --depth 1
cmake --preset ninja-debug
cmake --build --preset ninja-debug
ctest --preset ninja-debug
```

## License

Wasp is free software, licensed under the **GNU General Public License v3.0 or
later** ([`LICENSE`](LICENSE), SPDX: `GPL-3.0-or-later`). Third-party components
keep their own licenses (TheForge: Apache-2.0, which is GPLv3-compatible). See
[`Docs/Decisions/0006-license-gplv3.md`](Docs/Decisions/0006-license-gplv3.md).

Documentation: [`Docs/`](Docs/README.md) · Concept: [`ConceptTBA.txt`](ConceptTBA.txt) ·
Status: [`Docs/Roadmap.md`](Docs/Roadmap.md) · Contributors and AI agents: [`AGENTS.md`](AGENTS.md)
