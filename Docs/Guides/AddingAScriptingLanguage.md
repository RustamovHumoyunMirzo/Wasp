# Adding a scripting language

`Scripting/Example` is the minimal plugin to copy; `Scripting/Lua` is a complete
one (VM per engine, protected calls, properties, hot reload) to read alongside
these steps. The examples below use a language called `Foo`.

1. `cp -r Scripting/Example Scripting/Foo`, rename the source, and add
   `add_subdirectory(Foo)` to `Scripting/CMakeLists.txt`. In its CMakeLists:

   ```cmake
   wasp_add_script_plugin(Foo SOURCES FooLanguage.c LIBS foo::foo)
   ```

   This produces `WaspScriptFoo.(dll|so|dylib)` in `bin/`, where the engine finds
   it. A VM vendored as a submodule can be an OBJECT library compiled into the
   plugin, with its own warning level (see `Scripting/Lua/CMakeLists.txt`).

2. Declare the entry point with the macro and describe the language:

   ```c
   WASP_SCRIPT_PLUGIN_ENTRY(Foo) {
       return hostApiVersion == WASP_API_VERSION ? &g_language : NULL;
   }
   ```

   In shared builds this exports `wasp_script_plugin_entry`, and the engine finds
   it. In static builds (iOS) it defines `wasp_script_plugin_entry_Foo`, which the
   host registers with `wasp_script_register_language`.

3. In `initialize`, create the VM and build **one generic object binding**:
   - an object proxy holds `(WaspScene*, WaspObjectId)`;
   - property get/set → `wasp_object_type` → `wasp_type_find_field` →
     `wasp_object_get_field` / `wasp_object_set_field` (cache `WaspField*` per type);
   - method call → `wasp_object_call`;
   - convert `WaspValue` ↔ VM values in one place;
   - skip fields and methods flagged `WASP_FIELD_NO_SCRIPT`.

   **Never** write a binding for a specific engine type. That rule keeps every
   language in sync with the engine automatically.

4. In `loadFile`, compile the script and register each behavior it defines with
   `wasp_behavior_register`:
   - `requiredCaps` / `allowedTypes` come from the script's declaration (for
     example `@requires("Audio")`);
   - `create` instantiates the script object and returns its VM reference;
     `onStart` / `onUpdate` / `onDestroy` call into the VM; `destroy` releases the
     reference;
   - expose script fields as `WaspPropertyDesc` so the editor shows them.

5. `update`: GC steps, hot-reload polling. `shutdown`: close the VM. By then every
   behavior instance has been destroyed.

6. Tests: copy `Tests/TestScripting.cpp` and add the plugin target to the
   `add_dependencies` line in `Tests/CMakeLists.txt`.

7. Docs: `CHANGELOG.md`, plus a `Scripting/<Lang>/README.md` describing the
   script-side syntax.

Platform note: iOS forbids JIT and runtime code loading. A language must offer an
interpreter or AOT mode there, and its plugin must also build as a static
library (`-DWASP_BUILD_SHARED=OFF` checks this on desktop).

Language-specific code stays inside `Scripting/<Lang>/`. If a language needs
something the C ABI lacks, add it to the C ABI (generically, see
`Docs/Architecture/CApi.md`) so that every language benefits.
