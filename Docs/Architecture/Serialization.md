# Serialization

Scenes are saved through reflection: the serializer walks `TypeInfo::Fields()` and
`BehaviorInfo::properties`, so a field declared once in `BuiltinTypes.cpp`, or a
property registered by a script behavior, is saved and loaded with no
serializer change ([ADR 0011](../Decisions/0011-scene-text-format.md)).

## Text format (`.wscene`)

```
# Wasp scene, text format
wasp-scene 1
object EmptyObject
    name "Player"
    active true
    position 0 0 0
    rotation 0 0.025 0 0.9997
    scale 1 1 1
    behavior ExampleSpinner      # a script behavior: properties come from its plugin
        speed 1
    end
    object Camera                # children nest inside their parent
        id 1                     # present because something references this camera
        name "Eyes"
        fov 75
        far 1000
        clearColor 0.08 0.08 0.1 1
    end
end
```

| Value type | Text |
|---|---|
| bool | `true` / `false` |
| int | `42` |
| float | shortest round-trip form: `0.1`, `1000`, `nan`, `inf` |
| vec2/3/4, quat, color | space-separated floats |
| string | `"text"` with `\"` `\\` `\n` `\t` `\r` escapes |
| object | `@<id>` or `none` |

Rules:
- Saved: every field and behavior property that is not `Transient` and has a
  setter, defaults included, in reflection order. Objects in hierarchy order,
  behaviors in attach order.
- Comments start with `#`, at the start of a line or after a value. Indentation
  is cosmetic.
- Loading is all or nothing. Errors name the line (`scene text line 4: unknown
  object type 'Foo'`). Unknown fields are skipped with a warning; unknown types
  and behaviors are errors (a behavior is unknown when its language plugin is
  not loaded).
- `LoadSceneText(scene, text, parent)` appends to a scene. With a parent object,
  the loaded roots become its children.
- **Version 2** adds prefab instances (`instance "<path>"` blocks holding only
  overrides; grammar in [Prefabs](Prefabs.md)). The writer emits version 1 when
  the scene has no instances; both versions load.

## API

| C++ (`<Wasp3D/Serialization/SceneText.h>`) | C ABI |
|---|---|
| `SaveSceneText(scene, out)` | `wasp_scene_save_text(scene, buffer, capacity, &length)` (`buffer = NULL` queries the length) |
| `LoadSceneText(scene, text, parent, &roots)` | `wasp_scene_load_text(scene, text, length, parent)` |
| `SaveSceneFile(scene, path)` | `wasp_scene_save_file(scene, path)`: atomic replace |
| `LoadSceneFile(scene, path, parent, &roots)` | `wasp_scene_load_file(scene, path, parent)` |

Paths are UTF-8 on every platform. `Samples/HelloWasp` saves its scene, prints
it and loads it into a second scene.

## Binary format (`.wsceneb`)

Same data and rules for shipped games ([ADR 0012](../Decisions/0012-scene-binary-format.md)):
`SaveSceneBinary` / `LoadSceneBinary` / `SaveSceneBinaryFile`
(`<Wasp3D/Serialization/SceneBinary.h>`), C ABI `wasp_scene_save_binary` /
`load_binary` / `save_binary_file`. `LoadSceneFile` and `wasp_scene_load_file`
read both formats (binary files start with `WSCB`). Both formats share the
same rules for which fields and objects are saved (`SerializationCommon.h`).
Prefab instances are stored expanded, without their link.

## Making a field non-persistent

Flag it `FieldFlags::Transient` (`WASP_FIELD_TRANSIENT` for script properties).
Read-only fields are never saved, because they cannot be restored.

## Next

- Asset references (`MeshObject::mesh`, …) resolved by the resource system.
- Persistent object GUIDs for references between scenes.
