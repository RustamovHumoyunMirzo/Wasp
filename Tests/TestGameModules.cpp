// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "TestHelpers.h"

#include <Wasp3D/Runtime/GameModule.h>
#include <Wasp3D/Serialization/SceneText.h>

#include <string>

using namespace wasp;

#if defined(WASP_STATIC)
WASP_DECLARE_GAME_MODULE(TestGame);
#endif

namespace {

std::unique_ptr<Engine> MakeEngineWithTestModule() {
    EngineConfig config;
    config.appName = "WaspTests";
#if defined(WASP_STATIC)
    config.staticGameModules.push_back(WaspGameModule_TestGame());
#else
    config.gameModules.push_back(std::string(WASP_TEST_MODULE_PREFIX "WaspGameTest") + WASP_TEST_MODULE_EXTENSION);
#endif
    std::unique_ptr<Engine> engine;
    if (!Engine::Create(config, engine)) return nullptr;
    return engine;
}

} // namespace

WASP_TEST(GameModuleRegistersTypesAndBehaviors) {
    auto engine = MakeEngineWithTestModule();
    WASP_REQUIRE(engine);
    WASP_REQUIRE(engine->GameModuleCount() == 1);
    WASP_CHECK(std::string(engine->GameModuleAt(0)->name) == "TestGame");

    const TypeInfo* turret = engine->Types().Find("Turret");
    WASP_REQUIRE(turret);
    WASP_CHECK(turret->Parent() == engine->Types().Find("MeshObject"));
    WASP_CHECK(turret->FindField("range") && turret->FindField("color")); // own + inherited
    WASP_CHECK(HasCapabilities(turret->Caps(), Capability::Renderable));

    const BehaviorInfo* aim = engine->Behaviors().Find("Aim");
    WASP_REQUIRE(aim);
    Scene* scene = engine->CreateScene("Game");
    ObjectId t, mesh;
    WASP_REQUIRE(scene->Create(*turret, "Turret", {}, t).IsOk());
    WASP_REQUIRE(scene->Create(*engine->Types().Find("MeshObject"), "Plain", {}, mesh).IsOk());
    WASP_CHECK(scene->AddBehavior(t, *aim).IsOk());
    WASP_CHECK(scene->AddBehavior(mesh, *aim).Code() == ErrorCode::IncompatibleBehavior); // TBA: only on Turret
    WASP_CHECK(scene->SetField(t, *turret->FindField("range"), Value::Of(40.0)).IsOk());
    WASP_CHECK(scene->SetBehaviorProperty(t, 0, "target", Value::Of(mesh)).IsOk());
    engine->Tick(0.016f);

    // Module types and behaviors serialize through reflection like built-ins.
    std::string text;
    WASP_REQUIRE(SaveSceneText(*scene, text).IsOk());
    WASP_CHECK(text.find("object Turret") != std::string::npos && text.find("range 40") != std::string::npos);
    Scene* copy = engine->CreateScene("Copy");
    WASP_REQUIRE(LoadSceneText(*copy, text).IsOk());
    std::string again;
    WASP_REQUIRE(SaveSceneText(*copy, again).IsOk());
    WASP_CHECK(again == text);
}

WASP_TEST(GameModuleFailuresFailEngineCreation) {
    EngineConfig config;
    std::unique_ptr<Engine> engine;

    GameModule wrongToolchain;
    wrongToolchain.abiTag = "wasp-cpp1/api1/othercompiler";
    wrongToolchain.name = "Wrong";
    config.staticGameModules = {&wrongToolchain};
    WASP_CHECK(Engine::Create(config, engine).Code() == ErrorCode::VersionMismatch);
    WASP_CHECK(!engine);

    GameModule clash;
    clash.name = "Clash";
    clash.registerTypes = [](TypeRegistry& types) {
        types.Register<>("Camera", "Object"); // already a built-in
        return Result::Ok();
    };
    config.staticGameModules = {&clash};
    WASP_CHECK(!Engine::Create(config, engine).IsOk());

    GameModule refuses;
    refuses.name = "Refuses";
    refuses.registerBehaviors = [](Engine&) { return Result{ErrorCode::Internal, "module said no"}; };
    config.staticGameModules = {&refuses, &refuses};
    WASP_CHECK(Engine::Create(config, engine).Code() == ErrorCode::AlreadyExists); // loaded twice
    config.staticGameModules = {&refuses};
    WASP_CHECK(Engine::Create(config, engine).Code() == ErrorCode::Internal);

#if defined(WASP_PLATFORM_DYNAMIC_PLUGINS) && !defined(WASP_STATIC)
    config.staticGameModules.clear();
    config.gameModules = {"NoSuchGameModule.dll"};
    WASP_CHECK(Engine::Create(config, engine).Code() == ErrorCode::NotFound);
#endif
}
