/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * HelloWaspX11 - a Linux host (X11 / Xlib), in C, on the C ABI only. The host
 * owns the window and the loop; the engine renders into it with Vulkan
 * (WASP_SURFACE_XLIB). The scene is Samples/Common/DemoScene.c.
 *
 *   HelloWaspX11              run until the window is closed
 *   HelloWaspX11 --frames 120 render 120 frames, print stats, exit
 *                             (exit code 0 only if every frame presented)
 */
#define _POSIX_C_SOURCE 199309L
#include "DemoScene.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static double Seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(int argc, char** argv) {
    const unsigned width = 1280, height = 720;
    const long maxFrames = DemoParseFrames(argc, argv); /* 0 = until closed */
    long frame = 0, presented = 0;
    int running = 1;
    Display* display;
    Window window;
    Atom deleteWindow;
    WaspEngine* engine = NULL;
    WaspEngineDesc desc;
    WaspRenderSurfaceDesc surface;
    DemoScene demo;
    double last;

    display = XOpenDisplay(NULL);
    if (!display) {
        fprintf(stderr, "cannot open the X display (is DISPLAY set?)\n");
        return 1;
    }
    window = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, width, height, 0, 0, 0);
    XStoreName(display, window, "Hello Wasp");
    XSelectInput(display, window, StructureNotifyMask | KeyPressMask);
    deleteWindow = XInternAtom(display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(display, window, &deleteWindow, 1);
    XMapWindow(display, window);
    XFlush(display);

    memset(&desc, 0, sizeof(desc));
    desc.apiVersion = WASP_API_VERSION;
    desc.appName = "HelloWaspX11";
    desc.pluginDirectory = ".";
    desc.renderBackend = WASP_RENDER_BACKEND_THEFORGE;
    if (wasp_engine_create(&desc, &engine) != WASP_OK) {
        fprintf(stderr, "engine creation failed: %s\n", wasp_last_error());
        return 1;
    }
    printf("Wasp3D %s, renderer: %s\n", wasp_version_string(), wasp_engine_renderer_name(engine));

    memset(&surface, 0, sizeof(surface));
    surface.type = WASP_SURFACE_XLIB;
    surface.display = display;
    surface.window = (void*)(uintptr_t)window;
    surface.width = width;
    surface.height = height;
    surface.vsync = 1;
    if (wasp_engine_set_render_surface(engine, &surface) != WASP_OK) {
        fprintf(stderr, "set surface failed: %s\n", wasp_last_error());
        wasp_engine_destroy(engine);
        return 1;
    }
    if (DemoSceneCreate(engine, "Content", &demo) != 0) {
        wasp_engine_destroy(engine);
        return 1;
    }

    last = Seconds();
    while (running && (maxFrames == 0 || frame < maxFrames)) {
        double now;
        while (XPending(display)) {
            XEvent event;
            XNextEvent(display, &event);
            if (event.type == ClientMessage && (Atom)event.xclient.data.l[0] == deleteWindow) running = 0;
            if (event.type == ConfigureNotify)
                wasp_engine_resize_render_surface(engine, (uint32_t)event.xconfigure.width, (uint32_t)event.xconfigure.height);
        }
        if (!running) break;
        now = Seconds();
        presented += DemoSceneFrame(&demo, (float)(now - last));
        last = now;
        ++frame;
    }

    DemoPrintStats(engine, frame, presented);
    wasp_engine_destroy(engine);
    XDestroyWindow(display, window);
    XCloseDisplay(display);
    return (frame > 0 && presented == frame) ? 0 : 2;
}
