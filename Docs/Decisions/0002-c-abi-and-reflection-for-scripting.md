# 0002: Stable C ABI + reflection-driven bindings for all languages

- Status: accepted
- Date: 2026-12-12

## Context
Several scripting languages must be supported, and one engine change should reach
all of them without per-language rewrites.

## Decision
- All languages are plugins that depend only on a versioned C ABI.
- Engine types are described once through reflection. Each language implements a
  single generic binder that discovers types, fields and methods at runtime.
- Script behaviors are registered through the same behavior API as native ones.

## Consequences
- Adding an engine field or type requires no language work, and adding a language
  requires no engine work.
- The C ABI must follow strict stability rules (Docs/Architecture/CApi.md).
- Dynamic dispatch costs more than generated bindings. Mitigations: cache
  `WaspField*`, and later add optional generated typings or fast paths, always
  derived from reflection.
