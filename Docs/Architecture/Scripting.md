# Scripting

## Goal

Add a language without touching the engine, and make every engine change reach
every language without touching the languages.

## How

```
           declares once                    discovers at runtime
C++ type ─────────────────▶ Reflection ─────────────────────────▶ Language plugin
registration                (TypeInfo)        via C ABI           (one generic binder)
```

1. **The engine knows no language.** `ScriptHost` loads any shared library named
   `WaspScript*` from the plugin directory that exports
   `wasp_script_plugin_entry`, and talks to it through `WaspScriptLanguageDesc`
   (`initialize`, `shutdown`, `loadFile`, `update`).
2. **Each language has one generic binder.** Examples: a Lua `__index` metamethod
   or a C# `DynamicObject`. The binder resolves `obj.fov` with
   `wasp_type_find_field` + `wasp_object_get_field`, and `obj.play()` with
   `wasp_object_call`. It never writes a binding per engine type. New fields and
   methods appear in every language automatically, and so do new object types.
3. **Script behaviors are ordinary behaviors.** A language registers each
   script-defined behavior with `wasp_behavior_register`. Its callbacks forward to
   the VM, and its properties use the `WaspPropertyDesc` get/set callbacks, so the
   editor shows script properties exactly like native ones. TBA compatibility
   rules apply unchanged.
4. **Plugins depend only on the C ABI.** They do not need recompiling when engine
   internals change, they can be built with a different compiler, and they can be
   written in C, C++, Rust or Zig.

## Optional: generated typings

For IDE autocompletion, a language may *generate* type stubs (`.d.ts`, `.pyi`,
C# partials) from reflection at build or editor time. These are derived artifacts,
never hand-maintained.

## Languages

- **Lua 5.4** (`Scripting/Lua`, [ADR 0026](../Decisions/0026-lua-first-scripting-language.md)):
  the real language. Script API: [`Scripting/Lua/README.md`](../../Scripting/Lua/README.md).
  Hot reload, declared properties, errors with file and line. `Tests/TestLua.cpp`.
- **Example** (`Scripting/Example/ExampleLanguage.c`): a minimal plugin in one C
  file, including script files (`.wex`) that define behaviors. The smallest
  reference for a new language. `Tests/TestScripting.cpp`.

## Platforms

Plugins are shared libraries on Windows, Linux, macOS and Android. On iOS they are
static libraries registered by the host, and the language must not JIT. See
[Platforms](Platforms.md).

## Threading and lifetime

- Callbacks run on the main thread during `Engine::Tick`.
- Behavior instances are destroyed before the language's `shutdown()`, which runs
  before its library is unloaded.
