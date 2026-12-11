// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "TestHelpers.h"

using namespace wasp;

namespace {

struct Counter : Behavior {
    int starts = 0;
    int updates = 0;
    float step = 1.f;
    void OnStart() override { ++starts; }
    void OnUpdate(float) override { ++updates; }
};

struct GameManager : Behavior {};
struct Ragdoll : Behavior {};
struct Doppler : Behavior {};

struct SelfDestruct : Behavior {
    void OnUpdate(float) override { Owner().GetScene()->Destroy(Owner().Id()); }
};

} // namespace

WASP_TEST(NativeBehaviorLifecycle) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    const BehaviorInfo* info = nullptr;
    WASP_REQUIRE(engine->Behaviors().RegisterNative<Counter>("Counter")
                     .Requires(Capability::Transform)
                     .Property<&Counter::step>("step")
                     .Commit(&info)
                     .IsOk());

    Scene* scene = engine->CreateScene("Test");
    EmptyObject obj = scene->Create<EmptyObject>("Obj");
    WASP_REQUIRE(scene->AddBehavior(obj.Id(), *info).IsOk());
    engine->Tick(0.016f);
    engine->Tick(0.016f);
    auto* counter = static_cast<Counter*>(scene->BehaviorInstance(obj.Id(), 0));
    WASP_REQUIRE(counter);
    WASP_CHECK(counter->starts == 1 && counter->updates == 2);

    WASP_CHECK(scene->SetBehaviorProperty(obj.Id(), 0, "step", Value::Of(2.5)).IsOk());
    WASP_CHECK(counter->step == 2.5f);

    obj.SetActive(false); // inactive objects do not update
    engine->Tick(0.016f);
    WASP_CHECK(counter->updates == 2);
}

WASP_TEST(TbaRejectsIncompatibleBehaviors) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    BehaviorRegistry& behaviors = engine->Behaviors();
    const BehaviorInfo *manager = nullptr, *ragdoll = nullptr, *doppler = nullptr;
    WASP_REQUIRE(behaviors.RegisterNative<GameManager>("GameManager").Requires(Capability::Logic).Commit(&manager).IsOk());
    WASP_REQUIRE(behaviors.RegisterNative<Ragdoll>("Ragdoll").Requires(Capability::Physics | Capability::Renderable).Commit(&ragdoll).IsOk());
    WASP_REQUIRE(behaviors.RegisterNative<Doppler>("Doppler").Requires(Capability::Audio).Commit(&doppler).IsOk());

    const TypeRegistry& types = engine->Types();
    WASP_CHECK(CanAttach(*manager, *types.Find("EmptyObject")));
    WASP_CHECK(!CanAttach(*manager, *types.Find("Camera")));
    WASP_CHECK(CanAttach(*ragdoll, *types.Find("MeshObject")));
    WASP_CHECK(!CanAttach(*ragdoll, *types.Find("Camera")));     // no ragdoll on a camera
    WASP_CHECK(CanAttach(*doppler, *types.Find("AudioEmitter")));
    WASP_CHECK(!CanAttach(*doppler, *types.Find("Button")));     // no Doppler on a button

    Scene* scene = engine->CreateScene("Test");
    Camera cam = scene->Create<Camera>("Cam");
    WASP_CHECK(scene->AddBehavior(cam.Id(), *ragdoll).Code() == ErrorCode::IncompatibleBehavior);
    WASP_CHECK(scene->BehaviorCount(cam.Id()) == 0);

    const auto forEmpty = behaviors.CompatibleWith(*types.Find("EmptyObject"));
    WASP_CHECK(forEmpty.size() == 1 && forEmpty[0] == manager);
}

WASP_TEST(AllowedTypesNarrowCompatibility) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    const BehaviorInfo* info = nullptr;
    WASP_REQUIRE(engine->Behaviors().RegisterNative<Counter>("GuiOnly").AllowOn("GuiText").Commit(&info).IsOk());
    const TypeRegistry& types = engine->Types();
    WASP_CHECK(CanAttach(*info, *types.Find("GuiText")));
    WASP_CHECK(CanAttach(*info, *types.Find("Button"))); // subtype
    WASP_CHECK(!CanAttach(*info, *types.Find("MeshObject")));
    WASP_CHECK(!engine->Behaviors().RegisterNative<Counter>("Bad").AllowOn("NoSuchType").Commit().IsOk());
}

WASP_TEST(DestroyDuringUpdateIsDeferred) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    const BehaviorInfo* info = nullptr;
    WASP_REQUIRE(engine->Behaviors().RegisterNative<SelfDestruct>("SelfDestruct").Commit(&info).IsOk());
    Scene* scene = engine->CreateScene("Test");
    EmptyObject obj = scene->Create<EmptyObject>("Doomed");
    MeshObject child = scene->Create<MeshObject>("Child", obj);
    WASP_REQUIRE(scene->AddBehavior(obj.Id(), *info).IsOk());
    engine->Tick(0.016f);
    WASP_CHECK(!obj.IsValid() && !child.IsValid());
    WASP_CHECK(scene->ObjectCount() == 0);
}
