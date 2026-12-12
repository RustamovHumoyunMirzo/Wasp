// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
// Exercises the C ABI the way a foreign-language binding would.
#include "TestHelpers.h"

#include <wasp/wasp.h>
#include <wasp/wasp_platform.h>

#include <cstring>
#include <string>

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

WASP_TEST(CApiSceneText) {
    CApiFixture f;
    WASP_REQUIRE(f.scene);
    WaspObjectId cam = WASP_NULL_OBJECT;
    WASP_REQUIRE(wasp_object_create(f.scene, "Camera", "Cam", WASP_NULL_OBJECT, &cam) == WASP_OK);

    size_t length = 0;
    WASP_REQUIRE(wasp_scene_save_text(f.scene, nullptr, 0, &length) == WASP_OK);
    WASP_REQUIRE(length > 0);
    std::string text(length + 1, '\0');
    char tiny[4];
    WASP_CHECK(wasp_scene_save_text(f.scene, tiny, sizeof(tiny), &length) == WASP_ERROR_INVALID_ARGUMENT);
    WASP_REQUIRE(wasp_scene_save_text(f.scene, text.data(), text.size(), &length) == WASP_OK);
    text.resize(length);
    WASP_CHECK(text.find("object Camera") != std::string::npos);

    const uint32_t before = wasp_scene_object_count(f.scene);
    WASP_CHECK(wasp_scene_load_text(f.scene, text.data(), text.size(), cam) == WASP_OK); // a copy under the camera
    WASP_CHECK(wasp_scene_object_count(f.scene) == before + 1);
    WASP_CHECK(wasp_object_first_child(f.scene, cam) != WASP_NULL_OBJECT);

    const char* broken = "wasp-scene 1\nobject Nope\nend\n";
    WASP_CHECK(wasp_scene_load_text(f.scene, broken, std::strlen(broken), WASP_NULL_OBJECT) == WASP_ERROR_NOT_FOUND);
    WASP_CHECK(std::strstr(wasp_last_error(), "line 2") != nullptr);
    WASP_CHECK(wasp_scene_load_file(f.scene, "no/such/file.wscene", WASP_NULL_OBJECT) == WASP_ERROR_NOT_FOUND);

    size_t size = 0;
    WASP_REQUIRE(wasp_scene_save_binary(f.scene, nullptr, 0, &size) == WASP_OK && size > 4);
    std::string binary(size, '\0');
    WASP_CHECK(wasp_scene_save_binary(f.scene, binary.data(), 2, &size) == WASP_ERROR_INVALID_ARGUMENT);
    WASP_REQUIRE(wasp_scene_save_binary(f.scene, binary.data(), binary.size(), &size) == WASP_OK);
    WASP_CHECK(binary.compare(0, 4, "WSCB") == 0);
    const uint32_t count = wasp_scene_object_count(f.scene);
    WASP_CHECK(wasp_scene_load_binary(f.scene, binary.data(), binary.size(), WASP_NULL_OBJECT) == WASP_OK);
    WASP_CHECK(wasp_scene_object_count(f.scene) == count * 2);
    WASP_CHECK(wasp_scene_load_binary(f.scene, binary.data(), 3, WASP_NULL_OBJECT) == WASP_ERROR_INVALID_ARGUMENT);
}

WASP_TEST(CApiAndroidActivity) {
#if defined(WASP_PLATFORM_ANDROID)
    WASP_CHECK(wasp_android_set_activity(nullptr) == WASP_OK);
#else
    int dummy = 0;
    WASP_CHECK(wasp_android_set_activity(&dummy) == WASP_ERROR_NOT_SUPPORTED);
    WASP_CHECK(std::strlen(wasp_last_error()) > 0);
#endif
}

WASP_TEST(CApiRenderSurfaceAndStats) {
    CApiFixture f;
    WASP_REQUIRE(f.scene);
    WASP_CHECK(std::strcmp(wasp_engine_renderer_name(f.engine), "Null") == 0);

    WaspObjectId cam = WASP_NULL_OBJECT, mesh = WASP_NULL_OBJECT, hidden = WASP_NULL_OBJECT;
    WASP_REQUIRE(wasp_object_create(f.scene, "Camera", "Cam", WASP_NULL_OBJECT, &cam) == WASP_OK);
    WASP_REQUIRE(wasp_object_create(f.scene, "MeshObject", "Box", WASP_NULL_OBJECT, &mesh) == WASP_OK);
    WASP_REQUIRE(wasp_object_create(f.scene, "MeshObject", "Hidden", WASP_NULL_OBJECT, &hidden) == WASP_OK);
    WaspValue v{};
    v.type = WASP_VALUE_BOOL;
    v.as.boolean = 0;
    WASP_CHECK(wasp_object_set(f.scene, hidden, "visible", &v) == WASP_OK);

    // MeshObject.color is reflected like every other field.
    v = {};
    v.type = WASP_VALUE_COLOR;
    v.as.vec[0] = 1.f;
    v.as.vec[3] = 1.f;
    WASP_CHECK(wasp_object_set(f.scene, mesh, "color", &v) == WASP_OK);
    WaspValue out{};
    WASP_CHECK(wasp_object_get(f.scene, mesh, "color", &out) == WASP_OK);
    WASP_CHECK(out.type == WASP_VALUE_COLOR && out.as.vec[0] == 1.f && out.as.vec[1] == 0.f);

    // The Null backend accepts surfaces but never presents.
    WaspRenderSurfaceDesc surface{};
    surface.type = WASP_SURFACE_WIN32;
    surface.width = 64;
    surface.height = 64;
    WASP_CHECK(wasp_engine_set_render_surface(f.engine, &surface) == WASP_OK);
    WASP_CHECK(wasp_engine_resize_render_surface(f.engine, 32, 32) == WASP_OK);
    WASP_CHECK(wasp_engine_set_render_surface(f.engine, nullptr) == WASP_OK);
    WASP_CHECK(wasp_engine_set_render_surface(nullptr, &surface) == WASP_ERROR_INVALID_ARGUMENT);

    wasp_engine_tick(f.engine, 1.f / 60.f);
    WaspRenderStats stats{};
    WASP_REQUIRE(wasp_engine_render_stats(f.engine, &stats) == WASP_OK);
    WASP_CHECK(stats.frameIndex == 1);
    WASP_CHECK(stats.cameras == 1);
    WASP_CHECK(stats.visibleMeshes == 1);
    WASP_CHECK(stats.drawCalls == 0);
    WASP_CHECK(stats.presented == 0);
    WASP_CHECK(stats.deviceResets == 0);
    WASP_CHECK(wasp_engine_render_stats(f.engine, nullptr) == WASP_ERROR_INVALID_ARGUMENT);
}
