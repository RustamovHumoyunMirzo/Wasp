/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * HelloWaspWindow - a windowed host, in C, on the C ABI only.
 * The host owns the window and the loop; the engine renders into the surface
 * it is given (wasp_engine_set_render_surface). Windows / Direct3D 12 for now.
 *
 *   HelloWaspWindow.exe              run until the window is closed
 *   HelloWaspWindow.exe --frames 120 render 120 frames, print stats, exit
 *                                    (exit code 0 only if every frame presented)
 */
#include <wasp/wasp.h>
#include <wasp/wasp_platform.h>
#include <wasp/wasp_script.h>

#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

WASP_D3D12_AGILITY_SDK_EXPORTS()

static WaspEngine* g_engine = NULL;
static int g_running = 1;

static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_SIZE:
        if (g_engine) wasp_engine_resize_render_surface(g_engine, LOWORD(lParam), HIWORD(lParam));
        return 0;
    case WM_CLOSE:
        g_running = 0;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wParam, lParam);
    }
}

static void SetVec(WaspScene* scene, WaspObjectId object, const char* field, WaspValueType type, float x, float y,
                   float z, float w) {
    WaspValue value;
    memset(&value, 0, sizeof(value));
    value.type = type;
    value.as.vec[0] = x;
    value.as.vec[1] = y;
    value.as.vec[2] = z;
    value.as.vec[3] = w;
    if (wasp_object_set(scene, object, field, &value) != WASP_OK) fprintf(stderr, "set %s: %s\n", field, wasp_last_error());
}

static void SetString(WaspScene* scene, WaspObjectId object, const char* field, const char* text) {
    WaspValue value;
    memset(&value, 0, sizeof(value));
    value.type = WASP_VALUE_STRING;
    value.as.string.data = text;
    value.as.string.length = strlen(text);
    if (wasp_object_set(scene, object, field, &value) != WASP_OK) fprintf(stderr, "set %s: %s\n", field, wasp_last_error());
}

