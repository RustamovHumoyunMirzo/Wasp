/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
#include "DemoScene.h"

#include <wasp/wasp_script.h>

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__ANDROID__)
#    include <android/log.h>
#endif

void DemoLog(int isError, const char* format, ...) {
    va_list args;
    va_start(args, format);
#if defined(__ANDROID__) /* no console: logcat, tag "HelloWasp" */
    __android_log_vprint(isError ? ANDROID_LOG_ERROR : ANDROID_LOG_INFO, "HelloWasp", format, args);
#else
    vfprintf(isError ? stderr : stdout, format, args);
    fflush(isError ? stderr : stdout);
#endif
    va_end(args);
}

#if defined(WASP_STATIC_PLUGINS)
/* Static builds (iOS) link the Lua plugin; the host registers it. */
WASP_SCRIPT_PLUGIN_ENTRY(Lua);
#endif

static void SetVec(WaspScene* scene, WaspObjectId object, const char* field, WaspValueType type, float x, float y,
                   float z, float w) {
    WaspValue value;
    if (object == WASP_NULL_OBJECT) return;
    memset(&value, 0, sizeof(value));
    value.type = type;
    value.as.vec[0] = x;
    value.as.vec[1] = y;
    value.as.vec[2] = z;
    value.as.vec[3] = w;
    if (wasp_object_set(scene, object, field, &value) != WASP_OK) DemoLog(1, "set %s: %s\n", field, wasp_last_error());
}

static void SetString(WaspScene* scene, WaspObjectId object, const char* field, const char* text) {
    WaspValue value;
    if (object == WASP_NULL_OBJECT) return;
    memset(&value, 0, sizeof(value));
    value.type = WASP_VALUE_STRING;
    value.as.string.data = text;
    value.as.string.length = strlen(text);
    if (wasp_object_set(scene, object, field, &value) != WASP_OK) DemoLog(1, "set %s: %s\n", field, wasp_last_error());
}

static WaspObjectId AddMesh(WaspScene* scene, const char* name, const char* mesh, WaspObjectId parent, float x, float y,
                            float z, float r, float g, float b) {
    WaspObjectId object = WASP_NULL_OBJECT;
    if (wasp_object_create(scene, "MeshObject", name, parent, &object) != WASP_OK) {
        DemoLog(1, "create %s: %s\n", name, wasp_last_error());
        return WASP_NULL_OBJECT;
    }
    SetString(scene, object, "mesh", mesh);
    SetVec(scene, object, "position", WASP_VALUE_VEC3, x, y, z, 0.f);
    SetVec(scene, object, "color", WASP_VALUE_COLOR, r, g, b, 1.f);
    return object;
}

/* Rotation about Y as a quaternion (x, y, z, w). */
static void SetYaw(WaspScene* scene, WaspObjectId object, float radians) {
    SetVec(scene, object, "rotation", WASP_VALUE_QUAT, 0.f, sinf(radians * 0.5f), 0.f, cosf(radians * 0.5f));
}

