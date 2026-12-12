// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// A minimal native game module (ADR 0013), used by TestGameModules.cpp: one
// object type derived from MeshObject and one behavior restricted to it.
#include <Wasp3D/Wasp3D.h>

namespace {

struct TurretData : wasp::MeshObjectData {
    float range = 25.f;
    wasp::i64 ammo = 30;
};

struct Aim : wasp::Behavior {
    float turnSpeed = 90.f;
    wasp::ObjectId target;
    wasp::i64 updates = 0;
    void OnUpdate(float) override { ++updates; }
};

wasp::Result RegisterTypes(wasp::TypeRegistry& types) {
    types.Register<TurretData, wasp::MeshObjectData>("Turret", "MeshObject")
        .Field<&TurretData::range>("range").Range(0.f, 1000.f)
        .Field<&TurretData::ammo>("ammo");
    return wasp::Result::Ok(); // registration errors surface in TypeRegistry::Finalize
}

wasp::Result RegisterBehaviors(wasp::Engine& engine) {
    return engine.Behaviors()
        .RegisterNative<Aim>("Aim")
        .AllowOn("Turret")
        .Property<&Aim::turnSpeed>("turnSpeed")
        .Property<&Aim::target>("target")
        .Commit();
}

} // namespace

WASP_GAME_MODULE(TestGame, RegisterTypes, RegisterBehaviors)
