/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * HelloWaspAndroid - an Android host (NativeActivity + android_native_app_glue),
 * in C, on the C ABI only. The engine renders into the activity's
 * ANativeWindow with Vulkan (WASP_SURFACE_ANDROID). The scene is
 * Samples/Common/DemoScene.c. Output goes to logcat (tag "HelloWasp").
 *
 * The demo content is packaged as APK assets (Content/, listed in
 * Content.list by the Gradle build) and copied to the app's internal storage
 * on start: the engine reads content and scripts through the file system.
 * Script plugins (libWaspScript*.so) are found in the app's native library
 * folder, where Android extracts them (the APK uses legacy packaging).
 *
 * Intent extra "frames" (int): render that many frames, log the stats, quit:
 *   adb shell am start -n org.wasp.hellowasp/android.app.NativeActivity --ei frames 120
 */
#include "DemoScene.h"

#include <android/asset_manager.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <jni.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

typedef struct App {
    struct android_app* glue;
    WaspEngine* engine;
    DemoScene demo;
    int sceneReady, hasSurface;
    long maxFrames, frames, presented;
    double last;
    char contentDir[512];
} App;

static double Seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void LogFromEngine(void* userData, WaspLogLevel level, const char* message) {
    (void)userData;
    __android_log_write(level >= WASP_LOG_ERROR ? ANDROID_LOG_ERROR : level >= WASP_LOG_WARNING ? ANDROID_LOG_WARN : ANDROID_LOG_INFO,
                        "Wasp", message);
}

/* Java: getIntent().getIntExtra("frames", 0) and getApplicationInfo().nativeLibraryDir. */
static void QueryJava(ANativeActivity* activity, long* frames, char* libDir, size_t libDirSize) {
    JNIEnv* env = NULL;
    jclass activityClass, infoClass;
    jobject intent, info;
    jstring dir;
    *frames = 0;
    libDir[0] = '\0';
    if ((*activity->vm)->AttachCurrentThread(activity->vm, &env, NULL) != JNI_OK) return;
    activityClass = (*env)->GetObjectClass(env, activity->clazz);
    intent = (*env)->CallObjectMethod(env, activity->clazz,
                                      (*env)->GetMethodID(env, activityClass, "getIntent", "()Landroid/content/Intent;"));
    if (intent) {
        jclass intentClass = (*env)->GetObjectClass(env, intent);
        jstring key = (*env)->NewStringUTF(env, "frames");
        *frames = (*env)->CallIntMethod(env, intent, (*env)->GetMethodID(env, intentClass, "getIntExtra", "(Ljava/lang/String;I)I"),
                                        key, 0);
    }
    info = (*env)->CallObjectMethod(env, activity->clazz,
                                    (*env)->GetMethodID(env, activityClass, "getApplicationInfo",
                                                        "()Landroid/content/pm/ApplicationInfo;"));
    infoClass = (*env)->GetObjectClass(env, info);
    dir = (jstring)(*env)->GetObjectField(env, info, (*env)->GetFieldID(env, infoClass, "nativeLibraryDir", "Ljava/lang/String;"));
    if (dir) {
        const char* utf = (*env)->GetStringUTFChars(env, dir, NULL);
        snprintf(libDir, libDirSize, "%s", utf);
        (*env)->ReleaseStringUTFChars(env, dir, utf);
    }
    (*activity->vm)->DetachCurrentThread(activity->vm);
}

static void MakeParents(char* path) {
    char* p;
    for (p = path + 1; *p; ++p) {
        if (*p != '/') continue;
        *p = '\0';
        if (mkdir(path, 0700) != 0 && errno != EEXIST) DemoLog(1, "mkdir %s: %s\n", path, strerror(errno));
        *p = '/';
    }
}

/* Copies the assets listed in Content.list (one path per line, relative to
 * the assets root) to <internal data>/. Returns 0 on success. */
static int ExtractContent(ANativeActivity* activity, const char* destination) {
    AAsset* list = AAssetManager_open(activity->assetManager, "Content.list", AASSET_MODE_BUFFER);
    const char* text;
    size_t size, start = 0, i;
    int failures = 0;
    if (!list) {
        DemoLog(1, "Content.list is missing from the APK assets\n");
        return 1;
    }
    text = (const char*)AAsset_getBuffer(list);
    size = (size_t)AAsset_getLength(list);
    for (i = 0; i <= size; ++i) {
        char name[512], target[1024];
        AAsset* asset;
        FILE* out;
        size_t length;
        if (i < size && text[i] != '\n') continue;
        length = i - start;
        if (length > 0 && text[start + length - 1] == '\r') --length;
        if (length == 0 || length >= sizeof(name)) {
            start = i + 1;
            continue;
        }
        memcpy(name, text + start, length);
        name[length] = '\0';
        start = i + 1;
        snprintf(target, sizeof(target), "%s/%s", destination, name);
        MakeParents(target);
        asset = AAssetManager_open(activity->assetManager, name, AASSET_MODE_STREAMING);
        out = asset ? fopen(target, "wb") : NULL;
        if (!asset || !out) {
            DemoLog(1, "cannot extract %s\n", name);
            ++failures;
        } else {
            char buffer[16384];
            int n;
            while ((n = AAsset_read(asset, buffer, sizeof(buffer))) > 0) fwrite(buffer, 1, (size_t)n, out);
        }
        if (out) fclose(out);
        if (asset) AAsset_close(asset);
    }
    AAsset_close(list);
    return failures;
}

