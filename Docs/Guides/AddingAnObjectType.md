# Adding an object type

Example: a `Light` type.

1. **Header** `Engine/Include/Wasp3D/Objects/Light.h`: the data struct plus the
   typed wrapper.

   ```cpp
   struct LightData {              // plain data: no virtuals
       Color color{1, 1, 1, 1};
       f32 intensity = 1.f;
       f32 range = 10.f;
   };

   class WASP_API Light : public ObjectRef {
   public:
       static constexpr const char* kTypeName = "Light";
       using Data = LightData;
       using ObjectRef::ObjectRef;
       Data& Native() const { return NativeAs<Data>(); }
       void Flash(f32 seconds) const;   // native API
   };
   ```

   For a subtype of a type that has data, derive the struct
   (`struct SpotLightData : LightData { ... }`) and register with
   `Register<SpotLightData, LightData>(...)`.

2. **Capabilities.** If the type opens a new domain, add a capability bit in
   **both** `wasp.h` (`WASP_CAP_*`, append-only) and `TBA/Capability.h`, plus its
   name in `Source/Core/Names.cpp`.

3. **Register** in `RegisterBuiltinTypes` (`Source/Objects/BuiltinTypes.cpp`):

   ```cpp
   types.Register<LightData>("Light", "Object")
       .Caps(Capability::Light)
       .Field<&LightData::color>("color")
       .Field<&LightData::intensity>("intensity").Range(0.f, 1000.f)
       .Field<&LightData::range>("range").Range(0.f, 1.0e5f).Tooltip("World units")
       .Method<&Light::Flash>("flash", {"seconds"});
   ```

4. **Native methods** go in `Source/Objects/BuiltinTypes.Methods.cpp`, or in a new
   `.cpp` added to `Engine/CMakeLists.txt`.
5. Include the header from `Objects/BuiltinTypes.h`.
6. **Tests**: registration, fields, methods, and capability compatibility.
7. **Docs**: the hierarchy table in `Docs/Architecture/ObjectModel.md`, and
   `CHANGELOG.md`.

The new type then appears in the C ABI, every scripting language and (later) the
editor inspector with no further work.

Game code adds types the same way from a native game module, without touching
the engine: see [AddingAGameModule.md](AddingAGameModule.md). Fields flagged
`FieldFlags::Transient` are not saved in scenes; every other writable field is
([Serialization](../Architecture/Serialization.md)).
