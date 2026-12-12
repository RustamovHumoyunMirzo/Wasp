# Adding a native game module

A game module adds the game's own C++ object **types** and native behaviors
([ADR 0013](../Decisions/0013-native-game-modules.md)). For behaviors written in
a script language, use a script plugin instead. Reference:
`Tests/GameModule/TestGameModule.cpp`.

1. **Code**: register types (data structs follow the TBA rules: plain data, derive
   the parent's struct) and behaviors, then define the module:

   ```cpp
   #include <Wasp3D/Wasp3D.h>

   struct TurretData : wasp::MeshObjectData { float range = 25.f; };
   struct Aim : wasp::Behavior { float turnSpeed = 90.f; void OnUpdate(float dt) override; };

   static wasp::Result RegisterTypes(wasp::TypeRegistry& types) {
       types.Register<TurretData, wasp::MeshObjectData>("Turret", "MeshObject")
           .Field<&TurretData::range>("range");
       return wasp::Result::Ok();
   }
   static wasp::Result RegisterBehaviors(wasp::Engine& engine) {
       return engine.Behaviors().RegisterNative<Aim>("Aim").AllowOn("Turret")
           .Property<&Aim::turnSpeed>("turnSpeed").Commit();
   }
   WASP_GAME_MODULE(MyGame, RegisterTypes, RegisterBehaviors)
   ```

2. **Build** with `wasp_add_game_module(MyGame SOURCES ...)` (CMake). It gives a
   shared library in shared builds and a static one in static builds. Use the same
   toolchain and configuration as Wasp3D: the engine checks `kGameModuleAbiTag`.

3. **Load** it:
   - C++ host: `config.gameModules.push_back("MyGame.dll")`; static builds and iOS:
     `WASP_DECLARE_GAME_MODULE(MyGame);` and
     `config.staticGameModules.push_back(WaspGameModule_MyGame());`.
   - C host: `wasp_engine_create_with_modules(&desc, paths, count, &engine)`.

The types are then ordinary reflected types: scenes save them, scripts see
their fields, and behaviors attach according to their capabilities.