static void AttachWindow(App* app) {
    WaspRenderSurfaceDesc surface;
    memset(&surface, 0, sizeof(surface));
    surface.type = WASP_SURFACE_ANDROID;
    surface.window = app->glue->window;
    surface.width = (uint32_t)ANativeWindow_getWidth(app->glue->window);
    surface.height = (uint32_t)ANativeWindow_getHeight(app->glue->window);
    surface.vsync = 1;
    if (wasp_engine_set_render_surface(app->engine, &surface) != WASP_OK) {
        DemoLog(1, "set surface failed: %s\n", wasp_last_error());
        return;
    }
    app->hasSurface = 1;
    if (!app->sceneReady) {
        if (DemoSceneCreate(app->engine, app->contentDir, &app->demo) != 0) {
            ANativeActivity_finish(app->glue->activity);
            return;
        }
        app->sceneReady = 1;
        app->last = Seconds();
    }
}

static void HandleCommand(struct android_app* glue, int32_t command) {
    App* app = (App*)glue->userData;
    switch (command) {
    case APP_CMD_INIT_WINDOW:
        if (glue->window) AttachWindow(app);
        break;
    case APP_CMD_TERM_WINDOW: /* the window goes away (app in background) */
        wasp_engine_set_render_surface(app->engine, NULL);
        app->hasSurface = 0;
        break;
    case APP_CMD_WINDOW_RESIZED:
    case APP_CMD_CONFIG_CHANGED:
        if (app->hasSurface && glue->window)
            wasp_engine_resize_render_surface(app->engine, (uint32_t)ANativeWindow_getWidth(glue->window),
                                              (uint32_t)ANativeWindow_getHeight(glue->window));
        break;
    default:
        break;
    }
}

void android_main(struct android_app* glue) {
    App app;
    WaspEngineDesc desc;
    char libDir[512];
    memset(&app, 0, sizeof(app));
    app.glue = glue;
    glue->userData = &app;
    glue->onAppCmd = HandleCommand;

    QueryJava(glue->activity, &app.maxFrames, libDir, sizeof(libDir));
    snprintf(app.contentDir, sizeof(app.contentDir), "%s/Content", glue->activity->internalDataPath);
    if (ExtractContent(glue->activity, glue->activity->internalDataPath) != 0) DemoLog(1, "content extraction had errors\n");

    /* TheForge reads its data (shaders, GPU config) from the APK through the activity. */
    wasp_android_set_activity(glue->activity);
    memset(&desc, 0, sizeof(desc));
    desc.apiVersion = WASP_API_VERSION;
    desc.appName = "HelloWaspAndroid";
    desc.pluginDirectory = libDir;
    desc.renderBackend = WASP_RENDER_BACKEND_THEFORGE;
    desc.logCallback = LogFromEngine;
    if (wasp_engine_create(&desc, &app.engine) != WASP_OK) {
        DemoLog(1, "engine creation failed: %s\n", wasp_last_error());
        ANativeActivity_finish(glue->activity);
        return;
    }
    DemoLog(0, "Wasp3D %s, renderer: %s, plugins: %s\n", wasp_version_string(), wasp_engine_renderer_name(app.engine), libDir);

    while (!glue->destroyRequested) {
        int events;
        struct android_poll_source* source;
        /* Block while there is nothing to draw; poll while rendering. */
        while (ALooper_pollOnce(app.hasSurface ? 0 : -1, NULL, &events, (void**)&source) >= 0) {
            if (source) source->process(glue, source);
            if (glue->destroyRequested) break;
        }
        if (glue->destroyRequested) break;
        if (app.hasSurface && app.sceneReady) {
            const double now = Seconds();
            app.presented += DemoSceneFrame(&app.demo, (float)(now - app.last));
            app.last = now;
            ++app.frames;
            if (app.maxFrames > 0 && app.frames == app.maxFrames) {
                DemoPrintStats(app.engine, app.frames, app.presented);
                ANativeActivity_finish(glue->activity);
            }
        }
    }
    if (app.maxFrames == 0) DemoPrintStats(app.engine, app.frames, app.presented);
    wasp_engine_destroy(app.engine);
}
