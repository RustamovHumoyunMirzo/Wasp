// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
// Implementation of the stable C ABI (wasp.h / wasp_script.h).
// Every function validates its inputs and never lets a C++ failure escape:
// errors become WaspResult + wasp_last_error().
#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>
#include <wasp/wasp.h>
#include <wasp/wasp_platform.h>
#include <wasp/wasp_script.h>

#include "Internal/CHandles.h"
#include "Platform/PlatformContext.h"

#include <string>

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
    WASP_CHECK_ARG(desc && outEngine);
    *outEngine = nullptr;
    if (desc->apiVersion != WASP_API_VERSION) return Fail(WASP_ERROR_VERSION_MISMATCH, "host built against another WASP_API_VERSION");
    if (desc->logCallback) SetLogSink(desc->logCallback, desc->logUserData);

    EngineConfig config;
    if (desc->appName) config.appName = desc->appName;
    if (desc->pluginDirectory) config.pluginDirectory = desc->pluginDirectory;
    config.renderBackend = desc->renderBackend;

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
