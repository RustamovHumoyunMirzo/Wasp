// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
// Implementation of the stable C ABI (wasp.h / wasp_script.h).
// Every function validates its inputs and never lets a C++ failure escape:
// errors become WaspResult + wasp_last_error().
#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Prefab/Prefab.h>
#include <Wasp3D/Resources/Cook.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>
#include <Wasp3D/Serialization/SceneBinary.h>
#include <Wasp3D/Serialization/SceneText.h>
#include <wasp/wasp.h>
#include <wasp/wasp_platform.h>
#include <wasp/wasp_script.h>

#include "Internal/CHandles.h"
#include "Platform/PlatformContext.h"

#include <cstring>
#include <span>
#include <string>
#include <vector>

#ifndef WASP_VERSION_STRING
#    define WASP_VERSION_STRING "0.0.0"
#endif

using namespace wasp;

namespace {

thread_local std::string t_lastError;

WaspResult Fail(WaspResult code, const char* message) {
    t_lastError = message ? message : "";
    return code;
}

WaspResult Report(const Result& r) {
    if (r.IsOk()) return WASP_OK;
    return Fail(r.ToC(), r.Message());
}

ObjectId Id(WaspObjectId id) { return ObjectId::Unpack(id); }

} // namespace

#define WASP_CHECK_ARG(cond) \
    if (!(cond)) return Fail(WASP_ERROR_INVALID_ARGUMENT, "invalid argument: " #cond)

// ---- general --------------------------------------------------------------

uint32_t wasp_api_version(void) { return WASP_API_VERSION; }
const char* wasp_version_string(void) { return WASP_VERSION_STRING; }
const char* wasp_last_error(void) { return t_lastError.c_str(); }

const char* wasp_result_string(WaspResult result) {
    switch (result) {
    case WASP_OK: return "ok";
    case WASP_ERROR_INVALID_ARGUMENT: return "invalid argument";
    case WASP_ERROR_NOT_FOUND: return "not found";
    case WASP_ERROR_INVALID_HANDLE: return "invalid handle";
    case WASP_ERROR_TYPE_MISMATCH: return "type mismatch";
    case WASP_ERROR_READ_ONLY: return "read-only";
    case WASP_ERROR_INCOMPATIBLE_BEHAVIOR: return "incompatible behavior";
    case WASP_ERROR_ALREADY_EXISTS: return "already exists";
    case WASP_ERROR_NOT_SUPPORTED: return "not supported";
    case WASP_ERROR_OUT_OF_MEMORY: return "out of memory";
    case WASP_ERROR_VERSION_MISMATCH: return "version mismatch";
    case WASP_ERROR_INTERNAL: return "internal error";
    }
    return "unknown result";
}

// ---- engine ---------------------------------------------------------------

WaspResult wasp_engine_create(const WaspEngineDesc* desc, WaspEngine** outEngine) {
    return wasp_engine_create_with_modules(desc, nullptr, 0, outEngine);
}

WaspResult wasp_engine_create_with_modules(const WaspEngineDesc* desc, const char* const* modulePaths, uint32_t moduleCount,
                                           WaspEngine** outEngine) {
    WASP_CHECK_ARG(desc && outEngine && (modulePaths || moduleCount == 0));
    *outEngine = nullptr;
    if (desc->apiVersion != WASP_API_VERSION) return Fail(WASP_ERROR_VERSION_MISMATCH, "host built against another WASP_API_VERSION");
    if (desc->logCallback) SetLogSink(desc->logCallback, desc->logUserData);

    EngineConfig config;
    if (desc->appName) config.appName = desc->appName;
    if (desc->pluginDirectory) config.pluginDirectory = desc->pluginDirectory;
    config.renderBackend = desc->renderBackend;
    for (uint32_t i = 0; i < moduleCount; ++i) {
        WASP_CHECK_ARG(modulePaths[i]);
        config.gameModules.emplace_back(modulePaths[i]);
    }

    std::unique_ptr<Engine> engine;
    const Result r = Engine::Create(config, engine);
    if (!r) return Report(r);
    *outEngine = ToC(engine.release());
    return WASP_OK;
}

void wasp_engine_destroy(WaspEngine* engine) { delete FromC(engine); }

void wasp_engine_tick(WaspEngine* engine, float deltaSeconds) {
    if (engine) FromC(engine)->Tick(deltaSeconds);
}

void wasp_log(WaspEngine*, WaspLogLevel level, const char* message) {
    LogMessage(static_cast<LogLevel>(level), "%s", message ? message : "");
}

WaspResult wasp_engine_set_render_surface(WaspEngine* engine, const WaspRenderSurfaceDesc* desc) {
    WASP_CHECK_ARG(engine);
    return Report(FromC(engine)->Renderer().SetSurface(desc));
}

WaspResult wasp_engine_resize_render_surface(WaspEngine* engine, uint32_t width, uint32_t height) {
    WASP_CHECK_ARG(engine);
    return Report(FromC(engine)->Renderer().ResizeSurface(width, height));
}

WaspResult wasp_resources_set_content_directory(WaspEngine* engine, const char* directory) {
    WASP_CHECK_ARG(engine && directory);
    FromC(engine)->Resources().SetContentDirectory(directory);
    return WASP_OK;
}

WaspResult wasp_resources_mesh_info(WaspEngine* engine, const char* path, uint32_t* outVertexCount, uint32_t* outIndexCount) {
    WASP_CHECK_ARG(engine && path);
    ResourceManager& resources = FromC(engine)->Resources();
    MeshHandle handle;
    if (Result r = resources.LoadMesh(path, handle); !r.IsOk()) return Report(r);
    const MeshAsset* mesh = resources.Get(handle);
    if (outVertexCount) *outVertexCount = u32(mesh->vertices.size());
    if (outIndexCount) *outIndexCount = u32(mesh->indices.size());
    return WASP_OK;
}

WaspResult wasp_resources_reload(WaspEngine* engine, const char* path) {
    WASP_CHECK_ARG(engine && path);
    return Report(FromC(engine)->Resources().Reload(path));
}

WaspResult wasp_resources_set_async_loading(WaspEngine* engine, int32_t enabled) {
    WASP_CHECK_ARG(engine);
    FromC(engine)->Resources().SetAsyncLoading(enabled != 0);
    return WASP_OK;
}

uint32_t wasp_resources_pending_count(const WaspEngine* engine) { return engine ? FromC(engine)->Resources().PendingCount() : 0; }

void wasp_resources_wait_all(WaspEngine* engine) {
    if (engine) FromC(engine)->Resources().WaitForAll();
}

WaspResult wasp_resources_cook(WaspEngine* engine, const char* sourceDirectory, const char* outputDirectory, uint32_t* outResourceCount,
                               uint32_t* outSceneCount, uint32_t* outErrorCount) {
    WASP_CHECK_ARG(engine && sourceDirectory && outputDirectory);
    CookReport report;
    const Result r = CookContent(*FromC(engine), sourceDirectory, outputDirectory, report);
    if (outResourceCount) *outResourceCount = report.resources;
    if (outSceneCount) *outSceneCount = report.scenes;
    if (outErrorCount) *outErrorCount = u32(report.errors.size());
    return Report(r);
}

WaspResult wasp_resources_audio_clip_info(WaspEngine* engine, const char* path, uint32_t* outSampleRate, uint32_t* outChannels,
                                          uint64_t* outFrameCount) {
    WASP_CHECK_ARG(engine && path);
    ResourceManager& resources = FromC(engine)->Resources();
    AudioClipHandle handle;
    if (Result r = resources.Load(path, handle); !r.IsOk()) return Report(r);
    const AudioClipAsset* clip = resources.Get(handle);
    if (outSampleRate) *outSampleRate = clip->sampleRate;
    if (outChannels) *outChannels = clip->channels;
    if (outFrameCount) *outFrameCount = clip->FrameCount();
    return WASP_OK;
}

WaspResult wasp_resources_measure_text(WaspEngine* engine, const char* fontPath, const char* text, float pixelHeight, float* outWidth) {
    WASP_CHECK_ARG(engine && fontPath && text && outWidth);
    WASP_CHECK_ARG(pixelHeight >= 1.f && pixelHeight <= 512.f);
    ResourceManager& resources = FromC(engine)->Resources();
    FontHandle handle;
    if (Result r = resources.Load(fontPath, handle); !r.IsOk()) return Report(r);
    *outWidth = MeasureText(*resources.Get(handle), text, pixelHeight);
    return WASP_OK;
}

WaspResult wasp_engine_render_stats(const WaspEngine* engine, WaspRenderStats* outStats) {
    WASP_CHECK_ARG(engine && outStats);
    const RenderStats& s = FromC(const_cast<WaspEngine*>(engine))->Renderer().Stats();
    outStats->frameIndex = s.frameIndex;
    outStats->cameras = s.cameras;
    outStats->visibleMeshes = s.visibleMeshes;
    outStats->guiElements = s.guiElements;
    outStats->drawCalls = s.drawCalls;
    outStats->presented = s.presented ? 1 : 0;
    outStats->deviceResets = s.deviceResets;
    return WASP_OK;
}

WaspResult wasp_android_set_activity(void* activity) {
#if defined(WASP_PLATFORM_ANDROID)
    platform::SetAndroidActivity(activity);
    return WASP_OK;
#else
    (void)activity;
    return Report({ErrorCode::NotSupported, "wasp_android_set_activity is only available on Android"});
#endif
}

const char* wasp_engine_renderer_name(const WaspEngine* engine) {
    return engine ? FromC(const_cast<WaspEngine*>(engine))->Renderer().Name() : "";
}

// ---- scenes & objects -----------------------------------------------------

WaspResult wasp_scene_create(WaspEngine* engine, const char* name, WaspScene** outScene) {
    WASP_CHECK_ARG(engine && outScene);
    *outScene = ToC(FromC(engine)->CreateScene(name ? name : "Scene"));
    return WASP_OK;
}

void wasp_scene_destroy(WaspEngine* engine, WaspScene* scene) {
    if (engine && scene) FromC(engine)->DestroyScene(FromC(scene));
}

uint32_t wasp_scene_object_count(const WaspScene* scene) { return scene ? FromC(scene)->ObjectCount() : 0; }

WaspResult wasp_object_create(WaspScene* scene, const char* typeName, const char* name, WaspObjectId parent,
                              WaspObjectId* outObject) {
    WASP_CHECK_ARG(scene && typeName && outObject);
    *outObject = WASP_NULL_OBJECT;
    ObjectId id;
    const Result r = FromC(scene)->Create(typeName, name ? name : typeName, Id(parent), id);
    if (!r) return Report(r);
    *outObject = id.Pack();
    return WASP_OK;
}

void wasp_object_destroy(WaspScene* scene, WaspObjectId object) {
    if (scene) FromC(scene)->Destroy(Id(object));
}

int wasp_object_is_alive(const WaspScene* scene, WaspObjectId object) {
    return scene && FromC(scene)->IsAlive(Id(object)) ? 1 : 0;
}

const WaspType* wasp_object_type(const WaspScene* scene, WaspObjectId object) {
    const ObjectRecord* rec = scene ? FromC(scene)->Record(Id(object)) : nullptr;
    return rec ? ToC(rec->type) : nullptr;
}

// ---- scene serialization --------------------------------------------------

WaspResult wasp_scene_save_text(const WaspScene* scene, char* buffer, size_t capacity, size_t* outLength) {
    WASP_CHECK_ARG(scene && outLength);
    std::string text;
    if (Result r = SaveSceneText(*FromC(scene), text); !r.IsOk()) return Report(r);
    *outLength = text.size();
    if (!buffer) return WASP_OK;
    if (capacity <= text.size()) return Report({ErrorCode::InvalidArgument, "buffer too small for the scene text (query the length first)"});
    std::memcpy(buffer, text.data(), text.size());
    buffer[text.size()] = '\0';
    return WASP_OK;
}

WaspResult wasp_scene_load_text(WaspScene* scene, const char* text, size_t length, WaspObjectId parent) {
    WASP_CHECK_ARG(scene && (text || length == 0));
    return Report(LoadSceneText(*FromC(scene), std::string_view(text ? text : "", length), Id(parent)));
}

WaspResult wasp_scene_save_file(const WaspScene* scene, const char* path) {
    WASP_CHECK_ARG(scene && path);
    return Report(SaveSceneFile(*FromC(scene), path));
}

WaspResult wasp_scene_load_file(WaspScene* scene, const char* path, WaspObjectId parent) {
    WASP_CHECK_ARG(scene && path);
    return Report(LoadSceneFile(*FromC(scene), path, Id(parent)));
}

WaspResult wasp_scene_save_binary(const WaspScene* scene, void* buffer, size_t capacity, size_t* outSize) {
    WASP_CHECK_ARG(scene && outSize);
    std::vector<u8> data;
    if (Result r = SaveSceneBinary(*FromC(scene), data); !r.IsOk()) return Report(r);
    *outSize = data.size();
    if (!buffer) return WASP_OK;
    if (capacity < data.size()) return Report({ErrorCode::InvalidArgument, "buffer too small for the binary scene (query the size first)"});
    std::memcpy(buffer, data.data(), data.size());
    return WASP_OK;
}

WaspResult wasp_scene_load_binary(WaspScene* scene, const void* data, size_t size, WaspObjectId parent) {
    WASP_CHECK_ARG(scene && (data || size == 0));
    return Report(LoadSceneBinary(*FromC(scene), std::span<const u8>(static_cast<const u8*>(data), size), Id(parent)));
}

WaspResult wasp_scene_save_binary_file(const WaspScene* scene, const char* path) {
    WASP_CHECK_ARG(scene && path);
    return Report(SaveSceneBinaryFile(*FromC(scene), path));
}

WaspResult wasp_object_set_parent(WaspScene* scene, WaspObjectId object, WaspObjectId parent) {
    WASP_CHECK_ARG(scene);
    return Report(FromC(scene)->SetParent(Id(object), Id(parent)));
}

static WaspObjectId Link(const WaspScene* scene, WaspObjectId object, ObjectId ObjectRecord::*member) {
    const ObjectRecord* rec = scene ? FromC(scene)->Record(Id(object)) : nullptr;
    return rec ? (rec->*member).Pack() : WASP_NULL_OBJECT;
}

WaspObjectId wasp_object_parent(const WaspScene* scene, WaspObjectId o) { return Link(scene, o, &ObjectRecord::parent); }
WaspObjectId wasp_object_first_child(const WaspScene* scene, WaspObjectId o) { return Link(scene, o, &ObjectRecord::firstChild); }
WaspObjectId wasp_object_next_sibling(const WaspScene* scene, WaspObjectId o) { return Link(scene, o, &ObjectRecord::nextSibling); }

WaspObjectId wasp_scene_next_root(const WaspScene* scene, WaspObjectId previousRoot) {
    if (!scene) return WASP_NULL_OBJECT;
    if (previousRoot == WASP_NULL_OBJECT) return FromC(scene)->FirstRoot().Pack();
    return wasp_object_next_sibling(scene, previousRoot);
}

static const FieldInfo* FindObjectField(const WaspScene* scene, WaspObjectId object, const char* field, WaspResult& error) {
    const ObjectRecord* rec = FromC(scene)->Record(Id(object));
    if (!rec) { error = Fail(WASP_ERROR_INVALID_HANDLE, "object is not alive"); return nullptr; }
    const FieldInfo* info = rec->type->FindField(field);
    if (!info) { error = Fail(WASP_ERROR_NOT_FOUND, "no such field on this object type"); return nullptr; }
    return info;
}

WaspResult wasp_object_get(const WaspScene* scene, WaspObjectId object, const char* field, WaspValue* outValue) {
    WASP_CHECK_ARG(scene && field && outValue);
    WaspResult error = WASP_OK;
    const FieldInfo* info = FindObjectField(scene, object, field, error);
    return info ? Report(FromC(scene)->GetField(Id(object), *info, *AsValue(outValue))) : error;
}

WaspResult wasp_object_set(WaspScene* scene, WaspObjectId object, const char* field, const WaspValue* value) {
    WASP_CHECK_ARG(scene && field && value);
    WaspResult error = WASP_OK;
    const FieldInfo* info = FindObjectField(scene, object, field, error);
    return info ? Report(FromC(scene)->SetField(Id(object), *info, *AsValue(value))) : error;
}

WaspResult wasp_object_get_field(const WaspScene* scene, WaspObjectId object, const WaspField* field, WaspValue* outValue) {
    WASP_CHECK_ARG(scene && field && outValue);
    return Report(FromC(scene)->GetField(Id(object), *FromC(field), *AsValue(outValue)));
}

WaspResult wasp_object_set_field(WaspScene* scene, WaspObjectId object, const WaspField* field, const WaspValue* value) {
    WASP_CHECK_ARG(scene && field && value);
    return Report(FromC(scene)->SetField(Id(object), *FromC(field), *AsValue(value)));
}

WaspResult wasp_object_call(WaspScene* scene, WaspObjectId object, const char* method, const WaspValue* args,
                            uint32_t argCount, WaspValue* outReturn) {
    WASP_CHECK_ARG(scene && method && (args || argCount == 0));
    const ObjectRecord* rec = FromC(scene)->Record(Id(object));
    if (!rec) return Fail(WASP_ERROR_INVALID_HANDLE, "object is not alive");
    const MethodInfo* info = rec->type->FindMethod(method);
    if (!info) return Fail(WASP_ERROR_NOT_FOUND, "no such method on this object type");
    Value ret;
    const std::span<const Value> argSpan(AsValue(args), argCount);
    const Result r = FromC(scene)->CallMethod(Id(object), *info, argSpan, ret);
    if (outReturn) *outReturn = ret;
    return Report(r);
}

// ---- reflection -----------------------------------------------------------

uint32_t wasp_type_count(const WaspEngine* engine) { return engine ? FromC(engine)->Types().Count() : 0; }
const WaspType* wasp_type_at(const WaspEngine* engine, uint32_t index) { return engine ? ToC(FromC(engine)->Types().At(index)) : nullptr; }
const WaspType* wasp_type_find(const WaspEngine* engine, const char* name) {
    return engine && name ? ToC(FromC(engine)->Types().Find(name)) : nullptr;
}
const char* wasp_type_name(const WaspType* type) { return type ? FromC(type)->Name().c_str() : nullptr; }
const WaspType* wasp_type_parent(const WaspType* type) { return type ? ToC(FromC(type)->Parent()) : nullptr; }
WaspCapabilities wasp_type_capabilities(const WaspType* type) { return type ? FromC(type)->Caps() : 0; }
int wasp_type_is_abstract(const WaspType* type) { return type && FromC(type)->IsAbstract() ? 1 : 0; }
int wasp_type_is_a(const WaspType* type, const WaspType* base) { return type && base && FromC(type)->IsA(FromC(base)) ? 1 : 0; }

uint32_t wasp_type_field_count(const WaspType* type) { return type ? static_cast<uint32_t>(FromC(type)->Fields().size()) : 0; }
const WaspField* wasp_type_field_at(const WaspType* type, uint32_t index) {
    return type && index < FromC(type)->Fields().size() ? ToC(FromC(type)->Fields()[index]) : nullptr;
}
const WaspField* wasp_type_find_field(const WaspType* type, const char* name) {
    return type && name ? ToC(FromC(type)->FindField(name)) : nullptr;
}
const char* wasp_field_name(const WaspField* field) { return field ? FromC(field)->name.c_str() : nullptr; }
WaspValueType wasp_field_value_type(const WaspField* field) {
    return field ? static_cast<WaspValueType>(FromC(field)->type) : WASP_VALUE_NONE;
}
uint32_t wasp_field_flags(const WaspField* field) {
    if (!field) return 0;
    uint32_t flags = static_cast<uint32_t>(FromC(field)->flags);
    if (FromC(field)->IsReadOnly()) flags |= WASP_FIELD_READ_ONLY;
    return flags;
}
const char* wasp_field_tooltip(const WaspField* field) { return field ? FromC(field)->meta.tooltip.c_str() : nullptr; }

uint32_t wasp_type_method_count(const WaspType* type) { return type ? static_cast<uint32_t>(FromC(type)->Methods().size()) : 0; }
const WaspMethod* wasp_type_method_at(const WaspType* type, uint32_t index) {
    return type && index < FromC(type)->Methods().size() ? ToC(FromC(type)->Methods()[index]) : nullptr;
}
const WaspMethod* wasp_type_find_method(const WaspType* type, const char* name) {
    return type && name ? ToC(FromC(type)->FindMethod(name)) : nullptr;
}
const char* wasp_method_name(const WaspMethod* method) { return method ? FromC(method)->name.c_str() : nullptr; }
WaspValueType wasp_method_return_type(const WaspMethod* method) {
    return method ? static_cast<WaspValueType>(FromC(method)->returnType) : WASP_VALUE_NONE;
}
uint32_t wasp_method_param_count(const WaspMethod* method) {
    return method ? static_cast<uint32_t>(FromC(method)->params.size()) : 0;
}
const char* wasp_method_param_name(const WaspMethod* method, uint32_t index) {
    return method && index < FromC(method)->params.size() ? FromC(method)->params[index].name.c_str() : nullptr;
}
WaspValueType wasp_method_param_type(const WaspMethod* method, uint32_t index) {
    return method && index < FromC(method)->params.size() ? static_cast<WaspValueType>(FromC(method)->params[index].type)
                                                          : WASP_VALUE_NONE;
}

// ---- behaviors ------------------------------------------------------------

WaspResult wasp_behavior_register(WaspEngine* engine, const WaspBehaviorDesc* desc, const WaspBehaviorType** outBehavior) {
    WASP_CHECK_ARG(engine && desc);
    const BehaviorInfo* info = nullptr;
    const Result r = FromC(engine)->Behaviors().Register(*desc, &info);
    if (outBehavior) *outBehavior = r ? ToC(info) : nullptr;
    return Report(r);
}

const WaspBehaviorType* wasp_behavior_find(const WaspEngine* engine, const char* name) {
    return engine && name ? ToC(FromC(engine)->Behaviors().Find(name)) : nullptr;
}
uint32_t wasp_behavior_count(const WaspEngine* engine) { return engine ? FromC(engine)->Behaviors().Count() : 0; }
const WaspBehaviorType* wasp_behavior_at(const WaspEngine* engine, uint32_t index) {
    return engine ? ToC(FromC(engine)->Behaviors().At(index)) : nullptr;
}
const char* wasp_behavior_name(const WaspBehaviorType* behavior) { return behavior ? FromC(behavior)->name.c_str() : nullptr; }
const char* wasp_behavior_language(const WaspBehaviorType* behavior) {
    return behavior ? FromC(behavior)->language.c_str() : nullptr;
}
WaspResult wasp_prefab_instantiate(WaspScene* scene, const char* path, WaspObjectId parent, WaspObjectId* outRoot) {
    WASP_CHECK_ARG(scene && path && outRoot);
    *outRoot = WASP_NULL_OBJECT;
    ObjectId root;
    if (Result r = InstantiatePrefab(*FromC(scene), path, Id(parent), root); !r.IsOk()) return Report(r);
    *outRoot = root.Pack();
    return WASP_OK;
}

WaspResult wasp_prefab_create(WaspScene* scene, WaspObjectId root, const char* path) {
    WASP_CHECK_ARG(scene && path);
    return Report(CreatePrefab(*FromC(scene), Id(root), path));
}

WaspResult wasp_prefab_apply(WaspScene* scene, WaspObjectId instanceRoot) {
    WASP_CHECK_ARG(scene);
    return Report(ApplyPrefabInstance(*FromC(scene), Id(instanceRoot)));
}

WaspResult wasp_prefab_revert(WaspScene* scene, WaspObjectId object, const char* field) {
    WASP_CHECK_ARG(scene);
    return Report(RevertPrefabOverride(*FromC(scene), Id(object), field ? field : ""));
}

WaspResult wasp_prefab_unpack(WaspScene* scene, WaspObjectId instanceRoot) {
    WASP_CHECK_ARG(scene);
    return Report(UnpackPrefabInstance(*FromC(scene), Id(instanceRoot)));
}

WaspObjectId wasp_prefab_instance_root(const WaspScene* scene, WaspObjectId object) {
    return scene ? PrefabInstanceRootOf(*FromC(scene), Id(object)).Pack() : WASP_NULL_OBJECT;
}

int wasp_prefab_is_override(const WaspScene* scene, WaspObjectId object, const char* field) {
    return scene && field && IsPrefabOverride(*FromC(scene), Id(object), field) ? 1 : 0;
}

int wasp_behavior_can_attach(const WaspBehaviorType* behavior, const WaspType* type) {
    return behavior && type && CanAttach(*FromC(behavior), *FromC(type)) ? 1 : 0;
}

WaspResult wasp_object_add_behavior(WaspScene* scene, WaspObjectId object, const WaspBehaviorType* behavior) {
    WASP_CHECK_ARG(scene && behavior);
    return Report(FromC(scene)->AddBehavior(Id(object), *FromC(behavior)));
}

WaspResult wasp_object_remove_behavior(WaspScene* scene, WaspObjectId object, uint32_t behaviorIndex) {
    WASP_CHECK_ARG(scene);
    return Report(FromC(scene)->RemoveBehavior(Id(object), behaviorIndex));
}

uint32_t wasp_object_behavior_count(const WaspScene* scene, WaspObjectId object) {
    return scene ? FromC(scene)->BehaviorCount(Id(object)) : 0;
}

const WaspBehaviorType* wasp_object_behavior_at(const WaspScene* scene, WaspObjectId object, uint32_t behaviorIndex) {
    return scene ? ToC(FromC(scene)->BehaviorAt(Id(object), behaviorIndex)) : nullptr;
}

WaspResult wasp_object_behavior_get(const WaspScene* scene, WaspObjectId object, uint32_t behaviorIndex,
                                    const char* property, WaspValue* outValue) {
    WASP_CHECK_ARG(scene && property && outValue);
    return Report(FromC(scene)->GetBehaviorProperty(Id(object), behaviorIndex, property, *AsValue(outValue)));
}

WaspResult wasp_object_behavior_set(WaspScene* scene, WaspObjectId object, uint32_t behaviorIndex,
                                    const char* property, const WaspValue* value) {
    WASP_CHECK_ARG(scene && property && value);
    return Report(FromC(scene)->SetBehaviorProperty(Id(object), behaviorIndex, property, *AsValue(value)));
}

// ---- scripting ------------------------------------------------------------

WaspResult wasp_script_register_language(WaspEngine* engine, const WaspScriptLanguageDesc* desc) {
    WASP_CHECK_ARG(engine && desc);
    return Report(FromC(engine)->Scripts().RegisterLanguage(*desc));
}

uint32_t wasp_script_language_count(const WaspEngine* engine) {
    return engine ? FromC(engine)->Scripts().LanguageCount() : 0;
}

const char* wasp_script_language_name(const WaspEngine* engine, uint32_t index) {
    return engine ? FromC(engine)->Scripts().LanguageName(index) : nullptr;
}

WaspResult wasp_script_load_file(WaspEngine* engine, const char* path) {
    WASP_CHECK_ARG(engine && path);
    return Report(FromC(engine)->Scripts().LoadFile(path));
}