static WaspObjectId AddMesh(WaspScene* scene, const char* name, const char* mesh, WaspObjectId parent, float x, float y,
                            float z, float r, float g, float b) {
    WaspObjectId object = WASP_NULL_OBJECT;
    if (wasp_object_create(scene, "MeshObject", name, parent, &object) != WASP_OK) {
        fprintf(stderr, "create %s: %s\n", name, wasp_last_error());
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

int main(int argc, char** argv) {
    const int width = 1280, height = 720;
    long maxFrames = 0; /* 0 = until closed */
    long frame = 0, presented = 0;
    WaspEngineDesc desc;
    WaspRenderSurfaceDesc surface;
    WaspRenderStats stats;
    WaspScene* scene = NULL;
    WaspObjectId camera = WASP_NULL_OBJECT, ground, cubeA, cubeB, orbit, moon, pyramid, gem, glass;
    WNDCLASSA wc;
    HWND hwnd;
    RECT rect = {0, 0, 1280, 720};
    LARGE_INTEGER frequency, last, now;
    float time = 0.f;
    int i;

    for (i = 1; i < argc; ++i)
        if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) maxFrames = strtol(argv[++i], NULL, 10);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "WaspWindow";
    RegisterClassA(&wc);
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
    hwnd = CreateWindowA(wc.lpszClassName, "Hello Wasp", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                         rect.right - rect.left, rect.bottom - rect.top, NULL, NULL, wc.hInstance, NULL);
    if (!hwnd) return 1;

    memset(&desc, 0, sizeof(desc));
    desc.apiVersion = WASP_API_VERSION;
    desc.appName = "HelloWaspWindow";
    desc.pluginDirectory = ".";
    desc.renderBackend = WASP_RENDER_BACKEND_THEFORGE;
    if (wasp_engine_create(&desc, &g_engine) != WASP_OK) {
        fprintf(stderr, "engine creation failed: %s\n", wasp_last_error());
        return 1;
    }
    printf("Wasp3D %s, renderer: %s\n", wasp_version_string(), wasp_engine_renderer_name(g_engine));

    memset(&surface, 0, sizeof(surface));
    surface.type = WASP_SURFACE_WIN32;
    surface.window = hwnd;
    surface.width = (uint32_t)width;
    surface.height = (uint32_t)height;
    surface.vsync = 1;
    if (wasp_engine_set_render_surface(g_engine, &surface) != WASP_OK) {
        fprintf(stderr, "set surface failed: %s\n", wasp_last_error());
        wasp_engine_destroy(g_engine);
        return 1;
    }
    ShowWindow(hwnd, SW_SHOW);

    /* Scene: strict types only. Meshes are MeshObjects, the camera is a Camera. */
    wasp_scene_create(g_engine, "Main", &scene);
    wasp_object_create(scene, "Camera", "MainCamera", WASP_NULL_OBJECT, &camera);
    SetVec(scene, camera, "position", WASP_VALUE_VEC3, 0.f, 2.5f, 7.f, 0.f);
    SetVec(scene, camera, "rotation", WASP_VALUE_QUAT, sinf(-0.17f), 0.f, 0.f, cosf(-0.17f)); /* ~20 deg down */
    SetVec(scene, camera, "clearColor", WASP_VALUE_COLOR, 0.05f, 0.06f, 0.09f, 1.f);

    ground = AddMesh(scene, "Ground", "builtin:plane", WASP_NULL_OBJECT, 0.f, -0.5f, 0.f, 0.35f, 0.38f, 0.42f);
    SetVec(scene, ground, "scale", WASP_VALUE_VEC3, 12.f, 1.f, 12.f, 0.f);
    cubeA = AddMesh(scene, "CubeA", "builtin:cube", WASP_NULL_OBJECT, -1.8f, 0.f, 0.f, 0.95f, 0.65f, 0.1f);
    cubeB = AddMesh(scene, "CubeB", "builtin:cube", WASP_NULL_OBJECT, 1.8f, 0.f, 0.f, 0.2f, 0.6f, 0.95f);
    orbit = AddMesh(scene, "Planet", "builtin:sphere", WASP_NULL_OBJECT, 0.f, 0.6f, -1.5f, 0.3f, 0.85f, 0.4f);
    SetVec(scene, orbit, "scale", WASP_VALUE_VEC3, 1.6f, 1.6f, 1.6f, 0.f);
    /* Any object may parent any other: the moon follows the planet's transform. */
    moon = AddMesh(scene, "Moon", "builtin:sphere", orbit, 0.9f, 0.f, 0.f, 0.9f, 0.9f, 0.95f);
    SetVec(scene, moon, "scale", WASP_VALUE_VEC3, 0.25f, 0.25f, 0.25f, 0.f);

    /* An asset mesh: Content/Meshes/pyramid.obj, copied next to the executable. */
    if (wasp_resources_set_content_directory(g_engine, "Content") != WASP_OK ||
        wasp_resources_mesh_info(g_engine, "Meshes/pyramid.obj", NULL, NULL) != WASP_OK) {
        fprintf(stderr, "pyramid.obj not loaded: %s\n", wasp_last_error());
        wasp_engine_destroy(g_engine);
        return 1;
    }
    pyramid = AddMesh(scene, "Pyramid", "Meshes/pyramid.obj", WASP_NULL_OBJECT, 0.f, -0.5f, 1.8f, 1.f, 1.f, 1.f);
    /* Materials (.wmat) pick a texture: a TGA file, or a built-in one. They load in
     * the background; until then objects draw untextured. */
    SetString(scene, pyramid, "material", "Materials/pyramid.wmat");
    SetString(scene, ground, "material", "Materials/ground.wmat");
    /* The pyramid turns and bobs by a Lua script (WaspScriptLua, loaded from the
     * plugin folder). Without the plugin it stands still. */
    if (wasp_script_load_file(g_engine, "Content/Scripts/Bobber.lua") != WASP_OK ||
        wasp_object_add_behavior(scene, pyramid, wasp_behavior_find(g_engine, "Bobber")) != WASP_OK)
        fprintf(stderr, "Lua script not running: %s\n", wasp_last_error());
    /* PBR materials: CubeB is metal; a translucent glass ball sits in front. */
    SetString(scene, cubeB, "material", "Materials/metal.wmat");
    glass = AddMesh(scene, "Glass", "builtin:sphere", WASP_NULL_OBJECT, 1.1f, 0.f, 1.6f, 1.f, 1.f, 1.f);
    SetString(scene, glass, "material", "Materials/glass.wmat");
    /* A glTF 2.0 file placed as a prefab: its node hierarchy, mesh and material
     * (color factor plus an embedded PNG texture). Flat-shaded: it has no normals. */
    if (wasp_prefab_instantiate(scene, "Meshes/gem.gltf", WASP_NULL_OBJECT, &gem) != WASP_OK) {
        fprintf(stderr, "gem prefab: %s\n", wasp_last_error());
        gem = WASP_NULL_OBJECT;
    }
    SetVec(scene, gem, "position", WASP_VALUE_VEC3, -1.8f, 1.25f, 0.f, 0.f);

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&last);
    while (g_running && (maxFrames == 0 || frame < maxFrames)) {
        MSG msg;
        float dt;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) g_running = 0;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!g_running) break;

        QueryPerformanceCounter(&now);
        dt = (float)(now.QuadPart - last.QuadPart) / (float)frequency.QuadPart;
        last = now;
        time += dt;
        SetYaw(scene, cubeA, time);
        SetYaw(scene, cubeB, -time * 0.7f);
        SetYaw(scene, orbit, time * 0.5f);
        SetYaw(scene, gem, time * 1.5f);

        wasp_engine_tick(g_engine, dt);
        if (wasp_engine_render_stats(g_engine, &stats) == WASP_OK && stats.presented) ++presented;
        ++frame;
    }

    wasp_engine_render_stats(g_engine, &stats);
    printf("frames: %ld, presented: %ld, last frame: %u camera(s), %u mesh(es), %u draw call(s), device resets: %u\n",
           frame, presented, stats.cameras, stats.visibleMeshes, stats.drawCalls, stats.deviceResets);
    wasp_engine_destroy(g_engine);
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
    return (frame > 0 && presented == frame) ? 0 : 2;
}
