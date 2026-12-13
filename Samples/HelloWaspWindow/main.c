/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * HelloWaspWindow - a Win32 host, in C, on the C ABI only.
 * The host owns the window and the loop; the engine renders into the surface
 * it is given (wasp_engine_set_render_surface). Direct3D 12 or Vulkan.
 * The scene is Samples/Common/DemoScene.c, shared by every windowed host.
 *
 *   HelloWaspWindow.exe              run until the window is closed
 *   HelloWaspWindow.exe --frames 120 render 120 frames, print stats, exit
 *                                    (exit code 0 only if every frame presented)
 */
#include "DemoScene.h"

#include <wasp/wasp_platform.h>

#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <stdio.h>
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

int main(int argc, char** argv) {
    const int width = 1280, height = 720;
    const long maxFrames = DemoParseFrames(argc, argv); /* 0 = until closed */
    long frame = 0, presented = 0;
    WaspEngineDesc desc;
    WaspRenderSurfaceDesc surface;
    DemoScene demo;
    WNDCLASSA wc;
    HWND hwnd;
    RECT rect = {0, 0, 1280, 720};
    LARGE_INTEGER frequency, last, now;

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

    if (DemoSceneCreate(g_engine, "Content", &demo) != 0) {
        wasp_engine_destroy(g_engine);
        return 1;
    }

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&last);
    while (g_running && (maxFrames == 0 || frame < maxFrames)) {
        MSG msg;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) g_running = 0;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!g_running) break;
        QueryPerformanceCounter(&now);
        presented += DemoSceneFrame(&demo, (float)(now.QuadPart - last.QuadPart) / (float)frequency.QuadPart);
        last = now;
        ++frame;
    }

    DemoPrintStats(g_engine, frame, presented);
    wasp_engine_destroy(g_engine);
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
    return (frame > 0 && presented == frame) ? 0 : 2;
}
