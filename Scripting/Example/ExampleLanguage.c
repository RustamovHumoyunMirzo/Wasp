/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * WaspScriptExample - reference scripting-language plugin, written in plain C
 * against the stable C ABI only.
 *
 * The "language" is a one-line-per-behavior file format (.wex):
 *
 *     # comment
 *     spinner <BehaviorName> <radiansPerSecond>
 *
 * Each line registers a behavior that spins its host around +Y. It shows the
 * three things every real language plugin does:
 *   1. export wasp_script_plugin_entry and describe the language;
 *   2. register behaviors (with properties) through wasp_behavior_register;
 *   3. touch engine objects ONLY through reflection (wasp_object_get/set/call),
 *      so it keeps working when engine types change.
 */
#include <wasp/wasp_script.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SPINNER_TYPES 64

typedef struct SpinnerType {
    char name[64];
    double defaultSpeed;
} SpinnerType;

typedef struct Spinner {
    double speed; /* radians per second */
    double angle;
} Spinner;

static SpinnerType g_types[MAX_SPINNER_TYPES];
static unsigned g_typeCount = 0;

/* ---- behavior callbacks --------------------------------------------------- */

static void* SpinnerCreate(void* userData, WaspScene* scene, WaspObjectId owner) {
    const SpinnerType* type = (const SpinnerType*)userData;
    Spinner* s = (Spinner*)calloc(1, sizeof(Spinner));
    (void)scene;
    (void)owner;
    if (s) s->speed = type->defaultSpeed;
    return s;
}

static void SpinnerDestroy(void* userData, void* instance) {
    (void)userData;
    free(instance);
}

static void SpinnerUpdate(void* userData, void* instance, WaspScene* scene, WaspObjectId owner, float dt) {
    Spinner* s = (Spinner*)instance;
    WaspValue rotation;
    float half;
    (void)userData;
    s->angle += s->speed * (double)dt;
    half = (float)(s->angle * 0.5);
    rotation.type = WASP_VALUE_QUAT;
    rotation.as.vec[0] = 0.f;
    rotation.as.vec[1] = sinf(half);
    rotation.as.vec[2] = 0.f;
    rotation.as.vec[3] = cosf(half);
    wasp_object_set(scene, owner, "rotation", &rotation);
}

static WaspResult SpeedGet(void* propertyUserData, const void* instance, WaspValue* out) {
    (void)propertyUserData;
    out->type = WASP_VALUE_FLOAT;
    out->as.number = ((const Spinner*)instance)->speed;
    return WASP_OK;
}

static WaspResult SpeedSet(void* propertyUserData, void* instance, const WaspValue* value) {
    (void)propertyUserData;
    if (value->type == WASP_VALUE_FLOAT) ((Spinner*)instance)->speed = value->as.number;
    else if (value->type == WASP_VALUE_INT) ((Spinner*)instance)->speed = (double)value->as.integer;
    else return WASP_ERROR_TYPE_MISMATCH;
    return WASP_OK;
}

static const WaspPropertyDesc g_spinnerProperties[] = {
    {"speed", WASP_VALUE_FLOAT, 0u, "Rotation speed in radians per second", NULL, SpeedGet, SpeedSet},
};

static WaspResult RegisterSpinner(WaspEngine* engine, const char* name, double speed) {
    WaspBehaviorDesc desc;
    SpinnerType* type;
    if (g_typeCount >= MAX_SPINNER_TYPES) return WASP_ERROR_OUT_OF_MEMORY;
    type = &g_types[g_typeCount];
    snprintf(type->name, sizeof(type->name), "%s", name);
    type->defaultSpeed = speed;

    memset(&desc, 0, sizeof(desc));
    desc.name = type->name;
    desc.language = "Example";
    desc.requiredCaps = WASP_CAP_TRANSFORM; /* any spatial object */
    desc.properties = g_spinnerProperties;
    desc.propertyCount = 1;
    desc.userData = type;
    desc.create = SpinnerCreate;
    desc.destroy = SpinnerDestroy;
    desc.onUpdate = SpinnerUpdate;

    {
        const WaspResult r = wasp_behavior_register(engine, &desc, NULL);
        if (r == WASP_OK) ++g_typeCount;
        return r;
    }
}

/* ---- language callbacks --------------------------------------------------- */

static WaspResult ExampleInitialize(void* userData, WaspEngine* engine) {
    (void)userData;
    g_typeCount = 0;
    return RegisterSpinner(engine, "ExampleSpinner", 1.0);
}

static void ExampleShutdown(void* userData, WaspEngine* engine) {
    (void)userData;
    (void)engine;
    g_typeCount = 0;
}

static WaspResult ExampleLoadFile(void* userData, WaspEngine* engine, const char* path) {
    char line[256];
    FILE* file = fopen(path, "r");
    WaspResult result = WASP_OK;
    (void)userData;
    if (!file) return WASP_ERROR_NOT_FOUND;
    while (result == WASP_OK && fgets(line, sizeof(line), file)) {
        char name[64];
        double speed;
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        if (sscanf(line, "spinner %63s %lf", name, &speed) == 2) result = RegisterSpinner(engine, name, speed);
        else result = WASP_ERROR_INVALID_ARGUMENT;
    }
    fclose(file);
    return result;
}

static const char* const g_extensions[] = {".wex"};

static const WaspScriptLanguageDesc g_language = {
    WASP_API_VERSION, "Example", g_extensions, 1u, NULL, ExampleInitialize, ExampleShutdown, ExampleLoadFile, NULL,
};

WASP_SCRIPT_PLUGIN_ENTRY(Example) {
    return hostApiVersion == WASP_API_VERSION ? &g_language : NULL;
}