int DemoSceneCreate(WaspEngine* engine, const char* contentDir, DemoScene* out) {
    WaspScene* scene = NULL;
    char script[1024];
    memset(out, 0, sizeof(*out));
    out->engine = engine;
#if defined(WASP_STATIC_PLUGINS)
    if (wasp_script_register_language(engine, wasp_script_plugin_entry_Lua(WASP_API_VERSION)) != WASP_OK)
        DemoLog(1, "Lua: %s\n", wasp_last_error());
#endif
    if (wasp_scene_create(engine, "Main", &scene) != WASP_OK) {
        DemoLog(1, "scene: %s\n", wasp_last_error());
        return 1;
    }
    out->scene = scene;

    /* Strict types only: meshes are MeshObjects, the camera is a Camera. */
    wasp_object_create(scene, "Camera", "MainCamera", WASP_NULL_OBJECT, &out->camera);
    SetVec(scene, out->camera, "position", WASP_VALUE_VEC3, 0.f, 2.5f, 7.f, 0.f);
    SetVec(scene, out->camera, "rotation", WASP_VALUE_QUAT, sinf(-0.17f), 0.f, 0.f, cosf(-0.17f)); /* ~20 deg down */
    SetVec(scene, out->camera, "clearColor", WASP_VALUE_COLOR, 0.05f, 0.06f, 0.09f, 1.f);

    out->ground = AddMesh(scene, "Ground", "builtin:plane", WASP_NULL_OBJECT, 0.f, -0.5f, 0.f, 0.35f, 0.38f, 0.42f);
    SetVec(scene, out->ground, "scale", WASP_VALUE_VEC3, 12.f, 1.f, 12.f, 0.f);
    out->cubeA = AddMesh(scene, "CubeA", "builtin:cube", WASP_NULL_OBJECT, -1.8f, 0.f, 0.f, 0.95f, 0.65f, 0.1f);
    out->cubeB = AddMesh(scene, "CubeB", "builtin:cube", WASP_NULL_OBJECT, 1.8f, 0.f, 0.f, 0.2f, 0.6f, 0.95f);
    out->planet = AddMesh(scene, "Planet", "builtin:sphere", WASP_NULL_OBJECT, 0.f, 0.6f, -1.5f, 0.3f, 0.85f, 0.4f);
    SetVec(scene, out->planet, "scale", WASP_VALUE_VEC3, 1.6f, 1.6f, 1.6f, 0.f);
    /* Any object may parent any other: the moon follows the planet's transform. */
    out->moon = AddMesh(scene, "Moon", "builtin:sphere", out->planet, 0.9f, 0.f, 0.f, 0.9f, 0.9f, 0.95f);
    SetVec(scene, out->moon, "scale", WASP_VALUE_VEC3, 0.25f, 0.25f, 0.25f, 0.f);

    /* Assets come from the content directory. */
    if (wasp_resources_set_content_directory(engine, contentDir) != WASP_OK ||
        wasp_resources_mesh_info(engine, "Meshes/pyramid.obj", NULL, NULL) != WASP_OK) {
        DemoLog(1, "content not found in '%s': %s\n", contentDir, wasp_last_error());
        return 1;
    }
    out->pyramid = AddMesh(scene, "Pyramid", "Meshes/pyramid.obj", WASP_NULL_OBJECT, 0.f, -0.5f, 1.8f, 1.f, 1.f, 1.f);
    /* Materials load in the background; until then objects draw untextured. */
    SetString(scene, out->pyramid, "material", "Materials/pyramid.wmat");
    SetString(scene, out->ground, "material", "Materials/ground.wmat");
    /* The pyramid turns and bobs by a Lua script (WaspScriptLua). Without the
     * plugin it stands still. */
    snprintf(script, sizeof(script), "%s/Scripts/Bobber.lua", contentDir);
    if (wasp_script_load_file(engine, script) != WASP_OK ||
        wasp_object_add_behavior(scene, out->pyramid, wasp_behavior_find(engine, "Bobber")) != WASP_OK)
        DemoLog(1, "Lua script not running: %s\n", wasp_last_error());
    /* PBR materials: CubeB is metal; a translucent glass ball sits in front. */
    SetString(scene, out->cubeB, "material", "Materials/metal.wmat");
    out->glass = AddMesh(scene, "Glass", "builtin:sphere", WASP_NULL_OBJECT, 1.1f, 0.f, 1.6f, 1.f, 1.f, 1.f);
    SetString(scene, out->glass, "material", "Materials/glass.wmat");
    /* A glTF 2.0 file placed as a prefab (embedded PNG texture, flat-shaded). */
    if (wasp_prefab_instantiate(scene, "Meshes/gem.gltf", WASP_NULL_OBJECT, &out->gem) != WASP_OK) {
        DemoLog(1, "gem prefab: %s\n", wasp_last_error());
        out->gem = WASP_NULL_OBJECT;
    }
    SetVec(scene, out->gem, "position", WASP_VALUE_VEC3, -1.8f, 1.25f, 0.f, 0.f);
    return 0;
}

void DemoSceneUpdate(DemoScene* demo, float deltaSeconds) {
    demo->time += deltaSeconds;
    SetYaw(demo->scene, demo->cubeA, demo->time);
    SetYaw(demo->scene, demo->cubeB, -demo->time * 0.7f);
    SetYaw(demo->scene, demo->planet, demo->time * 0.5f);
    SetYaw(demo->scene, demo->gem, demo->time * 1.5f);
    wasp_engine_tick(demo->engine, deltaSeconds);
}

int DemoSceneFrame(DemoScene* demo, float deltaSeconds) {
    WaspRenderStats stats;
    DemoSceneUpdate(demo, deltaSeconds);
    return wasp_engine_render_stats(demo->engine, &stats) == WASP_OK && stats.presented;
}

void DemoPrintStats(WaspEngine* engine, long frames, long presented) {
    WaspRenderStats stats;
    memset(&stats, 0, sizeof(stats));
    wasp_engine_render_stats(engine, &stats);
    DemoLog(0, "frames: %ld, presented: %ld, last frame: %u camera(s), %u mesh(es), %u draw call(s), device resets: %u\n",
            frames, presented, stats.cameras, stats.visibleMeshes, stats.drawCalls, stats.deviceResets);
}

long DemoParseFrames(int argc, char** argv) {
    int i;
    for (i = 1; i < argc; ++i)
        if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) return strtol(argv[i + 1], NULL, 10);
    return 0;
}
