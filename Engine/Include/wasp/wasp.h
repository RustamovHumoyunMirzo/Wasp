/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * wasp.h - the stable C ABI of Wasp3D.
 *
 * This is the ONLY interface that scripting-language plugins, the editor process
 * and foreign-language bindings (C#, Python, Rust, ...) may depend on. It is:
 *   - plain C11, compiler- and standard-library-independent;
 *   - reflection-driven: object types, fields, methods and behaviors are discovered
 *     at runtime, so adding a field in C++ makes it reachable from every language
 *     without touching any binding code;
 *   - versioned with WASP_API_VERSION. Additive changes keep the version; any
 *     breaking change bumps it (see Docs/Architecture/CApi.md).
 *
 * Conventions:
 *   - Functions that can fail return WaspResult. On failure wasp_last_error()
 *     returns a human-readable message (thread-local, valid until the next call).
 *   - Opaque pointers (WaspType, WaspField, ...) stay valid for the engine lifetime.
 *   - String values returned by the engine point into engine memory and stay valid
 *     until the owning object is modified or destroyed. Copy them if you keep them.
 *   - The API is single-threaded (main thread) until the job system lands.
 */
#ifndef WASP_H
#define WASP_H

#include <stddef.h>
#include <stdint.h>

#include "wasp_export.h"

#define WASP_API_VERSION 1u

/* ------------------------------------------------------------------------- */
/* Opaque handles                                                            */
/* ------------------------------------------------------------------------- */

typedef struct WaspEngine WaspEngine;
typedef struct WaspScene WaspScene;
typedef struct WaspType WaspType;                 /* object type: Camera, MeshObject, ... */
typedef struct WaspField WaspField;               /* reflected field of a type            */
typedef struct WaspMethod WaspMethod;             /* reflected method of a type           */
typedef struct WaspBehaviorType WaspBehaviorType; /* registered behavior                  */

/* Generational object handle. 0 is never a valid object. */
typedef uint64_t WaspObjectId;
#define WASP_NULL_OBJECT ((WaspObjectId)0)

/* ------------------------------------------------------------------------- */
/* Results                                                                   */
/* ------------------------------------------------------------------------- */

typedef enum WaspResult {
    WASP_OK = 0,
    WASP_ERROR_INVALID_ARGUMENT = 1,
    WASP_ERROR_NOT_FOUND = 2,
    WASP_ERROR_INVALID_HANDLE = 3,
    WASP_ERROR_TYPE_MISMATCH = 4,
    WASP_ERROR_READ_ONLY = 5,
    WASP_ERROR_INCOMPATIBLE_BEHAVIOR = 6,
    WASP_ERROR_ALREADY_EXISTS = 7,
    WASP_ERROR_NOT_SUPPORTED = 8,
    WASP_ERROR_OUT_OF_MEMORY = 9,
    WASP_ERROR_VERSION_MISMATCH = 10,
    WASP_ERROR_INTERNAL = 11
} WaspResult;

/* ------------------------------------------------------------------------- */
/* Values                                                                    */
/* ------------------------------------------------------------------------- */

/* Script-facing value types. Native storage may be narrower (float, int32);
 * the reflection layer converts. */
typedef enum WaspValueType {
    WASP_VALUE_NONE = 0,
    WASP_VALUE_BOOL = 1,
    WASP_VALUE_INT = 2,    /* int64  */
    WASP_VALUE_FLOAT = 3,  /* double */
    WASP_VALUE_VEC2 = 4,
    WASP_VALUE_VEC3 = 5,
    WASP_VALUE_VEC4 = 6,
    WASP_VALUE_QUAT = 7,   /* x, y, z, w */
    WASP_VALUE_COLOR = 8,  /* r, g, b, a (linear) */
    WASP_VALUE_STRING = 9, /* UTF-8, not necessarily NUL-terminated */
    WASP_VALUE_OBJECT = 10,
    WASP_VALUE_COUNT_
} WaspValueType;

typedef struct WaspStringView {
    const char* data;
    size_t length;
} WaspStringView;

typedef struct WaspValue {
    WaspValueType type;
    union {
        int32_t boolean;
        int64_t integer;
        double number;
        float vec[4];
        WaspStringView string;
        WaspObjectId object;
    } as;
} WaspValue;

/* ------------------------------------------------------------------------- */
/* Capabilities (TBA): what an object type natively is able to do.           */
/* A behavior may attach only if the type has every capability it requires.  */
/* ------------------------------------------------------------------------- */

typedef uint64_t WaspCapabilities;
#define WASP_CAP_TRANSFORM   ((WaspCapabilities)1 << 0) /* has a place in the scene graph (all types)   */
#define WASP_CAP_LOGIC       ((WaspCapabilities)1 << 1) /* hosts standalone game logic (EmptyObject)    */
#define WASP_CAP_CAMERA      ((WaspCapabilities)1 << 2) /* produces a view                              */
#define WASP_CAP_RENDERABLE  ((WaspCapabilities)1 << 3) /* draws geometry                               */
#define WASP_CAP_PHYSICS     ((WaspCapabilities)1 << 4) /* can carry a physical body                    */
#define WASP_CAP_GUI         ((WaspCapabilities)1 << 5) /* lives in a GUI layout                        */
#define WASP_CAP_TEXT        ((WaspCapabilities)1 << 6) /* displays text                                */
#define WASP_CAP_INTERACTIVE ((WaspCapabilities)1 << 7) /* receives pointer/keyboard interaction        */
#define WASP_CAP_AUDIO       ((WaspCapabilities)1 << 8) /* emits sound                                  */
/* Bits 32..63 are reserved for game/plugin-defined capabilities. */
#define WASP_CAP_USER_FIRST  ((WaspCapabilities)1 << 32)

/* Field flags */
#define WASP_FIELD_READ_ONLY 0x1u /* visible but not writable from editor/scripts */
#define WASP_FIELD_HIDDEN    0x2u /* not shown in the editor inspector            */
#define WASP_FIELD_NO_SCRIPT 0x4u /* not reachable from scripting languages       */
#define WASP_FIELD_TRANSIENT 0x8u /* not serialized                               */

/* ------------------------------------------------------------------------- */
/* Engine                                                                    */
/* ------------------------------------------------------------------------- */

typedef enum WaspLogLevel {
    WASP_LOG_TRACE = 0,
    WASP_LOG_INFO = 1,
    WASP_LOG_WARNING = 2,
    WASP_LOG_ERROR = 3
} WaspLogLevel;

typedef void (*WaspLogCallback)(void* userData, WaspLogLevel level, const char* message);

typedef enum WaspRenderBackend {
    WASP_RENDER_BACKEND_NULL = 0,     /* headless: no GPU work (tests, servers, tools) */
    WASP_RENDER_BACKEND_THEFORGE = 1  /* TheForge: D3D12 / Vulkan / Metal             */
} WaspRenderBackend;

typedef struct WaspEngineDesc {
    uint32_t apiVersion;         /* must be WASP_API_VERSION                                    */
    const char* appName;         /* optional                                                    */
    const char* pluginDirectory; /* folder scanned for WaspScript* plugins; NULL = do not load  */
    WaspRenderBackend renderBackend;
    WaspLogCallback logCallback; /* optional; default prints to stdout/stderr. May be called
                                    from the resource loader thread (calls are serialized). */
    void* logUserData;
} WaspEngineDesc;

WASP_C_API uint32_t wasp_api_version(void);
WASP_C_API const char* wasp_version_string(void);
WASP_C_API const char* wasp_last_error(void);
WASP_C_API const char* wasp_result_string(WaspResult result);

WASP_C_API WaspResult wasp_engine_create(const WaspEngineDesc* desc, WaspEngine** outEngine);
/* Same, and loads native game modules (C++ libraries made with WASP_GAME_MODULE,
 * ADR 0013) from the given UTF-8 library paths: their object types register
 * before the type registry locks. Any module failure fails engine creation
 * (wasp_last_error and the log say why). Added in API v1, additive. */
WASP_C_API WaspResult wasp_engine_create_with_modules(const WaspEngineDesc* desc, const char* const* modulePaths,
                                                      uint32_t moduleCount, WaspEngine** outEngine);
WASP_C_API void wasp_engine_destroy(WaspEngine* engine);
/* Advances every scene: behaviors start/update, transforms resolve, frame renders. */
WASP_C_API void wasp_engine_tick(WaspEngine* engine, float deltaSeconds);
WASP_C_API void wasp_log(WaspEngine* engine, WaspLogLevel level, const char* message);

/* ------------------------------------------------------------------------- */
/* Render surface (added in API v1, additive)                                */
/* The host owns windows; the engine renders into the surface it is given.    */
/* Without a surface the engine updates scenes but presents nothing.          */
/* ------------------------------------------------------------------------- */

typedef enum WaspSurfaceType {
    WASP_SURFACE_NONE = 0,
    WASP_SURFACE_WIN32 = 1,   /* window = HWND                                   */
    WASP_SURFACE_XLIB = 2,    /* display = Display*, window = (void*)(uintptr_t)Window */
    WASP_SURFACE_WAYLAND = 3, /* display = wl_display*, window = wl_surface*     */
    WASP_SURFACE_COCOA = 4,   /* window = NSView* (layer-backed, CAMetalLayer)    */
    WASP_SURFACE_ANDROID = 5, /* window = ANativeWindow*                          */
    WASP_SURFACE_UIKIT = 6    /* window = UIView* (CAMetalLayer)                  */
} WaspSurfaceType;

typedef struct WaspRenderSurfaceDesc {
    WaspSurfaceType type;
    void* window;
    void* display;    /* only for XLIB / WAYLAND */
    uint32_t width;   /* drawable size in pixels */
    uint32_t height;
    int32_t vsync;    /* non-zero: wait for vertical blank */
} WaspRenderSurfaceDesc;

/* Attaches (or with desc == NULL detaches) the surface frames are presented to.
 * Returns WASP_ERROR_NOT_SUPPORTED if the render backend cannot use this surface type. */
WASP_C_API WaspResult wasp_engine_set_render_surface(WaspEngine* engine, const WaspRenderSurfaceDesc* desc);
/* Call when the drawable size changes (window resize, rotation). 0x0 pauses presentation. */
WASP_C_API WaspResult wasp_engine_resize_render_surface(WaspEngine* engine, uint32_t width, uint32_t height);

/* Android only: the app's ANativeActivity* (from ANativeActivity_onCreate or
 * android_app->activity). Call it before wasp_engine_create: the TheForge backend
 * reads shaders and GPU data from the APK's assets through it, and uses it for
 * frame pacing. The activity must outlive every engine; pass NULL to clear it.
 * Returns WASP_ERROR_NOT_SUPPORTED on other platforms. */
WASP_C_API WaspResult wasp_android_set_activity(void* activity);

/* What the last wasp_engine_tick() rendered. */
typedef struct WaspRenderStats {
    uint64_t frameIndex;
    uint32_t cameras;       /* active cameras                         */
    uint32_t visibleMeshes; /* active, visible MeshObjects            */
    uint32_t guiElements;
    uint32_t drawCalls;     /* GPU backends only                      */
    int32_t presented;      /* non-zero if the frame reached a surface */
    uint32_t deviceResets;  /* times the GPU device was lost and recreated (cumulative) */
} WaspRenderStats;

WASP_C_API WaspResult wasp_engine_render_stats(const WaspEngine* engine, WaspRenderStats* outStats);
/* Human-readable backend name, e.g. "Null" or "TheForge (Direct3D 12)". */
WASP_C_API const char* wasp_engine_renderer_name(const WaspEngine* engine);

/* ------------------------------------------------------------------------- */
/* Resources (ADR 0014)                                                      */
/* ------------------------------------------------------------------------- */
/* Asset paths stored in object fields (MeshObject "mesh") resolve against the
 * content directory: relative, '/'-separated, never leaving the directory.
 * "builtin:cube|plane|sphere" are engine meshes. Formats: meshes .obj .gltf .glb; textures
 * .tga .png .jpg .ktx2; materials .wmat; audio clips .wav; fonts .ttf .otf .ttc
 * (Docs/Architecture/Resources.md). Parts of a glTF file are named after '#':
 * "a.glb#mesh=0", "#mesh=0&primitive=1", "#material=2", "#image=0". A content
 * directory with a cooked.manifest (written by the WaspCook tool) loads the
 * resources it lists from their cooked blobs, under the same paths. */

/* UTF-8 folder for relative asset paths (default: the working directory). */
WASP_C_API WaspResult wasp_resources_set_content_directory(WaspEngine* engine, const char* directory);
/* Loads the mesh if needed and reports its size. Either out pointer may be NULL.
 * A path that failed once keeps failing until wasp_resources_reload. */
WASP_C_API WaspResult wasp_resources_mesh_info(WaspEngine* engine, const char* path, uint32_t* outVertexCount,
                                               uint32_t* outIndexCount);
/* Re-reads a resource (any kind loaded under 'path') from disk (hot reload);
 * renderers pick up the new data on the next frame. On failure the previous
 * data stays in use. */
WASP_C_API WaspResult wasp_resources_reload(WaspEngine* engine, const char* path);
/* Resources the renderer needs load on a background thread by default and appear
 * when ready (wasp_engine_tick publishes them). Non-zero 'enabled' keeps that;
 * zero loads synchronously on first use. */
WASP_C_API WaspResult wasp_resources_set_async_loading(WaspEngine* engine, int32_t enabled);
/* Loads still in progress: a host can show a loading screen until this is 0. */
WASP_C_API uint32_t wasp_resources_pending_count(const WaspEngine* engine);
/* Blocks until every pending load has finished, and publishes the results. */
WASP_C_API void wasp_resources_wait_all(WaspEngine* engine);
/* Loads the audio clip if needed (.wav; "" is builtin:silence) and reports its
 * format. Any out pointer may be NULL. Frames = samples per channel. */
WASP_C_API WaspResult wasp_resources_audio_clip_info(WaspEngine* engine, const char* path, uint32_t* outSampleRate,
                                                     uint32_t* outChannels, uint64_t* outFrameCount);
/* Loads the font if needed and writes the advance width in pixels of one line
 * of UTF-8 'text' set at 'pixelHeight' (1..512; ascent to descent) to *outWidth.
 * Fonts have no default: an empty path fails. */
WASP_C_API WaspResult wasp_resources_measure_text(WaspEngine* engine, const char* fontPath, const char* text,
                                                  float pixelHeight, float* outWidth);
/* Cooks the content folder 'sourceDirectory' into 'outputDirectory' (which must
 * not contain it or be inside it) for shipping, as the WaspCook tool does
 * (ADR 0023): decoded resource blobs, cooked.manifest, binary scenes, other
 * files copied. Scenes need the engine's types and behaviors (game modules,
 * script plugins); script files of registered languages are loaded first. The
 * engine's content directory and loading mode are restored afterwards. A file
 * that fails does not stop the others: the result is then an error,
 * wasp_last_error() names the first failure, and *outErrorCount counts them.
 * Any out pointer may be NULL. */
WASP_C_API WaspResult wasp_resources_cook(WaspEngine* engine, const char* sourceDirectory, const char* outputDirectory,
                                          uint32_t* outResourceCount, uint32_t* outSceneCount, uint32_t* outErrorCount);

/* ------------------------------------------------------------------------- */
/* Scenes and objects                                                        */
/* ------------------------------------------------------------------------- */

WASP_C_API WaspResult wasp_scene_create(WaspEngine* engine, const char* name, WaspScene** outScene);
WASP_C_API void wasp_scene_destroy(WaspEngine* engine, WaspScene* scene);
WASP_C_API uint32_t wasp_scene_object_count(const WaspScene* scene);

/* Creates an object of a concrete type by name ("Camera", "MeshObject", ...). */
WASP_C_API WaspResult wasp_object_create(WaspScene* scene, const char* typeName, const char* name,
                                         WaspObjectId parent, WaspObjectId* outObject);
/* Destroys the object and all of its children. Deferred if called during a tick. */
WASP_C_API void wasp_object_destroy(WaspScene* scene, WaspObjectId object);
WASP_C_API int wasp_object_is_alive(const WaspScene* scene, WaspObjectId object);
WASP_C_API const WaspType* wasp_object_type(const WaspScene* scene, WaspObjectId object);

/* Any object may parent any other (TBA pillar D); only cycles are rejected. */
WASP_C_API WaspResult wasp_object_set_parent(WaspScene* scene, WaspObjectId object, WaspObjectId parent);
WASP_C_API WaspObjectId wasp_object_parent(const WaspScene* scene, WaspObjectId object);
WASP_C_API WaspObjectId wasp_object_first_child(const WaspScene* scene, WaspObjectId object);
WASP_C_API WaspObjectId wasp_object_next_sibling(const WaspScene* scene, WaspObjectId object);
/* Iterates root objects: pass WASP_NULL_OBJECT to get the first root. */
WASP_C_API WaspObjectId wasp_scene_next_root(const WaspScene* scene, WaspObjectId previousRoot);

/* Scene serialization, text format (".wscene", ADR 0011; added in API v1,
 * additive). Reflection-driven: every non-transient, writable field and behavior
 * property is saved, so new fields need no serializer change.
 *
 * save_text: *outLength receives the text length (without the terminating NUL).
 *   Pass buffer = NULL to query it; otherwise capacity must be > *outLength or
 *   WASP_ERROR_INVALID_ARGUMENT is returned and nothing is written.
 * load_text / load_file: create the objects in 'scene'; root objects of the text
 *   become children of 'parent' (WASP_NULL_OBJECT: scene roots). All or nothing:
 *   on error no object is left behind, and wasp_last_error() names the line.
 * save_file: replaces the file atomically. Paths are UTF-8.
 * Binary format (".wsceneb", ADR 0012): the same data for shipped games, with
 * the same buffer contract. load_file reads both formats (binary files are
 * recognized by their "WSCB" magic). */
WASP_C_API WaspResult wasp_scene_save_text(const WaspScene* scene, char* buffer, size_t capacity, size_t* outLength);
WASP_C_API WaspResult wasp_scene_load_text(WaspScene* scene, const char* text, size_t length, WaspObjectId parent);
WASP_C_API WaspResult wasp_scene_save_file(const WaspScene* scene, const char* path);
WASP_C_API WaspResult wasp_scene_load_file(WaspScene* scene, const char* path, WaspObjectId parent);
WASP_C_API WaspResult wasp_scene_save_binary(const WaspScene* scene, void* buffer, size_t capacity, size_t* outSize);
WASP_C_API WaspResult wasp_scene_load_binary(WaspScene* scene, const void* data, size_t size, WaspObjectId parent);
WASP_C_API WaspResult wasp_scene_save_binary_file(const WaspScene* scene, const char* path);

/* Field access by name (convenient) or by WaspField (fast, cache the pointer). */
WASP_C_API WaspResult wasp_object_get(const WaspScene* scene, WaspObjectId object, const char* field, WaspValue* outValue);
WASP_C_API WaspResult wasp_object_set(WaspScene* scene, WaspObjectId object, const char* field, const WaspValue* value);
WASP_C_API WaspResult wasp_object_get_field(const WaspScene* scene, WaspObjectId object, const WaspField* field, WaspValue* outValue);
WASP_C_API WaspResult wasp_object_set_field(WaspScene* scene, WaspObjectId object, const WaspField* field, const WaspValue* value);

/* Calls a native method of the object's type, e.g. AudioEmitter.play(). */
WASP_C_API WaspResult wasp_object_call(WaspScene* scene, WaspObjectId object, const char* method,
                                       const WaspValue* args, uint32_t argCount, WaspValue* outReturn);

/* ------------------------------------------------------------------------- */
/* Reflection                                                                */
/* ------------------------------------------------------------------------- */

WASP_C_API uint32_t wasp_type_count(const WaspEngine* engine);
WASP_C_API const WaspType* wasp_type_at(const WaspEngine* engine, uint32_t index);
WASP_C_API const WaspType* wasp_type_find(const WaspEngine* engine, const char* name);
WASP_C_API const char* wasp_type_name(const WaspType* type);
WASP_C_API const WaspType* wasp_type_parent(const WaspType* type);
WASP_C_API WaspCapabilities wasp_type_capabilities(const WaspType* type);
WASP_C_API int wasp_type_is_abstract(const WaspType* type);
WASP_C_API int wasp_type_is_a(const WaspType* type, const WaspType* base);

/* Fields include inherited ones; base-type fields come first. */
WASP_C_API uint32_t wasp_type_field_count(const WaspType* type);
WASP_C_API const WaspField* wasp_type_field_at(const WaspType* type, uint32_t index);
WASP_C_API const WaspField* wasp_type_find_field(const WaspType* type, const char* name);
WASP_C_API const char* wasp_field_name(const WaspField* field);
WASP_C_API WaspValueType wasp_field_value_type(const WaspField* field);
WASP_C_API uint32_t wasp_field_flags(const WaspField* field);
WASP_C_API const char* wasp_field_tooltip(const WaspField* field);

/* Methods include inherited ones. */
WASP_C_API uint32_t wasp_type_method_count(const WaspType* type);
WASP_C_API const WaspMethod* wasp_type_method_at(const WaspType* type, uint32_t index);
WASP_C_API const WaspMethod* wasp_type_find_method(const WaspType* type, const char* name);
WASP_C_API const char* wasp_method_name(const WaspMethod* method);
WASP_C_API WaspValueType wasp_method_return_type(const WaspMethod* method);
WASP_C_API uint32_t wasp_method_param_count(const WaspMethod* method);
WASP_C_API const char* wasp_method_param_name(const WaspMethod* method, uint32_t index);
WASP_C_API WaspValueType wasp_method_param_type(const WaspMethod* method, uint32_t index);

/* ------------------------------------------------------------------------- */
/* Behaviors                                                                 */
/* ------------------------------------------------------------------------- */

/* Callbacks receive the registration's userData first. 'instance' is whatever
 * create() returned (a C++ object, a script VM reference, ...). */
typedef void* (*WaspBehaviorCreateFn)(void* userData, WaspScene* scene, WaspObjectId owner);
typedef void (*WaspBehaviorDestroyFn)(void* userData, void* instance);
typedef void (*WaspBehaviorStartFn)(void* userData, void* instance, WaspScene* scene, WaspObjectId owner);
typedef void (*WaspBehaviorUpdateFn)(void* userData, void* instance, WaspScene* scene, WaspObjectId owner, float deltaSeconds);
typedef WaspResult (*WaspPropertyGetFn)(void* propertyUserData, const void* instance, WaspValue* outValue);
typedef WaspResult (*WaspPropertySetFn)(void* propertyUserData, void* instance, const WaspValue* value);

typedef struct WaspPropertyDesc {
    const char* name;
    WaspValueType type;
    uint32_t flags; /* WASP_FIELD_* */
    const char* tooltip;
    void* userData;
    WaspPropertyGetFn get;
    WaspPropertySetFn set; /* NULL = read-only */
} WaspPropertyDesc;

typedef struct WaspBehaviorDesc {
    const char* name;                  /* unique, e.g. "Spinner"                         */
    const char* language;              /* "native", "lua", "csharp", ...                 */
    WaspCapabilities requiredCaps;     /* host type must have all of these               */
    const char* const* allowedTypes;   /* optional whitelist of type names (and subtypes)*/
    uint32_t allowedTypeCount;
    const WaspPropertyDesc* properties;
    uint32_t propertyCount;
    void* userData;
    WaspBehaviorCreateFn create;       /* required */
    WaspBehaviorDestroyFn destroy;     /* required */
    WaspBehaviorStartFn onStart;       /* optional */
    WaspBehaviorUpdateFn onUpdate;     /* optional */
    WaspBehaviorStartFn onDestroy;     /* optional: called before destroy, object still alive */
} WaspBehaviorDesc;

WASP_C_API WaspResult wasp_behavior_register(WaspEngine* engine, const WaspBehaviorDesc* desc,
                                             const WaspBehaviorType** outBehavior);
WASP_C_API const WaspBehaviorType* wasp_behavior_find(const WaspEngine* engine, const char* name);
WASP_C_API uint32_t wasp_behavior_count(const WaspEngine* engine);
WASP_C_API const WaspBehaviorType* wasp_behavior_at(const WaspEngine* engine, uint32_t index);
WASP_C_API const char* wasp_behavior_name(const WaspBehaviorType* behavior);
WASP_C_API const char* wasp_behavior_language(const WaspBehaviorType* behavior);
/* The design-time compatibility check the editor uses to filter its "Add Behavior" list. */
WASP_C_API int wasp_behavior_can_attach(const WaspBehaviorType* behavior, const WaspType* type);

WASP_C_API WaspResult wasp_object_add_behavior(WaspScene* scene, WaspObjectId object, const WaspBehaviorType* behavior);
WASP_C_API WaspResult wasp_object_remove_behavior(WaspScene* scene, WaspObjectId object, uint32_t behaviorIndex);
WASP_C_API uint32_t wasp_object_behavior_count(const WaspScene* scene, WaspObjectId object);
WASP_C_API const WaspBehaviorType* wasp_object_behavior_at(const WaspScene* scene, WaspObjectId object, uint32_t behaviorIndex);
WASP_C_API WaspResult wasp_object_behavior_get(const WaspScene* scene, WaspObjectId object, uint32_t behaviorIndex,
                                               const char* property, WaspValue* outValue);
WASP_C_API WaspResult wasp_object_behavior_set(WaspScene* scene, WaspObjectId object, uint32_t behaviorIndex,
                                               const char* property, const WaspValue* value);

/* ------------------------------------------------------------------------- */
/* Prefabs (ADR 0019)                                                        */
/* ------------------------------------------------------------------------- */
/* A prefab is a ".wprefab" file (scene text) or a glTF file in the content
 * directory. An instance stays linked to it: what differs from the prefab is an
 * override, saved as such; everything else follows the prefab when it changes
 * (on apply, or when Reload/hot reload picks up a new file, at the next tick).
 * Prefabs nest, and a prefab may be a variant of another one. */
WASP_C_API WaspResult wasp_prefab_instantiate(WaspScene* scene, const char* path, WaspObjectId parent, WaspObjectId* outRoot);
/* Writes 'root' and its subtree as the prefab 'path' (".wprefab", relative to
 * the content directory); 'root' becomes an instance of it. Instances inside it
 * become nested prefabs. */
WASP_C_API WaspResult wasp_prefab_create(WaspScene* scene, WaspObjectId root, const char* path);
/* Writes the instance's overrides into its prefab; every instance follows. */
WASP_C_API WaspResult wasp_prefab_apply(WaspScene* scene, WaspObjectId instanceRoot);
/* Restores 'field' (or, when field is NULL, every field and behavior property)
 * of an object of an instance to the prefab's value. */
WASP_C_API WaspResult wasp_prefab_revert(WaspScene* scene, WaspObjectId object, const char* field);
/* Cuts the link: the objects stay as plain objects. */
WASP_C_API WaspResult wasp_prefab_unpack(WaspScene* scene, WaspObjectId instanceRoot);
/* The root of the instance 'object' belongs to, or WASP_NULL_OBJECT. */
WASP_C_API WaspObjectId wasp_prefab_instance_root(const WaspScene* scene, WaspObjectId object);
/* 1 when the field of an object of an instance differs from its prefab. */
WASP_C_API int wasp_prefab_is_override(const WaspScene* scene, WaspObjectId object, const char* field);

#endif /* WASP_H */
