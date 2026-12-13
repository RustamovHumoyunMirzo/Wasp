/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * The demo scene every windowed sample host shows (Win32, X11, Cocoa, UIKit,
 * Android). C, on the C ABI only. A host creates the engine and the surface,
 * then calls DemoSceneCreate once and DemoSceneUpdate every frame.
 */
#ifndef WASP_SAMPLES_DEMO_SCENE_H
#define WASP_SAMPLES_DEMO_SCENE_H

#include <wasp/wasp.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct DemoScene {
    WaspEngine* engine;
    WaspScene* scene;
    WaspObjectId camera, ground, cubeA, cubeB, planet, moon, pyramid, gem, glass;
    float time;
} DemoScene;

/* Builds the scene. contentDir holds Samples/Common/Content (meshes, materials,
 * textures, scripts). Returns 0 on success; problems are printed to stderr. A
 * missing Lua plugin is not an error (the pyramid then stands still). */
int DemoSceneCreate(WaspEngine* engine, const char* contentDir, DemoScene* out);

/* Animates the scene and ticks the engine (which renders a frame). */
void DemoSceneUpdate(DemoScene* demo, float deltaSeconds);

/* Ticks with dt and returns 1 if the frame was presented. Prints the totals
 * with DemoPrintStats. */
int DemoSceneFrame(DemoScene* demo, float deltaSeconds);
void DemoPrintStats(WaspEngine* engine, long frames, long presented);

/* printf to stdout (or stderr), or to logcat on Android. */
void DemoLog(int isError, const char* format, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

/* Parses "--frames N" (0 when absent: run until the window closes). */
long DemoParseFrames(int argc, char** argv);

#ifdef __cplusplus
}
#endif

#endif
