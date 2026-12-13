# 0026: Lua 5.4 is the first scripting language

- Status: accepted
- Date: 2026-12-13

## Context

M3 asks for a first real scripting language behind the generic plugin interface
(ADR 0002). It must:

- run on all five targets, including iOS, where JIT and runtime code loading are
  forbidden;
- embed into a plugin that uses only the C ABI;
- be GPLv3-compatible.

The candidates were Lua, C# and others. C# needs a runtime (Mono/CoreCLR), with
AOT on iOS and a large footprint. Lua is a small C library, interpreted, MIT-licensed,
and the usual choice for game scripting.

## Decision

- **Lua 5.4.9**, the reference interpreter, as a shallow git submodule
  (`ThirdParty/lua`, tag `v5.4.9`). No LuaJIT: it would not JIT on iOS anyway.
- **One plugin, `WaspScriptLua`**, in plain C (`Scripting/Lua/LuaLanguage.c`).
  Lua reports errors with `longjmp`; C has no destructors that it could skip.
  The interpreter is compiled into the plugin as an object library, with its own
  warning level (third-party code). POSIX features on POSIX systems;
  `LUA_USE_IOS` on iOS (no `system()`).
- **One generic binding.** An engine object is a userdata `(scene, id)`.
  `__index`/`__newindex` resolve fields and methods through reflection, so every
  engine and game-module type works with no Lua code per type. Fields flagged
  `NO_SCRIPT` are refused, `READ_ONLY` fields cannot be written. A few helpers
  (`isAlive`, `destroy`, `parent`, `children`, `behavior`, ...) come after the
  reflected names, so an engine field always wins.
- **Values convert by the expected type.** The target field or parameter type
  decides how a Lua value converts, so `obj.color = {1, 0, 0}` works. Values from
  the engine get metatables from a small Lua prelude (`vec2/3/4`, `quat`, `color`
  with arithmetic), embedded into the plugin at configure time.
- **Behaviors are declared in the script:**
  `local B = wasp.behavior("Name", { requires = ..., types = ..., properties = ... })`
  returns the class table; `B:onStart()`, `B:onUpdate(dt)`, `B:onDestroy()` are
  optional methods. Each instance is a Lua table with `owner`, `scene` and its
  property values. Properties register as `WaspPropertyDesc`, so the editor and
  scene files see them like native ones. Types come from the declaration or the
  default value.
- **Errors never cross the C ABI.** Every call into Lua is a `lua_pcall` with a
  traceback; errors go to the engine log with file and line. An instance whose
  callback raises is stopped until its script is reloaded.
- **Hot reload by polling.** `update()` checks the loaded files' modification
  time and size every 0.5 s and re-runs a changed file. `wasp.behavior` with a
  name the same file already defined returns the same class table with its
  methods cleared, so live instances keep their state and use the new code. A
  changed property list is reported; it applies on restart.
- **No native modules.** `package.cpath` is empty, `package.loadlib` and the C
  searchers are removed: scripts stay portable to iOS. `require` finds `.lua`
  files next to the script.

## Consequences

- Scripts reach every engine type the day it is registered; the plugin does not
  change when the engine gains fields, methods or types.
- One Lua state per engine: scripts of one engine share globals.
- Hot reload is per file and keeps instance state; it does not migrate changed
  property lists.
- Polling costs one `stat` per loaded file every half second. A file-system
  watcher can replace it once the editor exists.
- The plugin owns an extra dependency to keep updated (Lua patch releases).
