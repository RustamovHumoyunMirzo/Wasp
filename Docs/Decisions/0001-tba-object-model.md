# 0001: Typed-Behavior Architecture instead of ECS

- Status: accepted
- Date: 2026-12-12

## Context
Wasp is editor-first. Generic component lists produce cluttered inspectors and
allow invalid combinations, and pure ECS makes "what is this object?" a query
rather than a fact.

## Decision
Objects have one strict type, defined by native data plus capabilities. Logic
attaches as behaviors whose required capabilities gate where they can go. Data is
stored per type in dense pools, common data in a record table, and objects are
addressed by generational handles. Hierarchy is unrestricted.

## Consequences
- The inspector shows a type's identity fields, and invalid states are impossible
  by construction.
- Per-type pools keep cache-friendly iteration for systems such as rendering.
- New capabilities need a bit in the C ABI (append-only). Type hierarchies need
  care (single inheritance of data structs).
