# Reflection

Reflection is the backbone that makes Wasp editor-first and multi-language.
**A field or method is declared once**, and the declaration feeds:

- the editor inspector (names, types, ranges, tooltips, categories, read-only);
- serialization (fields without `Transient`);
- the C ABI (`wasp_type_field_at`, `wasp_object_get/set/call`);
- every scripting language (they bind generically from reflection).

## Declaring

```cpp
types.Register<CameraData>("Camera", "Object")
    .Caps(Capability::Camera)
    .Field<&CameraData::fovDegrees>("fov").Range(1.f, 179.f).Tooltip("Vertical FOV")
    .Method<&Camera::SetPerspective>("setPerspective", {"fov", "near", "far"});
```

- `Field<&Struct::member>` generates typed get/set functions at compile time.
  There is no per-field glue and no virtual dispatch. `Range` clamps on set.
- `Method<&Wrapper::Fn>` generates an invoker that converts `Value` arguments to
  the C++ parameter types and the return value back.
- Flags: `ReadOnly`, `Hidden` (not in inspector), `NoScript` (script binders must
  skip it), `Transient` (not serialized).

## Values

`wasp::Value` **is** a `WaspValue` (same layout), so values cross the C ABI by
pointer. Script-facing types: bool, int (int64), float (double), vec2/3/4, quat,
color, string (UTF-8 view), object (handle). Narrower native storage (`float`,
`int32`) is converted. An int may be assigned to a float field; every other
mismatch is `TypeMismatch`.

Supported native field types: `bool`, any integer, `float`/`double`, `Vec2`,
`Vec3`, `Vec4`, `Quat`, `Color`, `std::string`, `ObjectId`. To add one, specialize
`ValueTraits<T>` in `Reflection/Value.h` (and a `WASP_VALUE_*` if the C side needs
a new kind: an ABI addition).

## Storage kinds

`FieldStorage::Common` (in `ObjectRecord`, the root `Object` type),
`Native` (the type's pool), `Behavior` (behavior instance). `Scene` resolves the
data pointer. Accessors never know where they live.

## Registration lifecycle

Register parents before children. `TypeRegistry::Finalize()` flattens inherited
fields and methods (base first), rejects names that hide inherited ones, and locks
the registry. Field indices are stable after that, so bindings may cache
`WaspField*`.
