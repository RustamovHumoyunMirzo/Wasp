# Lua scripting (WaspScriptLua)

Lua 5.4 behaviors for Wasp ([ADR 0026](../../Docs/Decisions/0026-lua-first-scripting-language.md)).
The plugin `WaspScriptLua` is built from this folder and the Lua sources in
`ThirdParty/lua`. Shared builds load it from the plugin folder; static builds
(iOS) register it with
`wasp_script_register_language(engine, wasp_script_plugin_entry_Lua(WASP_API_VERSION))`.

Load a script with `wasp_script_load_file(engine, "Scripts/Spinner.lua")`
(`Engine::Scripts().LoadFile` in C++). Errors are written to the engine log with
file and line.

## A behavior

```lua
local Spinner = wasp.behavior("Spinner", {
    requires = "Transform",                -- capability name(s); default: any object
    types = { "MeshObject", "Camera" },    -- optional: only these types (and subtypes)
    properties = {
        { name = "speed", default = 1.5, tooltip = "Radians per second" },
        { name = "target", type = "object" },
    },
})

function Spinner:onStart() self.angle = 0 end

function Spinner:onUpdate(dt)
    self.angle = self.angle + self.speed * dt
    self.owner.rotation = wasp.quatAxisAngle(wasp.vec3(0, 1, 0), self.angle)
end

function Spinner:onDestroy() end
```

- `requires`: one name or a list. Names: `Transform`, `Logic`, `Camera`,
  `Renderable`, `Physics`, `Gui`, `Text`, `Interactive`, `Audio`. Integers 32–63
  name capabilities that a game module defines.
- `properties`: a list (kept in order) or a map `{ speed = 1.5 }` (sorted by name).
  Each needs a `type` or a `default`. Types: `bool`, `int`, `float`, `string`,
  `vec2`, `vec3`, `vec4`, `quat`, `color`, `object`. With only a default, `1` is
  an int and `1.0` a float. The editor and scene files see properties like native
  ones.
- An instance (`self`) is a table: `self.owner` is the object, `self.scene` its
  scene, and properties are plain fields. Other fields are yours.
- The methods are optional. `onUpdate` gets the frame time in seconds.

## Engine objects

Fields and methods come from reflection, the same names the editor shows:

```lua
local o = self.owner
o.position = o.position + wasp.vec3(0, 1, 0)
o.color = { 1, 0, 0 }              -- tables work where a vector or color is expected
local cam = self.scene:create("Camera", "Eye", o)  -- type, name, optional parent
cam:setPerspective(1.0, 0.1, 100)  -- reflected method
```

Helpers on every object: `isAlive()`, `destroy()`, `typeName()`, `isA(typeName)`,
`parent()`, `setParent(obj or nil)`, `children()`, `scene()`, `id()`,
`addBehavior(name)` and `behavior(name)` (both return the Lua instance, `nil`
for behaviors of other languages). A reflected field or method of the same name
wins. Objects compare with `==`.

Scenes: `scene:create(type, name, parent)`, `scene:find(name)` (depth first),
`scene:roots()`.

## Values

`wasp.vec2/vec3/vec4(x, y, ...)`, `wasp.color(r, g, b, a = 1)`,
`wasp.quat(x, y, z, w = 1)`, `wasp.quatAxisAngle(axis, radians)`,
`wasp.quatEuler(x, y, z)`. Vectors support `+ - * /` (with numbers or
componentwise), `==`, `dot`, `length`, `normalized`, `lerp`, `copy` (`cross` on
vec3). `quat * quat` composes, `quat * vec3` rotates. Values read from the
engine are copies: `o.position.x = 1` changes nothing, write the whole value.

## Hot reload

The plugin checks loaded files twice a second. A changed file runs again: its
behaviors get the new methods and running instances keep their state. An instance
stopped by an error runs again after a reload. Changing the property list needs a
restart (logged).

## Other

- `print` and `wasp.log` write to the engine log, `wasp.warn` as a warning.
- `require("name")` finds `name.lua` next to the script. Native modules cannot be
  loaded.
- One Lua state per engine.
