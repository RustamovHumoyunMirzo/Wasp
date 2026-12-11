// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "TestHelpers.h"

#include <cmath>

using namespace wasp;

WASP_TEST(AbstractTypesCannotBeInstantiated) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Test");
    ObjectId id;
    WASP_CHECK(scene->Create("GuiElement", "x", {}, id).Code() == ErrorCode::InvalidArgument);
    WASP_CHECK(scene->Create("Object", "x", {}, id).Code() == ErrorCode::InvalidArgument);
    WASP_CHECK(scene->Create("Unknown", "x", {}, id).Code() == ErrorCode::NotFound);
}

WASP_TEST(AnyObjectCanParentAnyOther) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Test");
    Camera cam = scene->Create<Camera>("Cam");
    MeshObject weapon = scene->Create<MeshObject>("Weapon", cam);  // mesh under camera
    GuiText label = scene->Create<GuiText>("HealthBar", weapon);   // GUI under mesh
    WASP_CHECK(weapon.Parent() == cam);
    WASP_CHECK(label.Parent() == weapon);
    WASP_CHECK(cam.SetParent(label).Code() == ErrorCode::InvalidArgument); // cycle
    WASP_CHECK(label.SetParent({}).IsOk());                                // back to root
    WASP_CHECK(!label.Parent().IsValid());
}

WASP_TEST(DestroyRemovesSubtreeAndInvalidatesHandles) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Test");
    EmptyObject root = scene->Create<EmptyObject>("Root");
    Camera child = scene->Create<Camera>("Child", root);
    Camera other = scene->Create<Camera>("Other");
    other.Native().fovDegrees = 33.f;
    WASP_CHECK(scene->ObjectCount() == 3);

    scene->Destroy(root.Id());
    WASP_CHECK(!root.IsValid() && !child.IsValid());
    WASP_CHECK(scene->ObjectCount() == 1);
    WASP_CHECK(other.Native().fovDegrees == 33.f); // pool compaction kept data with its owner

    // Slot reuse must not resurrect stale handles.
    EmptyObject reused = scene->Create<EmptyObject>("Reused");
    WASP_CHECK(reused.IsValid());
    WASP_CHECK(!root.IsValid());
}

WASP_TEST(TypedPoolsStayConsistentUnderChurn) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Test");
    std::vector<MeshObject> meshes;
    for (int i = 0; i < 100; ++i) {
        MeshObject m = scene->Create<MeshObject>("Mesh");
        m.Native().mesh = "mesh_" + std::to_string(i);
        meshes.push_back(m);
    }
    for (int i = 0; i < 100; i += 3) scene->Destroy(meshes[i].Id());
    for (int i = 0; i < 100; ++i) {
        if (i % 3 == 0) WASP_CHECK(!meshes[i].IsValid());
        else WASP_CHECK(meshes[i].Native().mesh == "mesh_" + std::to_string(i));
    }
    int visited = 0;
    scene->ForEachOfType(*engine->Types().Find("MeshObject"), [&](ObjectId, void*) { ++visited; });
    WASP_CHECK(visited == 66);
}

WASP_TEST(WorldTransformsFollowHierarchy) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Test");
    EmptyObject parent = scene->Create<EmptyObject>("Parent");
    MeshObject child = scene->Create<MeshObject>("Child", parent);
    parent.SetPosition({10, 0, 0});
    parent.SetRotation(Quat::FromAxisAngle({0, 1, 0}, 3.14159265f / 2.f)); // +90 deg around Y
    child.SetPosition({1, 0, 0});
    scene->UpdateTransforms();
    const Vec3 world = child.WorldMatrix().Translation();
    WASP_CHECK(std::fabs(world.x - 10.f) < 1e-4f);
    WASP_CHECK(std::fabs(world.z + 1.f) < 1e-4f); // +X rotated +90 deg about Y -> -Z
}
