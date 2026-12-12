/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * HelloWasp - a host that loads Wasp3D through the C ABI only.
 * Prints every reflected type (what an editor inspector or script binder sees),
 * builds a tiny scene and runs a few frames.
 */
#include <wasp/wasp.h>
#include <wasp/wasp_script.h>

#include <stdio.h>
#include <stdlib.h>

static const char* ValueTypeName(WaspValueType t) {
    static const char* names[] = {"none", "bool", "int", "float", "vec2", "vec3", "vec4", "quat", "color", "string", "object"};
    return (unsigned)t < sizeof(names) / sizeof(names[0]) ? names[t] : "?";
}

static void PrintTypes(const WaspEngine* engine) {
    uint32_t t, f, m;
    for (t = 0; t < wasp_type_count(engine); ++t) {
        const WaspType* type = wasp_type_at(engine, t);
        const WaspType* parent = wasp_type_parent(type);
        printf("%s%s : %s\n", wasp_type_name(type), wasp_type_is_abstract(type) ? " (abstract)" : "",
               parent ? wasp_type_name(parent) : "-");
        for (f = 0; f < wasp_type_field_count(type); ++f) {
            const WaspField* field = wasp_type_field_at(type, f);
            printf("    %-14s %s%s\n", wasp_field_name(field), ValueTypeName(wasp_field_value_type(field)),
                   (wasp_field_flags(field) & WASP_FIELD_READ_ONLY) ? " (read-only)" : "");
        }
        for (m = 0; m < wasp_type_method_count(type); ++m) {
            const WaspMethod* method = wasp_type_find_method(type, wasp_method_name(wasp_type_method_at(type, m)));
            printf("    %s(%u args) -> %s\n", wasp_method_name(method), wasp_method_param_count(method),
                   ValueTypeName(wasp_method_return_type(method)));
        }
    }
}

/* Saves the scene as text (ADR 0011), prints it, and loads it into a new scene. */
static void SaveAndReload(WaspEngine* engine, WaspScene* scene) {
    size_t length = 0;
    char* text;
    WaspScene* copy = NULL;
    if (wasp_scene_save_text(scene, NULL, 0, &length) != WASP_OK) return;
    text = (char*)malloc(length + 1);
    if (!text) return;
    if (wasp_scene_save_text(scene, text, length + 1, &length) == WASP_OK) {
        printf("\nScene as text (%u bytes):\n%s", (unsigned)length, text);
        wasp_scene_create(engine, "Copy", &copy);
        if (wasp_scene_load_text(copy, text, length, WASP_NULL_OBJECT) == WASP_OK)
            printf("Reloaded into scene 'Copy': %u objects\n", wasp_scene_object_count(copy));
        else
            printf("Reload failed: %s\n", wasp_last_error());
    }
    free(text);
}

int main(int argc, char** argv) {
    WaspEngineDesc desc = {0};
    WaspEngine* engine = NULL;
    WaspScene* scene = NULL;
    WaspObjectId root = WASP_NULL_OBJECT, camera = WASP_NULL_OBJECT, weapon = WASP_NULL_OBJECT;
    const WaspBehaviorType* spinner;
    WaspValue value;
    int frame;
    (void)argc;
    (void)argv;

    desc.apiVersion = WASP_API_VERSION;
    desc.appName = "HelloWasp";
    desc.pluginDirectory = "."; /* WaspScript* plugins sit next to the executable */
    desc.renderBackend = WASP_RENDER_BACKEND_NULL;

    if (wasp_engine_create(&desc, &engine) != WASP_OK) {
        fprintf(stderr, "engine creation failed: %s\n", wasp_last_error());
        return 1;
    }
    printf("Wasp3D %s, C ABI v%u, %u script language(s)\n\n", wasp_version_string(), wasp_api_version(),
           wasp_script_language_count(engine));
    PrintTypes(engine);

    wasp_scene_create(engine, "Main", &scene);
    wasp_object_create(scene, "EmptyObject", "Player", WASP_NULL_OBJECT, &root);
    wasp_object_create(scene, "Camera", "Eyes", root, &camera);
    wasp_object_create(scene, "MeshObject", "Weapon", camera, &weapon); /* mesh parented to a camera */

    value.type = WASP_VALUE_FLOAT;
    value.as.number = 75.0;
    wasp_object_set(scene, camera, "fov", &value);

    spinner = wasp_behavior_find(engine, "ExampleSpinner");
    if (spinner && wasp_object_add_behavior(scene, root, spinner) == WASP_OK)
        printf("\nAttached %s (%s) to Player\n", wasp_behavior_name(spinner), wasp_behavior_language(spinner));

    for (frame = 0; frame < 3; ++frame) wasp_engine_tick(engine, 1.0f / 60.0f);

    wasp_object_get(scene, root, "rotation", &value);
    printf("Player rotation after 3 frames: (%.4f, %.4f, %.4f, %.4f)\n", value.as.vec[0], value.as.vec[1],
           value.as.vec[2], value.as.vec[3]);
    printf("Objects in scene: %u\n", wasp_scene_object_count(scene));
    SaveAndReload(engine, scene);

    wasp_engine_destroy(engine);
    return 0;
}
