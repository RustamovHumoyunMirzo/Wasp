// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
// Exercises the C ABI the way a foreign-language binding would.
#include "TestHelpers.h"

#include <wasp/wasp.h>

#include <cstring>

namespace {

struct CApiFixture {
    WaspEngine* engine = nullptr;
    WaspScene* scene = nullptr;
    CApiFixture() {
        WaspEngineDesc desc{};
        desc.apiVersion = WASP_API_VERSION;
        if (wasp_engine_create(&desc, &engine) == WASP_OK) wasp_scene_create(engine, "Test", &scene);
    }
    ~CApiFixture() { wasp_engine_destroy(engine); }
};

} // namespace

WASP_TEST(CApiRejectsWrongVersion) {
    WaspEngineDesc desc{};
    desc.apiVersion = WASP_API_VERSION + 1;
    WaspEngine* engine = nullptr;
    WASP_CHECK(wasp_engine_create(&desc, &engine) == WASP_ERROR_VERSION_MISMATCH);
    WASP_CHECK(engine == nullptr);
    WASP_CHECK(std::strlen(wasp_last_error()) > 0);
}

WASP_TEST(CApiObjectsAndFields) {
    CApiFixture f;
    WASP_REQUIRE(f.scene);
    WaspObjectId cam = WASP_NULL_OBJECT;
    WASP_REQUIRE(wasp_object_create(f.scene, "Camera", "Cam", WASP_NULL_OBJECT, &cam) == WASP_OK);
    WASP_CHECK(wasp_object_is_alive(f.scene, cam));
    WASP_CHECK(std::strcmp(wasp_type_name(wasp_object_type(f.scene, cam)), "Camera") == 0);

    WaspValue v{};
    v.type = WASP_VALUE_FLOAT;
    v.as.number = 70.0;
    WASP_CHECK(wasp_object_set(f.scene, cam, "fov", &v) == WASP_OK);
    WaspValue out{};
    WASP_CHECK(wasp_object_get(f.scene, cam, "fov", &out) == WASP_OK);
    WASP_CHECK(out.type == WASP_VALUE_FLOAT && out.as.number == 70.0);
    WASP_CHECK(wasp_object_get(f.scene, cam, "text", &out) == WASP_ERROR_NOT_FOUND);

    WaspObjectId mesh = WASP_NULL_OBJECT;
    WASP_REQUIRE(wasp_object_create(f.scene, "MeshObject", "Gun", cam, &mesh) == WASP_OK);
    WASP_CHECK(wasp_object_parent(f.scene, mesh) == cam);
    WASP_CHECK(wasp_object_first_child(f.scene, cam) == mesh);
    WASP_CHECK(wasp_scene_next_root(f.scene, WASP_NULL_OBJECT) == cam);

    wasp_object_destroy(f.scene, cam);
    WASP_CHECK(!wasp_object_is_alive(f.scene, mesh));
    WASP_CHECK(wasp_object_get(f.scene, cam, "fov", &out) == WASP_ERROR_INVALID_HANDLE);
}

WASP_TEST(CApiReflectionWalk) {
    CApiFixture f;
    WASP_REQUIRE(f.engine);
    const WaspType* button = wasp_type_find(f.engine, "Button");
    WASP_REQUIRE(button);
    WASP_CHECK(wasp_type_is_a(button, wasp_type_find(f.engine, "GuiText")));
    WASP_CHECK(wasp_type_capabilities(button) & WASP_CAP_INTERACTIVE);
    const WaspField* clicks = wasp_type_find_field(button, "clickCount");
    WASP_REQUIRE(clicks);
    WASP_CHECK(wasp_field_flags(clicks) & WASP_FIELD_READ_ONLY);
    WASP_CHECK(wasp_field_value_type(clicks) == WASP_VALUE_INT);

    const WaspMethod* setPerspective = wasp_type_find_method(wasp_type_find(f.engine, "Camera"), "setPerspective");
    WASP_REQUIRE(setPerspective);
    WASP_CHECK(wasp_method_param_count(setPerspective) == 3);
    WASP_CHECK(std::strcmp(wasp_method_param_name(setPerspective, 1), "near") == 0);
    WASP_CHECK(wasp_method_param_type(setPerspective, 0) == WASP_VALUE_FLOAT);
}

namespace {
int g_cUpdates = 0;
void* CCreate(void*, WaspScene*, WaspObjectId) { return &g_cUpdates; }
void CDestroy(void*, void*) {}
void CUpdate(void*, void* instance, WaspScene*, WaspObjectId, float) { ++*static_cast<int*>(instance); }
} // namespace

WASP_TEST(CApiBehaviorRegistration) {
    CApiFixture f;
    WASP_REQUIRE(f.scene);
    WaspBehaviorDesc desc{};
    desc.name = "AudioOnly";
    desc.language = "c";
    desc.requiredCaps = WASP_CAP_AUDIO;
    desc.create = CCreate;
    desc.destroy = CDestroy;
    desc.onUpdate = CUpdate;
    const WaspBehaviorType* behavior = nullptr;
    WASP_REQUIRE(wasp_behavior_register(f.engine, &desc, &behavior) == WASP_OK);
    WASP_CHECK(wasp_behavior_register(f.engine, &desc, nullptr) == WASP_ERROR_ALREADY_EXISTS);

    WaspObjectId audio = WASP_NULL_OBJECT, button = WASP_NULL_OBJECT;
    wasp_object_create(f.scene, "AudioEmitter", "Sfx", WASP_NULL_OBJECT, &audio);
    wasp_object_create(f.scene, "Button", "Ok", WASP_NULL_OBJECT, &button);
    WASP_CHECK(wasp_object_add_behavior(f.scene, button, behavior) == WASP_ERROR_INCOMPATIBLE_BEHAVIOR);
    WASP_CHECK(wasp_object_add_behavior(f.scene, audio, behavior) == WASP_OK);

    g_cUpdates = 0;
    wasp_engine_tick(f.engine, 0.016f);
    WASP_CHECK(g_cUpdates == 1);
    WASP_CHECK(wasp_object_remove_behavior(f.scene, audio, 0) == WASP_OK);
    wasp_engine_tick(f.engine, 0.016f);
    WASP_CHECK(g_cUpdates == 1);
}
