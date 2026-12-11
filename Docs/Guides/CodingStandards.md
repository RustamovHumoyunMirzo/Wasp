# Coding standards

Formatting is enforced by `.clang-format` (run `clang-format -i` on changed files)
and `.editorconfig`.

## File header

Every source, header and CMake file starts with:

```cpp
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
```

(`/* */` in C files and C ABI headers, `#` in CMake.)

## C++

- C++20. Namespace `wasp`. No `using namespace` in headers.
- Naming: `PascalCase` types and functions, `camelCase` locals/parameters/
  struct data fields, `m_` members of classes, `g_` file-local globals, `k`
  constants, `WASP_` macros.
- Files: `PascalCase.h/.cpp`. The public header path mirrors the source path
  (`Include/Wasp3D/Scene/Scene.h` ↔ `Source/Scene/Scene.cpp`).
- `#pragma once` for C++ headers; include guards (`WASP_*_H`) for C headers.
- Includes: own header, then `<Wasp3D/...>`, then `"Internal/..."`, then
  standard headers.
- **Errors**: no exceptions in engine code. Return `wasp::Result` and propagate
  it with `WASP_TRY`. Messages are string literals; log dynamic detail before
  returning.
- **Asserts** (`WASP_ASSERT`) are for programmer errors inside the engine only.
- **Ownership**: `std::unique_ptr` for ownership, raw pointers and references for
  non-owning access, `ObjectId` across frames.
- **Hot paths** (per-object, per-frame): no allocations, no string lookups, no
  virtual calls per element. Iterate typed pools; cache `FieldInfo*`.
- Export with `WASP_API` only what the editor or modules need. Keep the rest
  internal (`Source/Internal`).
- No platform `#ifdef`s outside `Source/Platform/` (and the render backends).

## C (C ABI and plugins)

- C11, `wasp_snake_case` functions, `WaspPascalCase` types,
  `WASP_UPPER_CASE` constants.
- Every function documents ownership and lifetime of what it returns.

## Commits

- Small, focused, buildable. Imperative subject line (`Add Light object type`).
- Update the tests, docs and `CHANGELOG.md` in the same commit as the code.
