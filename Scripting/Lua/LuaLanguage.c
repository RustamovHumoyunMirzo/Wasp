/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * WaspScriptLua - Lua 5.4 scripting (ADR 0026). Plain C on the stable C ABI only.
 *
 * - ONE generic binding: an engine object is a proxy (scene, id). Fields and
 *   methods are found through reflection (wasp_type_find_field/method), so every
 *   engine type, including game-module types, works without binding code.
 * - wasp.behavior(name, declaration) registers a behavior; its methods
 *   (onStart, onUpdate, onDestroy) and declared properties come from the script.
 * - Script files are watched: a changed file is re-run and the behaviors it
 *   defines get their new methods in place (running instances keep their state).
 *
 * Lua reports errors with longjmp, so this file is C: no destructors to skip.
 * Every call from the engine into Lua goes through lua_pcall; errors are logged
 * with the script's file and line and never cross the C ABI.
 * See Scripting/Lua/README.md for the script-side API.
 */
#include <wasp/wasp_script.h>

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#    if !defined(WIN32_LEAN_AND_MEAN)
#        define WIN32_LEAN_AND_MEAN
#    endif
#    include <windows.h>
#    include <sys/stat.h>
#    include <sys/types.h>
#else
#    include <sys/stat.h>
#endif

#include "LuaPrelude.h" /* generated: kLuaPrelude, kLuaPreludeSize */

#define OBJECT_MT "wasp.Object"
#define SCENE_MT "wasp.Scene"
#define MAX_CALL_ARGS 8
#define POLL_SECONDS 0.5

/* ---- plugin state ------------------------------------------------------------ */

typedef struct LuaVm LuaVm;
typedef struct BehaviorClass BehaviorClass;

typedef struct PropertyInfo {
    BehaviorClass* owner;
    char* name;
    char* tooltip;
    WaspValueType type;
} PropertyInfo;

struct BehaviorClass {
    LuaVm* vm;
    char* name;
    char* file;       /* script that defines it */
    int classRef;     /* class table (instance metatable)   */
    int defaultsRef;  /* property name -> default value     */
    PropertyInfo* properties;
    WaspPropertyDesc* descs;
    uint32_t propertyCount;
    char** allowedTypes;
    uint32_t allowedTypeCount;
    uint32_t generation; /* bumped when its script reloads */
    BehaviorClass* next;
};

typedef struct Instance {
    BehaviorClass* cls;
    int ref;     /* instance table */
    int failed;          /* a callback raised an error: skipped until the script reloads */
    uint32_t generation; /* class generation when it failed */
} Instance;

typedef struct ScriptFile {
    char* path;
    long long stamp; /* modification time + size, 0 if unknown */
} ScriptFile;

struct LuaVm {
    WaspEngine* engine;
    lua_State* L;
    int mtRefs[5]; /* vec2, vec3, vec4, quat, color metatables */
    int instancesRef; /* owner id -> array of instance tables  */
    BehaviorClass* classes;
    ScriptFile* files;
    uint32_t fileCount, fileCapacity;
    const char* loadingFile; /* set while a file runs: wasp.behavior is allowed */
    BehaviorClass* pending;  /* being built by wasp.behavior; freed if it raises */
    double pollTimer;
    LuaVm* next;
};

static LuaVm* g_vms = NULL;

static char* CopyString(const char* s) {
    const size_t n = strlen(s) + 1;
    char* copy = (char*)malloc(n);
    if (copy) memcpy(copy, s, n);
    return copy;
}

static void Log(LuaVm* vm, WaspLogLevel level, const char* format, ...) {
    char message[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    wasp_log(vm->engine, level, message);
}

static LuaVm* FindVm(const WaspEngine* engine) {
    LuaVm* vm = g_vms;
    while (vm && vm->engine != engine) vm = vm->next;
    return vm;
}

/* The VM of the running Lua code (stored in the registry). */
static LuaVm* VmOf(lua_State* L) {
    LuaVm* vm;
    lua_getfield(L, LUA_REGISTRYINDEX, "wasp.vm");
    vm = (LuaVm*)lua_touserdata(L, -1);
    lua_pop(L, 1);
    return vm;
}

/* ---- files ------------------------------------------------------------------ */

#if defined(_WIN32)
static wchar_t* Widen(const char* utf8) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    wchar_t* wide = n > 0 ? (wchar_t*)malloc((size_t)n * sizeof(wchar_t)) : NULL;
    if (wide) MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, n);
    return wide;
}
#endif

static long long FileStamp(const char* path) {
#if defined(_WIN32)
    struct _stat64 st;
    wchar_t* wide = Widen(path);
    int r = -1;
    memset(&st, 0, sizeof(st));
    if (wide) r = _wstat64(wide, &st);
    free(wide);
#else
    struct stat st;
    int r;
    memset(&st, 0, sizeof(st));
    r = stat(path, &st);
#endif
    if (r != 0) return 0;
    return (long long)st.st_mtime * 1000003LL + (long long)st.st_size;
}

/* Reads a whole file (UTF-8 path); NULL if it cannot. */
static char* ReadWholeFile(const char* path, size_t* outSize) {
    FILE* file;
    char* data = NULL;
    long size;
#if defined(_WIN32)
    wchar_t* wide = Widen(path);
    file = wide ? _wfopen(wide, L"rb") : NULL;
    free(wide);
#else
    file = fopen(path, "rb");
#endif
    if (!file) return NULL;
    if (fseek(file, 0, SEEK_END) == 0 && (size = ftell(file)) >= 0 && fseek(file, 0, SEEK_SET) == 0) {
        data = (char*)malloc((size_t)size + 1);
        if (data && fread(data, 1, (size_t)size, file) != (size_t)size) {
            free(data);
            data = NULL;
        }
        if (data) *outSize = (size_t)size;
    }
    fclose(file);
    return data;
}

/* ---- values ------------------------------------------------------------------- */

static const char* const kVectorKeys[5][4] = {
    {"x", "y", NULL, NULL}, {"x", "y", "z", NULL}, {"x", "y", "z", "w"}, {"x", "y", "z", "w"}, {"r", "g", "b", "a"}};

static int VectorIndex(WaspValueType type) {
    switch (type) {
    case WASP_VALUE_VEC2: return 0;
    case WASP_VALUE_VEC3: return 1;
    case WASP_VALUE_VEC4: return 2;
    case WASP_VALUE_QUAT: return 3;
    case WASP_VALUE_COLOR: return 4;
    default: return -1;
    }
}
static int VectorSize(int index) { return index == 0 ? 2 : index == 1 ? 3 : 4; }

static const char* TypeName(WaspValueType type) {
    static const char* const names[] = {"none", "bool", "int", "float", "vec2", "vec3",
                                        "vec4", "quat", "color", "string", "object"};
    return (unsigned)type < sizeof(names) / sizeof(names[0]) ? names[type] : "unknown";
}

static void PushObject(lua_State* L, WaspScene* scene, WaspObjectId id) {
    if (!scene || id == WASP_NULL_OBJECT) {
        lua_pushnil(L);
        return;
    }
    {
        WaspObjectId* ref = (WaspObjectId*)lua_newuserdatauv(L, sizeof(WaspScene*) + sizeof(WaspObjectId), 0);
        memcpy(ref, &id, sizeof(id));
        memcpy((char*)ref + sizeof(id), &scene, sizeof(scene));
        luaL_setmetatable(L, OBJECT_MT);
    }
}

typedef struct ObjectRef {
    WaspObjectId id;
    WaspScene* scene;
} ObjectRef;

static ObjectRef ToObjectRef(lua_State* L, int index) {
    ObjectRef ref = {WASP_NULL_OBJECT, NULL};
    const char* data = (const char*)luaL_testudata(L, index, OBJECT_MT);
    if (data) {
        memcpy(&ref.id, data, sizeof(ref.id));
        memcpy(&ref.scene, data + sizeof(ref.id), sizeof(ref.scene));
    }
    return ref;
}

static void PushScene(lua_State* L, WaspScene* scene) {
    WaspScene** p = (WaspScene**)lua_newuserdatauv(L, sizeof(WaspScene*), 0);
    *p = scene;
    luaL_setmetatable(L, SCENE_MT);
}

/* Engine value -> Lua (objects need the scene they live in). */
static void PushValue(LuaVm* vm, lua_State* L, const WaspValue* v, WaspScene* scene) {
    const int vector = VectorIndex(v->type);
    if (vector >= 0) {
        int i;
        lua_createtable(L, 0, 4);
        for (i = 0; i < VectorSize(vector); ++i) {
            lua_pushnumber(L, (lua_Number)v->as.vec[i]);
            lua_setfield(L, -2, kVectorKeys[vector][i]);
        }
        lua_rawgeti(L, LUA_REGISTRYINDEX, vm->mtRefs[vector]);
        lua_setmetatable(L, -2);
        return;
    }
    switch (v->type) {
    case WASP_VALUE_BOOL: lua_pushboolean(L, v->as.boolean != 0); break;
    case WASP_VALUE_INT: lua_pushinteger(L, (lua_Integer)v->as.integer); break;
    case WASP_VALUE_FLOAT: lua_pushnumber(L, (lua_Number)v->as.number); break;
    case WASP_VALUE_STRING: lua_pushlstring(L, v->as.string.data ? v->as.string.data : "", v->as.string.length); break;
    case WASP_VALUE_OBJECT: PushObject(L, scene, v->as.object); break;
    default: lua_pushnil(L); break;
    }
}

/* Lua value at 'index' -> engine value of 'type'. Never raises (raw table
 * access only); returns NULL or a reason. Strings point into the Lua string,
 * which must stay referenced while the value is used. */
static const char* ToValue(lua_State* L, int index, WaspValueType type, WaspValue* out) {
    const int vector = VectorIndex(type);
    const int luaType = lua_type(L, index);
    memset(out, 0, sizeof(*out));
    out->type = type;
    index = lua_absindex(L, index);
    if (vector >= 0) {
        int i;
        if (luaType != LUA_TTABLE) return "expected a table";
        for (i = 0; i < VectorSize(vector); ++i) {
            int isNumber = 0;
            lua_Number n;
            lua_pushstring(L, kVectorKeys[vector][i]);
            if (lua_rawget(L, index) == LUA_TNIL) {
                lua_pop(L, 1);
                lua_rawgeti(L, index, i + 1);
            }
            n = lua_tonumberx(L, -1, &isNumber);
            if (lua_isnil(L, -1) && (type == WASP_VALUE_COLOR && i == 3)) n = 1, isNumber = 1; /* alpha defaults to 1 */
            lua_pop(L, 1);
            if (!isNumber) return "expected numeric components";
            out->as.vec[i] = (float)n;
        }
        return NULL;
    }
    switch (type) {
    case WASP_VALUE_BOOL:
        if (luaType != LUA_TBOOLEAN) return "expected a boolean";
        out->as.boolean = lua_toboolean(L, index);
        return NULL;
    case WASP_VALUE_INT: {
        int isInteger = 0;
        if (luaType != LUA_TNUMBER) return "expected an integer";
        out->as.integer = (int64_t)lua_tointegerx(L, index, &isInteger);
        return isInteger ? NULL : "expected an integer (number has a fraction)";
    }
    case WASP_VALUE_FLOAT:
        if (luaType != LUA_TNUMBER) return "expected a number";
        out->as.number = (double)lua_tonumber(L, index);
        return NULL;
    case WASP_VALUE_STRING:
        if (luaType != LUA_TSTRING) return "expected a string";
        out->as.string.data = lua_tolstring(L, index, &out->as.string.length);
        return NULL;
    case WASP_VALUE_OBJECT:
        if (luaType == LUA_TNIL) return NULL;
        if (!luaL_testudata(L, index, OBJECT_MT)) return "expected an engine object or nil";
        out->as.object = ToObjectRef(L, index).id;
        return NULL;
    default: return "unsupported value type";
    }
}

/* Same, raising a Lua error that names what was being converted. */
static void CheckValue(lua_State* L, int index, WaspValueType type, WaspValue* out, const char* what) {
    const char* why = ToValue(L, index, type, out);
    if (why) luaL_error(L, "%s: %s (%s), got %s", what, why, TypeName(type), luaL_typename(L, index));
}

/* ---- object proxy ------------------------------------------------------------- */

static ObjectRef CheckObject(lua_State* L, int index) {
    ObjectRef ref;
    luaL_checkudata(L, index, OBJECT_MT);
    ref = ToObjectRef(L, index);
    return ref;
}

static const WaspType* AliveType(lua_State* L, ObjectRef ref) {
    const WaspType* type = wasp_object_type(ref.scene, ref.id);
    if (!type) luaL_error(L, "engine object %I is no longer alive", (lua_Integer)ref.id);
    return type;
}

static int ObjectMethodCall(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    const char* name = lua_tostring(L, lua_upvalueindex(1));
    const WaspType* type = AliveType(L, ref);
    const WaspMethod* method = wasp_type_find_method(type, name);
    WaspValue args[MAX_CALL_ARGS], result;
    uint32_t i, count;
    if (!method) return luaL_error(L, "%s has no method '%s'", wasp_type_name(type), name);
    count = wasp_method_param_count(method);
    if (count > MAX_CALL_ARGS) return luaL_error(L, "%s.%s: too many parameters", wasp_type_name(type), name);
    if ((uint32_t)(lua_gettop(L) - 1) != count)
        return luaL_error(L, "%s.%s expects %d argument(s), got %d", wasp_type_name(type), name, (int)count, lua_gettop(L) - 1);
    for (i = 0; i < count; ++i) {
        char what[160];
        snprintf(what, sizeof(what), "%s.%s argument '%s'", wasp_type_name(type), name, wasp_method_param_name(method, i));
        CheckValue(L, (int)i + 2, wasp_method_param_type(method, i), &args[i], what);
    }
    memset(&result, 0, sizeof(result));
    if (wasp_object_call(ref.scene, ref.id, name, args, count, &result) != WASP_OK)
        return luaL_error(L, "%s.%s: %s", wasp_type_name(type), name, wasp_last_error());
    if (result.type == WASP_VALUE_NONE) return 0;
    PushValue(VmOf(L), L, &result, ref.scene);
    return 1;
}

static int ObjectIndex(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    const char* key = luaL_checkstring(L, 2);
    const WaspType* type = wasp_object_type(ref.scene, ref.id);
    if (type) {
        const WaspField* field = wasp_type_find_field(type, key);
        if (field && !(wasp_field_flags(field) & WASP_FIELD_NO_SCRIPT)) {
            WaspValue value;
            if (wasp_object_get_field(ref.scene, ref.id, field, &value) != WASP_OK)
                return luaL_error(L, "%s.%s: %s", wasp_type_name(type), key, wasp_last_error());
            PushValue(VmOf(L), L, &value, ref.scene);
            return 1;
        }
        if (field) return luaL_error(L, "%s.%s is not reachable from scripts", wasp_type_name(type), key);
        if (wasp_type_find_method(type, key)) {
            lua_pushstring(L, key);
            lua_pushcclosure(L, ObjectMethodCall, 1);
            return 1;
        }
    }
    /* Helpers (isAlive, children, ...): after reflected names, so engine types win. */
    luaL_getmetatable(L, OBJECT_MT);
    lua_getfield(L, -1, "helpers");
    if (lua_getfield(L, -1, key) != LUA_TNIL) return 1;
    if (!type) return luaL_error(L, "engine object %I is no longer alive", (lua_Integer)ref.id);
    return luaL_error(L, "%s has no field or method '%s'", wasp_type_name(type), key);
}

static int ObjectNewIndex(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    const char* key = luaL_checkstring(L, 2);
    const WaspType* type = AliveType(L, ref);
    const WaspField* field = wasp_type_find_field(type, key);
    WaspValue value;
    char what[160];
    if (!field) return luaL_error(L, "%s has no field '%s'", wasp_type_name(type), key);
    if (wasp_field_flags(field) & WASP_FIELD_NO_SCRIPT) return luaL_error(L, "%s.%s is not reachable from scripts", wasp_type_name(type), key);
    if (wasp_field_flags(field) & WASP_FIELD_READ_ONLY) return luaL_error(L, "%s.%s is read-only", wasp_type_name(type), key);
    snprintf(what, sizeof(what), "%s.%s", wasp_type_name(type), key);
    CheckValue(L, 3, wasp_field_value_type(field), &value, what);
    if (wasp_object_set_field(ref.scene, ref.id, field, &value) != WASP_OK) return luaL_error(L, "%s: %s", what, wasp_last_error());
    return 0;
}

static int ObjectEq(lua_State* L) {
    const ObjectRef a = ToObjectRef(L, 1), b = ToObjectRef(L, 2);
    lua_pushboolean(L, a.id == b.id && a.scene == b.scene);
    return 1;
}

static int ObjectToString(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    const WaspType* type = wasp_object_type(ref.scene, ref.id);
    WaspValue name;
    if (!type) {
        lua_pushfstring(L, "Object(dead %I)", (lua_Integer)ref.id);
        return 1;
    }
    if (wasp_object_get(ref.scene, ref.id, "name", &name) == WASP_OK && name.type == WASP_VALUE_STRING)
        lua_pushfstring(L, "%s(\"%s\")", wasp_type_name(type), lua_pushlstring(L, name.as.string.data, name.as.string.length));
    else
        lua_pushfstring(L, "%s(%I)", wasp_type_name(type), (lua_Integer)ref.id);
    return 1;
}

static int HelperIsAlive(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    lua_pushboolean(L, wasp_object_is_alive(ref.scene, ref.id) != 0);
    return 1;
}
static int HelperDestroy(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    wasp_object_destroy(ref.scene, ref.id); /* deferred during a tick */
    return 0;
}
static int HelperTypeName(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    lua_pushstring(L, wasp_type_name(AliveType(L, ref)));
    return 1;
}
static int HelperIsA(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    const WaspType* base = wasp_type_find(VmOf(L)->engine, luaL_checkstring(L, 2));
    lua_pushboolean(L, base && wasp_type_is_a(AliveType(L, ref), base));
    return 1;
}
static int HelperParent(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    AliveType(L, ref);
    PushObject(L, ref.scene, wasp_object_parent(ref.scene, ref.id));
    return 1;
}
static int HelperSetParent(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    const ObjectRef parent = lua_isnoneornil(L, 2) ? (ObjectRef){WASP_NULL_OBJECT, ref.scene} : CheckObject(L, 2);
    if (parent.scene != ref.scene) return luaL_error(L, "setParent: objects are in different scenes");
    if (wasp_object_set_parent(ref.scene, ref.id, parent.id) != WASP_OK) return luaL_error(L, "setParent: %s", wasp_last_error());
    return 0;
}
static int HelperChildren(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    WaspObjectId child;
    lua_Integer n = 0;
    AliveType(L, ref);
    lua_newtable(L);
    for (child = wasp_object_first_child(ref.scene, ref.id); child != WASP_NULL_OBJECT;
         child = wasp_object_next_sibling(ref.scene, child)) {
        PushObject(L, ref.scene, child);
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}
static int HelperScene(lua_State* L) {
    PushScene(L, CheckObject(L, 1).scene);
    return 1;
}
static int HelperId(lua_State* L) {
    lua_pushinteger(L, (lua_Integer)CheckObject(L, 1).id);
    return 1;
}

/* The Lua instance table of the first behavior named 'name' on the object, or nil. */
static int HelperBehavior(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    const char* name = luaL_checkstring(L, 2);
    LuaVm* vm = VmOf(L);
    lua_Integer i, n;
    lua_rawgeti(L, LUA_REGISTRYINDEX, vm->instancesRef);
    if (lua_rawgeti(L, -1, (lua_Integer)ref.id) != LUA_TTABLE) {
        lua_pushnil(L);
        return 1;
    }
    n = (lua_Integer)lua_rawlen(L, -1);
    for (i = 1; i <= n; ++i) {
        lua_rawgeti(L, -1, i);
        if (lua_getmetatable(L, -1)) {
            lua_getfield(L, -1, "__name");
            if (lua_isstring(L, -1) && strcmp(lua_tostring(L, -1), name) == 0) {
                lua_pop(L, 2);
                return 1;
            }
            lua_pop(L, 2);
        }
        lua_pop(L, 1);
    }
    lua_pushnil(L);
    return 1;
}

static int HelperAddBehavior(lua_State* L) {
    const ObjectRef ref = CheckObject(L, 1);
    const char* name = luaL_checkstring(L, 2);
    const WaspBehaviorType* behavior = wasp_behavior_find(VmOf(L)->engine, name);
    if (!behavior) return luaL_error(L, "addBehavior: no behavior named '%s'", name);
    if (wasp_object_add_behavior(ref.scene, ref.id, behavior) != WASP_OK) return luaL_error(L, "addBehavior: %s", wasp_last_error());
    lua_settop(L, 2);
    return HelperBehavior(L); /* the Lua instance, or nil for behaviors of other languages */
}

/* ---- scene proxy -------------------------------------------------------------- */

static WaspScene* CheckScene(lua_State* L, int index) { return *(WaspScene**)luaL_checkudata(L, index, SCENE_MT); }

static int SceneCreate(lua_State* L) {
    WaspScene* scene = CheckScene(L, 1);
    const char* typeName = luaL_checkstring(L, 2);
    const char* name = luaL_optstring(L, 3, typeName);
    WaspObjectId parent = WASP_NULL_OBJECT, created = WASP_NULL_OBJECT;
    if (!lua_isnoneornil(L, 4)) {
        const ObjectRef p = CheckObject(L, 4);
        if (p.scene != scene) return luaL_error(L, "create: the parent is in another scene");
        parent = p.id;
    }
    if (wasp_object_create(scene, typeName, name, parent, &created) != WASP_OK) return luaL_error(L, "create: %s", wasp_last_error());
    PushObject(L, scene, created);
    return 1;
}

static int SceneRoots(lua_State* L) {
    WaspScene* scene = CheckScene(L, 1);
    WaspObjectId root = WASP_NULL_OBJECT;
    lua_Integer n = 0;
    lua_newtable(L);
    while ((root = wasp_scene_next_root(scene, root)) != WASP_NULL_OBJECT) {
        PushObject(L, scene, root);
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

static WaspObjectId FindInTree(WaspScene* scene, WaspObjectId id, const char* name, size_t length) {
    WaspValue value;
    WaspObjectId child;
    if (wasp_object_get(scene, id, "name", &value) == WASP_OK && value.type == WASP_VALUE_STRING &&
        value.as.string.length == length && memcmp(value.as.string.data, name, length) == 0)
        return id;
    for (child = wasp_object_first_child(scene, id); child != WASP_NULL_OBJECT; child = wasp_object_next_sibling(scene, child)) {
        const WaspObjectId found = FindInTree(scene, child, name, length);
        if (found != WASP_NULL_OBJECT) return found;
    }
    return WASP_NULL_OBJECT;
}

/* The first object named 'name', depth first from the roots; nil if none. */
static int SceneFind(lua_State* L) {
    WaspScene* scene = CheckScene(L, 1);
    size_t length;
    const char* name = luaL_checklstring(L, 2, &length);
    WaspObjectId root = WASP_NULL_OBJECT;
    while ((root = wasp_scene_next_root(scene, root)) != WASP_NULL_OBJECT) {
        const WaspObjectId found = FindInTree(scene, root, name, length);
        if (found != WASP_NULL_OBJECT) {
            PushObject(L, scene, found);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

static int SceneEq(lua_State* L) {
    WaspScene** a = (WaspScene**)luaL_testudata(L, 1, SCENE_MT);
    WaspScene** b = (WaspScene**)luaL_testudata(L, 2, SCENE_MT);
    lua_pushboolean(L, a && b && *a == *b);
    return 1;
}

/* ---- behaviors ---------------------------------------------------------------- */

typedef struct CapabilityName {
    const char* name;
    WaspCapabilities bit;
} CapabilityName;

static const CapabilityName kCapabilities[] = {
    {"Transform", WASP_CAP_TRANSFORM}, {"Logic", WASP_CAP_LOGIC}, {"Camera", WASP_CAP_CAMERA},
    {"Renderable", WASP_CAP_RENDERABLE}, {"Physics", WASP_CAP_PHYSICS}, {"Gui", WASP_CAP_GUI},
    {"Text", WASP_CAP_TEXT}, {"Interactive", WASP_CAP_INTERACTIVE}, {"Audio", WASP_CAP_AUDIO},
};

static WaspValueType ParseTypeName(const char* name) {
    WaspValueType t;
    for (t = WASP_VALUE_BOOL; t < WASP_VALUE_COUNT_; t = (WaspValueType)(t + 1))
        if (strcmp(TypeName(t), name) == 0) return t;
    return WASP_VALUE_NONE;
}

/* The property type a default value implies, or NONE. */
static WaspValueType InferType(LuaVm* vm, lua_State* L, int index) {
    int i;
    switch (lua_type(L, index)) {
    case LUA_TBOOLEAN: return WASP_VALUE_BOOL;
    case LUA_TNUMBER: return lua_isinteger(L, index) ? WASP_VALUE_INT : WASP_VALUE_FLOAT;
    case LUA_TSTRING: return WASP_VALUE_STRING;
    case LUA_TTABLE:
        if (!lua_getmetatable(L, index)) return WASP_VALUE_NONE;
        for (i = 0; i < 5; ++i) {
            lua_rawgeti(L, LUA_REGISTRYINDEX, vm->mtRefs[i]);
            if (lua_rawequal(L, -1, -2)) {
                static const WaspValueType kTypes[5] = {WASP_VALUE_VEC2, WASP_VALUE_VEC3, WASP_VALUE_VEC4, WASP_VALUE_QUAT, WASP_VALUE_COLOR};
                lua_pop(L, 2);
                return kTypes[i];
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        return WASP_VALUE_NONE;
    default: return WASP_VALUE_NONE;
    }
}

/* Pushes a fresh copy of a default (vector tables are mutable). */
static void PushCopy(LuaVm* vm, lua_State* L, int index, WaspValueType type) {
    WaspValue value;
    if (VectorIndex(type) >= 0 && !ToValue(L, index, type, &value)) PushValue(vm, L, &value, NULL);
    else lua_pushvalue(L, index);
}

static int PushInstance(lua_State* L, const Instance* instance) {
    return lua_rawgeti(L, LUA_REGISTRYINDEX, instance->ref);
}

static int MessageHandler(lua_State* L) {
    const char* message = lua_tostring(L, 1);
    luaL_traceback(L, L, message ? message : "(error object is not a string)", 1);
    return 1;
}

/* Runs fn(L) in protected mode with 'context' as its light userdata argument. */
static int Protected(LuaVm* vm, lua_CFunction fn, void* context, const char* what) {
    lua_State* L = vm->L;
    int status;
    lua_pushcfunction(L, MessageHandler);
    lua_pushcfunction(L, fn);
    lua_pushlightuserdata(L, context);
    status = lua_pcall(L, 1, 0, -3);
    if (status != LUA_OK) {
        Log(vm, WASP_LOG_ERROR, "Lua: %s: %s", what, lua_tostring(L, -1));
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return status == LUA_OK;
}

typedef struct CreateContext {
    BehaviorClass* cls;
    WaspScene* scene;
    WaspObjectId owner;
    Instance* instance;
} CreateContext;

static int CreateBody(lua_State* L) {
    CreateContext* c = (CreateContext*)lua_touserdata(L, 1);
    BehaviorClass* cls = c->cls;
    uint32_t i;
    lua_newtable(L); /* instance */
    lua_rawgeti(L, LUA_REGISTRYINDEX, cls->defaultsRef);
    for (i = 0; i < cls->propertyCount; ++i) {
        lua_getfield(L, -1, cls->properties[i].name);
        PushCopy(cls->vm, L, -1, cls->properties[i].type);
        lua_setfield(L, -4, cls->properties[i].name);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    PushObject(L, c->scene, c->owner);
    lua_setfield(L, -2, "owner");
    PushScene(L, c->scene);
    lua_setfield(L, -2, "scene");
    lua_rawgeti(L, LUA_REGISTRYINDEX, cls->classRef);
    lua_setmetatable(L, -2);
    /* Track it by owner, for object:behavior(name). */
    lua_rawgeti(L, LUA_REGISTRYINDEX, cls->vm->instancesRef);
    if (lua_rawgeti(L, -1, (lua_Integer)c->owner) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_rawseti(L, -3, (lua_Integer)c->owner);
    }
    lua_pushvalue(L, -3);
    lua_rawseti(L, -2, (lua_Integer)lua_rawlen(L, -2) + 1);
    lua_pop(L, 2);
    c->instance->ref = luaL_ref(L, LUA_REGISTRYINDEX);
    return 0;
}

static void* BehaviorCreate(void* userData, WaspScene* scene, WaspObjectId owner) {
    BehaviorClass* cls = (BehaviorClass*)userData;
    CreateContext c;
    Instance* instance = (Instance*)calloc(1, sizeof(Instance));
    if (!instance) return NULL;
    instance->cls = cls;
    instance->ref = LUA_NOREF;
    c.cls = cls, c.scene = scene, c.owner = owner, c.instance = instance;
    if (!Protected(cls->vm, CreateBody, &c, cls->name)) {
        free(instance);
        return NULL;
    }
    return instance;
}

typedef struct OwnerContext {
    Instance* instance;
    WaspObjectId owner;
} OwnerContext;

static int ForgetBody(lua_State* L) {
    OwnerContext* c = (OwnerContext*)lua_touserdata(L, 1);
    lua_Integer i, n;
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->instance->cls->vm->instancesRef);
    if (lua_rawgeti(L, -1, (lua_Integer)c->owner) != LUA_TTABLE) return 0;
    PushInstance(L, c->instance);
    n = (lua_Integer)lua_rawlen(L, -2);
    for (i = 1; i <= n; ++i) {
        lua_rawgeti(L, -2, i);
        if (lua_rawequal(L, -1, -2)) {
            lua_pop(L, 1);
            for (; i < n; ++i) {
                lua_rawgeti(L, -2, i + 1);
                lua_rawseti(L, -3, i);
            }
            lua_pushnil(L);
            lua_rawseti(L, -3, n);
            break;
        }
        lua_pop(L, 1);
    }
    if (lua_rawlen(L, 3) == 0) {
        lua_pushnil(L);
        lua_rawseti(L, 2, (lua_Integer)c->owner);
    }
    return 0;
}

static void BehaviorDestroy(void* userData, void* instancePtr) {
    Instance* instance = (Instance*)instancePtr;
    (void)userData;
    if (!instance) return;
    luaL_unref(instance->cls->vm->L, LUA_REGISTRYINDEX, instance->ref);
    free(instance);
}

typedef struct CallContext {
    Instance* instance;
    const char* method;
    float deltaSeconds;
    int hasDelta;
} CallContext;

static int CallBody(lua_State* L) {
    CallContext* c = (CallContext*)lua_touserdata(L, 1);
    PushInstance(L, c->instance);
    if (lua_getfield(L, -1, c->method) != LUA_TFUNCTION) return 0; /* optional */
    lua_pushvalue(L, -2);
    if (c->hasDelta) lua_pushnumber(L, (lua_Number)c->deltaSeconds);
    lua_call(L, c->hasDelta ? 2 : 1, 0);
    return 0;
}

static void CallMethod(Instance* instance, WaspScene* scene, WaspObjectId owner, const char* method, float dt, int hasDelta) {
    CallContext c;
    char what[256];
    WaspValue name;
    if (!instance) return;
    if (instance->failed && instance->generation == instance->cls->generation) return;
    instance->failed = 0;
    c.instance = instance, c.method = method, c.deltaSeconds = dt, c.hasDelta = hasDelta;
    if (wasp_object_get(scene, owner, "name", &name) == WASP_OK && name.type == WASP_VALUE_STRING)
        snprintf(what, sizeof(what), "%s.%s on '%.*s'", instance->cls->name, method, (int)name.as.string.length, name.as.string.data);
    else
        snprintf(what, sizeof(what), "%s.%s", instance->cls->name, method);
    if (!Protected(instance->cls->vm, CallBody, &c, what)) {
        instance->failed = 1;
        instance->generation = instance->cls->generation;
        Log(instance->cls->vm, WASP_LOG_WARNING, "Lua: %s stopped after an error; it resumes when its script is reloaded", what);
    }
}

static void BehaviorStart(void* userData, void* instance, WaspScene* scene, WaspObjectId owner) {
    (void)userData;
    CallMethod((Instance*)instance, scene, owner, "onStart", 0.f, 0);
}
static void BehaviorUpdate(void* userData, void* instance, WaspScene* scene, WaspObjectId owner, float dt) {
    (void)userData;
    CallMethod((Instance*)instance, scene, owner, "onUpdate", dt, 1);
}
static void BehaviorOnDestroy(void* userData, void* instancePtr, WaspScene* scene, WaspObjectId owner) {
    Instance* instance = (Instance*)instancePtr;
    OwnerContext c;
    (void)userData;
    if (!instance) return;
    CallMethod(instance, scene, owner, "onDestroy", 0.f, 0);
    c.instance = instance, c.owner = owner;
    (void)Protected(instance->cls->vm, ForgetBody, &c, instance->cls->name);
}

typedef struct PropertyContext {
    const PropertyInfo* property;
    const Instance* instance;
    WaspValue* value;
    WaspResult result;
} PropertyContext;

/* String values point into the Lua string the instance table keeps. */
static int PropertyGetBody(lua_State* L) {
    PropertyContext* c = (PropertyContext*)lua_touserdata(L, 1);
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->instance->ref);
    lua_getfield(L, -1, c->property->name);
    c->result = ToValue(L, -1, c->property->type, c->value) ? WASP_ERROR_TYPE_MISMATCH : WASP_OK;
    if (c->property->type == WASP_VALUE_OBJECT && lua_isnil(L, -1)) c->value->as.object = WASP_NULL_OBJECT;
    return 0;
}

static WaspResult PropertyGet(void* userData, const void* instance, WaspValue* out) {
    const PropertyInfo* property = (const PropertyInfo*)userData;
    PropertyContext c;
    c.property = property, c.instance = (const Instance*)instance, c.value = out, c.result = WASP_ERROR_INTERNAL;
    if (!instance) return WASP_ERROR_INVALID_HANDLE;
    /* Strings point into the Lua string, which the instance table keeps alive. */
    if (!Protected(property->owner->vm, PropertyGetBody, &c, property->name)) return WASP_ERROR_INTERNAL;
    return c.result;
}

static int PropertySetBody(lua_State* L) {
    PropertyContext* c = (PropertyContext*)lua_touserdata(L, 1);
    WaspValue v = *c->value;
    WaspScene* scene = NULL;
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->instance->ref);
    /* Numbers convert between int and float; other types must match. */
    if (c->property->type == WASP_VALUE_FLOAT && v.type == WASP_VALUE_INT) v.type = WASP_VALUE_FLOAT, v.as.number = (double)c->value->as.integer;
    else if (c->property->type == WASP_VALUE_INT && v.type == WASP_VALUE_FLOAT) {
        v.type = WASP_VALUE_INT, v.as.integer = (int64_t)c->value->as.number;
        if ((double)v.as.integer != c->value->as.number) return 0; /* result stays TYPE_MISMATCH */
    }
    if (v.type != c->property->type) return 0;
    if (v.type == WASP_VALUE_OBJECT) {
        lua_getfield(L, -1, "owner");
        scene = ToObjectRef(L, -1).scene;
        lua_pop(L, 1);
    }
    PushValue(c->property->owner->vm, L, &v, scene);
    lua_setfield(L, -2, c->property->name);
    c->result = WASP_OK;
    return 0;
}

static WaspResult PropertySet(void* userData, void* instance, const WaspValue* value) {
    const PropertyInfo* property = (const PropertyInfo*)userData;
    PropertyContext c;
    if (!instance || !value) return WASP_ERROR_INVALID_ARGUMENT;
    c.property = property, c.instance = (const Instance*)instance, c.value = (WaspValue*)value, c.result = WASP_ERROR_TYPE_MISMATCH;
    if (!Protected(property->owner->vm, PropertySetBody, &c, property->name)) return WASP_ERROR_INTERNAL;
    return c.result;
}

static void FreeClass(BehaviorClass* cls) {
    uint32_t i;
    for (i = 0; i < cls->propertyCount; ++i) {
        free(cls->properties[i].name);
        free(cls->properties[i].tooltip);
    }
    for (i = 0; i < cls->allowedTypeCount; ++i) free(cls->allowedTypes[i]);
    free(cls->properties);
    free(cls->descs);
    free(cls->allowedTypes);
    free(cls->name);
    free(cls->file);
    free(cls);
}

/* Reads one property declaration (table at 'index'; 'name' may come from a map key). */
static void ReadProperty(lua_State* L, LuaVm* vm, BehaviorClass* cls, int index, const char* mapName, int defaults) {
    PropertyInfo* p = &cls->properties[cls->propertyCount++]; /* counted now: FreeClass frees it if we raise */
    const char* name = mapName;
    WaspValueType type = WASP_VALUE_NONE;
    int hasDefault;
    index = lua_absindex(L, index);
    if (lua_type(L, index) != LUA_TTABLE) { /* map shorthand: name = default */
        if (!name) luaL_error(L, "behavior '%s': property declarations are tables", cls->name);
        type = InferType(vm, L, index);
        if (type == WASP_VALUE_NONE) luaL_error(L, "behavior '%s': cannot tell the type of property '%s' from its default", cls->name, name);
        lua_pushvalue(L, index);
        hasDefault = 1;
        p->tooltip = CopyString("");
    } else {
        if (lua_getfield(L, index, "name") == LUA_TSTRING) name = lua_tostring(L, -1);
        lua_pop(L, 1);
        if (!name) luaL_error(L, "behavior '%s': a property has no name", cls->name);
        if (lua_getfield(L, index, "type") == LUA_TSTRING) {
            type = ParseTypeName(lua_tostring(L, -1));
            if (type == WASP_VALUE_NONE) luaL_error(L, "behavior '%s': property '%s' has unknown type '%s'", cls->name, name, lua_tostring(L, -1));
        }
        lua_pop(L, 1);
        lua_getfield(L, index, "tooltip");
        p->tooltip = CopyString(lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 1);
        lua_getfield(L, index, "default");
        hasDefault = !lua_isnil(L, -1);
        if (type == WASP_VALUE_NONE && hasDefault) type = InferType(vm, L, -1);
        if (type == WASP_VALUE_NONE) luaL_error(L, "behavior '%s': property '%s' needs a type or a default", cls->name, name);
    }
    if (strcmp(name, "owner") == 0 || strcmp(name, "scene") == 0)
        luaL_error(L, "behavior '%s': '%s' is reserved and cannot be a property", cls->name, name);
    if (hasDefault) {
        WaspValue check;
        const char* why = ToValue(L, -1, type, &check);
        if (why) luaL_error(L, "behavior '%s': default of property '%s': %s (%s)", cls->name, name, why, TypeName(type));
    } else {
        /* No default: false / 0 / "" / zero vector / nil object. */
        WaspValue zero;
        memset(&zero, 0, sizeof(zero));
        zero.type = type;
        if (type == WASP_VALUE_QUAT) zero.as.vec[3] = 1.f;
        if (type == WASP_VALUE_COLOR) zero.as.vec[0] = zero.as.vec[1] = zero.as.vec[2] = zero.as.vec[3] = 1.f;
        lua_pop(L, 1);
        PushValue(vm, L, &zero, NULL);
    }
    lua_setfield(L, defaults, name);
    p->owner = cls;
    p->name = CopyString(name);
    p->type = type;
}

static int CompareStrings(const void* a, const void* b) { return strcmp(*(const char* const*)a, *(const char* const*)b); }

/* Parses decl.properties into cls (array form keeps its order, map form is sorted). */
static void ReadProperties(lua_State* L, LuaVm* vm, BehaviorClass* cls, int decl) {
    int properties, defaults;
    lua_Integer count = 0;
    lua_newtable(L);
    defaults = lua_gettop(L);
    if (lua_getfield(L, decl, "properties") == LUA_TNIL) {
        lua_pop(L, 1);
        return;
    }
    properties = lua_gettop(L);
    luaL_checktype(L, properties, LUA_TTABLE);
    lua_pushnil(L);
    while (lua_next(L, properties)) {
        ++count;
        lua_pop(L, 1);
    }
    cls->properties = (PropertyInfo*)calloc((size_t)count + 1, sizeof(PropertyInfo));
    if (!cls->properties) luaL_error(L, "out of memory");
    if ((lua_Integer)lua_rawlen(L, properties) == count) {
        lua_Integer i;
        for (i = 1; i <= count; ++i) {
            lua_rawgeti(L, properties, i);
            ReadProperty(L, vm, cls, -1, NULL, defaults);
            lua_pop(L, 1);
        }
    } else {
        const char** names = (const char**)calloc((size_t)count, sizeof(char*));
        lua_Integer i = 0;
        if (!names) luaL_error(L, "out of memory");
        lua_pushnil(L);
        while (lua_next(L, properties)) {
            lua_pop(L, 1);
            if (lua_type(L, -1) != LUA_TSTRING) {
                free((void*)names);
                luaL_error(L, "behavior '%s': mix of named and listed properties", cls->name);
            }
            names[i++] = lua_tostring(L, -1); /* kept alive by the properties table */
        }
        qsort((void*)names, (size_t)count, sizeof(char*), CompareStrings);
        for (i = 0; i < count; ++i) {
            lua_getfield(L, properties, names[i]);
            ReadProperty(L, vm, cls, -1, names[i], defaults);
            lua_pop(L, 1);
        }
        free((void*)names);
    }
    lua_pop(L, 1); /* properties */
}

static int SamePropertyList(const BehaviorClass* a, const BehaviorClass* b) {
    uint32_t i;
    if (a->propertyCount != b->propertyCount) return 0;
    for (i = 0; i < a->propertyCount; ++i)
        if (strcmp(a->properties[i].name, b->properties[i].name) != 0 || a->properties[i].type != b->properties[i].type) return 0;
    return 1;
}

static BehaviorClass* FindClass(LuaVm* vm, const char* name) {
    BehaviorClass* cls = vm->classes;
    while (cls && strcmp(cls->name, name) != 0) cls = cls->next;
    return cls;
}

/* wasp.behavior(name [, declaration]) -> class table. */
static int LuaBehavior(lua_State* L) {
    LuaVm* vm = VmOf(L);
    const char* name = luaL_checkstring(L, 1);
    BehaviorClass* existing = FindClass(vm, name);
    BehaviorClass* cls;
    WaspBehaviorDesc desc;
    int decl;
    uint32_t i;
    if (lua_isnoneornil(L, 2)) {
        lua_settop(L, 1);
        lua_newtable(L);
    }
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    decl = 2;
    if (!vm->loadingFile) return luaL_error(L, "wasp.behavior('%s') must run while its script file loads", name);
    if (existing && strcmp(existing->file, vm->loadingFile) != 0)
        return luaL_error(L, "behavior '%s' is already defined in %s", name, existing->file);
    if (!existing && wasp_behavior_find(vm->engine, name))
        return luaL_error(L, "behavior '%s' already exists (another language or native code)", name);

    if (vm->pending) { /* an earlier declaration raised inside a pcall in the script */
        FreeClass(vm->pending);
        vm->pending = NULL;
    }
    cls = (BehaviorClass*)calloc(1, sizeof(BehaviorClass));
    if (!cls) return luaL_error(L, "out of memory");
    vm->pending = cls;
    cls->vm = vm;
    cls->name = CopyString(name);
    cls->file = CopyString(vm->loadingFile);
    ReadProperties(L, vm, cls, decl); /* leaves the defaults table at index 3 */

    if (existing) { /* hot reload: same class table, new methods */
        if (!SamePropertyList(existing, cls))
            Log(vm, WASP_LOG_WARNING, "Lua: behavior '%s' changed its properties; restart to apply (methods were reloaded)", name);
        else {
            luaL_unref(L, LUA_REGISTRYINDEX, existing->defaultsRef);
            lua_pushvalue(L, 3);
            existing->defaultsRef = luaL_ref(L, LUA_REGISTRYINDEX);
        }
        vm->pending = NULL;
        FreeClass(cls);
        existing->generation++; /* instances stopped by errors run again */
        lua_rawgeti(L, LUA_REGISTRYINDEX, existing->classRef);
        /* Drop the old functions so removed methods disappear. */
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            lua_pop(L, 1);
            if (lua_type(L, -1) == LUA_TSTRING && strncmp(lua_tostring(L, -1), "__", 2) != 0) {
                lua_pushvalue(L, -1);
                lua_pushnil(L);
                lua_rawset(L, -4);
            }
        }
        return 1;
    }

    /* requires: capability names, or bit numbers (32..63) for game-defined ones */
    memset(&desc, 0, sizeof(desc));
    if (lua_getfield(L, decl, "requires") != LUA_TNIL) {
        lua_Integer n, k;
        if (!lua_istable(L, -1)) { /* a single name */
            lua_newtable(L);
            lua_insert(L, -2);
            lua_rawseti(L, -2, 1);
        }
        n = (lua_Integer)lua_rawlen(L, -1);
        for (k = 1; k <= n; ++k) {
            lua_rawgeti(L, -1, k);
            if (lua_isinteger(L, -1)) {
                const lua_Integer bit = lua_tointeger(L, -1);
                if (bit < 0 || bit > 63) return luaL_error(L, "behavior '%s': capability bit %I out of range", name, bit);
                desc.requiredCaps |= (WaspCapabilities)1 << bit;
            } else {
                const char* capName = luaL_checkstring(L, -1);
                size_t c;
                for (c = 0; c < sizeof(kCapabilities) / sizeof(kCapabilities[0]); ++c)
                    if (strcmp(kCapabilities[c].name, capName) == 0) break;
                if (c == sizeof(kCapabilities) / sizeof(kCapabilities[0]))
                    return luaL_error(L, "behavior '%s': unknown capability '%s'", name, capName);
                desc.requiredCaps |= kCapabilities[c].bit;
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    /* types: optional whitelist of type names */
    if (lua_getfield(L, decl, "types") != LUA_TNIL) {
        lua_Integer n, k;
        luaL_checktype(L, -1, LUA_TTABLE);
        n = (lua_Integer)lua_rawlen(L, -1);
        cls->allowedTypes = (char**)calloc((size_t)n + 1, sizeof(char*));
        if (!cls->allowedTypes) return luaL_error(L, "out of memory");
        for (k = 1; k <= n; ++k) {
            lua_rawgeti(L, -1, k);
            cls->allowedTypes[cls->allowedTypeCount++] = CopyString(luaL_checkstring(L, -1));
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    cls->descs = (WaspPropertyDesc*)calloc((size_t)cls->propertyCount + 1, sizeof(WaspPropertyDesc));
    if (!cls->descs) return luaL_error(L, "out of memory");
    for (i = 0; i < cls->propertyCount; ++i) {
        WaspPropertyDesc* d = &cls->descs[i];
        d->name = cls->properties[i].name;
        d->type = cls->properties[i].type;
        d->tooltip = cls->properties[i].tooltip;
        d->userData = &cls->properties[i];
        d->get = PropertyGet;
        d->set = PropertySet;
    }

    /* class table: instances' metatable */
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    lua_pushstring(L, name);
    lua_setfield(L, -2, "__name");

    desc.name = cls->name;
    desc.language = "Lua";
    desc.allowedTypes = (const char* const*)cls->allowedTypes;
    desc.allowedTypeCount = cls->allowedTypeCount;
    desc.properties = cls->descs;
    desc.propertyCount = cls->propertyCount;
    desc.userData = cls;
    desc.create = BehaviorCreate;
    desc.destroy = BehaviorDestroy;
    desc.onStart = BehaviorStart;
    desc.onUpdate = BehaviorUpdate;
    desc.onDestroy = BehaviorOnDestroy;
    if (wasp_behavior_register(vm->engine, &desc, NULL) != WASP_OK) {
        const char* error = wasp_last_error();
        return luaL_error(L, "behavior '%s': %s", name, error ? error : "registration failed"); /* RunFile frees cls */
    }
    vm->pending = NULL;
    lua_pushvalue(L, -1);
    cls->classRef = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_pushvalue(L, 3);
    cls->defaultsRef = luaL_ref(L, LUA_REGISTRYINDEX);
    cls->next = vm->classes;
    vm->classes = cls;
    return 1;
}

static int LuaLogAt(lua_State* L, WaspLogLevel level) {
    luaL_Buffer buffer;
    int i, n = lua_gettop(L);
    luaL_buffinit(L, &buffer);
    for (i = 1; i <= n; ++i) {
        if (i > 1) luaL_addchar(&buffer, '\t');
        luaL_tolstring(L, i, NULL);
        luaL_addvalue(&buffer);
    }
    luaL_pushresult(&buffer);
    wasp_log(VmOf(L)->engine, level, lua_tostring(L, -1));
    return 0;
}
static int LuaLog(lua_State* L) { return LuaLogAt(L, WASP_LOG_INFO); }
static int LuaWarn(lua_State* L) { return LuaLogAt(L, WASP_LOG_WARNING); }

/* ---- VM ------------------------------------------------------------------------- */

static int OpenBinding(lua_State* L) {
    LuaVm* vm = (LuaVm*)lua_touserdata(L, 1);
    static const luaL_Reg kObjectMeta[] = {
        {"__index", ObjectIndex}, {"__newindex", ObjectNewIndex}, {"__eq", ObjectEq}, {"__tostring", ObjectToString}, {NULL, NULL}};
    static const luaL_Reg kHelpers[] = {
        {"isAlive", HelperIsAlive}, {"destroy", HelperDestroy}, {"typeName", HelperTypeName}, {"isA", HelperIsA},
        {"parent", HelperParent}, {"setParent", HelperSetParent}, {"children", HelperChildren}, {"scene", HelperScene},
        {"id", HelperId}, {"behavior", HelperBehavior}, {"addBehavior", HelperAddBehavior}, {NULL, NULL}};
    static const luaL_Reg kSceneMethods[] = {{"create", SceneCreate}, {"roots", SceneRoots}, {"find", SceneFind}, {NULL, NULL}};
    static const luaL_Reg kWasp[] = {{"behavior", LuaBehavior}, {"log", LuaLog}, {"warn", LuaWarn}, {NULL, NULL}};
    int i;

    luaL_openlibs(L);
    /* No native code loading (iOS policy; scripts stay portable). */
    lua_getglobal(L, "package");
    lua_pushstring(L, "");
    lua_setfield(L, -2, "cpath");
    lua_pushnil(L);
    lua_setfield(L, -2, "loadlib");
    lua_getfield(L, -1, "searchers");
    lua_pushnil(L);
    lua_rawseti(L, -2, 4);
    lua_pushnil(L);
    lua_rawseti(L, -2, 3);
    lua_pop(L, 2);

    lua_pushlightuserdata(L, vm);
    lua_setfield(L, LUA_REGISTRYINDEX, "wasp.vm");

    luaL_newmetatable(L, OBJECT_MT);
    luaL_setfuncs(L, kObjectMeta, 0);
    luaL_newlib(L, kHelpers);
    lua_setfield(L, -2, "helpers");
    lua_pop(L, 1);

    luaL_newmetatable(L, SCENE_MT);
    luaL_newlib(L, kSceneMethods);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, SceneEq);
    lua_setfield(L, -2, "__eq");
    lua_pop(L, 1);

    luaL_newlib(L, kWasp);
    lua_pushvalue(L, -1);
    lua_setglobal(L, "wasp");
    lua_pushcfunction(L, LuaLog);
    lua_setglobal(L, "print"); /* print goes to the engine log */

    if (luaL_loadbuffer(L, kLuaPrelude, kLuaPreludeSize, "=wasp_prelude") != LUA_OK) return lua_error(L);
    lua_pushvalue(L, -2);
    lua_call(L, 1, 5);
    for (i = 4; i >= 0; --i) vm->mtRefs[i] = luaL_ref(L, LUA_REGISTRYINDEX);

    lua_newtable(L);
    vm->instancesRef = luaL_ref(L, LUA_REGISTRYINDEX);
    return 0;
}

static WaspResult LuaInitialize(void* userData, WaspEngine* engine) {
    LuaVm* vm = (LuaVm*)calloc(1, sizeof(LuaVm));
    (void)userData;
    if (!vm) return WASP_ERROR_OUT_OF_MEMORY;
    vm->engine = engine;
    vm->L = luaL_newstate();
    if (!vm->L) {
        free(vm);
        return WASP_ERROR_OUT_OF_MEMORY;
    }
    if (!Protected(vm, OpenBinding, vm, "initialize")) {
        lua_close(vm->L);
        free(vm);
        return WASP_ERROR_INTERNAL;
    }
    vm->next = g_vms;
    g_vms = vm;
    return WASP_OK;
}

static void LuaShutdown(void* userData, WaspEngine* engine) {
    LuaVm** link = &g_vms;
    LuaVm* vm;
    uint32_t i;
    (void)userData;
    while (*link && (*link)->engine != engine) link = &(*link)->next;
    if (!(vm = *link)) return;
    *link = vm->next;
    lua_close(vm->L);
    while (vm->classes) {
        BehaviorClass* next = vm->classes->next;
        FreeClass(vm->classes);
        vm->classes = next;
    }
    for (i = 0; i < vm->fileCount; ++i) free(vm->files[i].path);
    free(vm->files);
    free(vm);
}

typedef struct RunContext {
    const char* code;
    size_t size;
    const char* path;
} RunContext;

static int RunBody(lua_State* L) {
    RunContext* c = (RunContext*)lua_touserdata(L, 1);
    const char* slash = strrchr(c->path, '/');
    const char* backslash = strrchr(c->path, '\\');
    char chunkName[1024];
    if (backslash && (!slash || backslash > slash)) slash = backslash;
    /* require() finds modules next to the script. */
    lua_getglobal(L, "package");
    if (slash) lua_pushfstring(L, "%s/?.lua", lua_pushlstring(L, c->path, (size_t)(slash - c->path)));
    else lua_pushstring(L, "./?.lua");
    lua_setfield(L, slash ? -3 : -2, "path");
    lua_settop(L, 1);
    snprintf(chunkName, sizeof(chunkName), "@%s", c->path);
    if (luaL_loadbuffer(L, c->code, c->size, chunkName) != LUA_OK) return lua_error(L);
    lua_call(L, 0, 0);
    return 0;
}

static WaspResult RunFile(LuaVm* vm, const char* path) {
    size_t size = 0;
    char* code = ReadWholeFile(path, &size);
    RunContext c;
    int ok;
    if (!code) {
        Log(vm, WASP_LOG_ERROR, "Lua: cannot read '%s'", path);
        return WASP_ERROR_NOT_FOUND;
    }
    c.code = code, c.size = size, c.path = path;
    vm->loadingFile = path;
    ok = Protected(vm, RunBody, &c, path);
    vm->loadingFile = NULL;
    free(code);
    if (vm->pending) { /* wasp.behavior raised halfway */
        FreeClass(vm->pending);
        vm->pending = NULL;
    }
    return ok ? WASP_OK : WASP_ERROR_INVALID_ARGUMENT;
}

static ScriptFile* FindFile(LuaVm* vm, const char* path) {
    uint32_t i;
    for (i = 0; i < vm->fileCount; ++i)
        if (strcmp(vm->files[i].path, path) == 0) return &vm->files[i];
    return NULL;
}

static WaspResult LuaLoadFile(void* userData, WaspEngine* engine, const char* path) {
    LuaVm* vm = FindVm(engine);
    ScriptFile* file;
    (void)userData;
    if (!vm || !path) return WASP_ERROR_INVALID_ARGUMENT;
    file = FindFile(vm, path);
    if (!file) {
        if (vm->fileCount == vm->fileCapacity) {
            const uint32_t capacity = vm->fileCapacity ? vm->fileCapacity * 2 : 8;
            ScriptFile* files = (ScriptFile*)realloc(vm->files, capacity * sizeof(ScriptFile));
            if (!files) return WASP_ERROR_OUT_OF_MEMORY;
            vm->files = files;
            vm->fileCapacity = capacity;
        }
        file = &vm->files[vm->fileCount];
        file->path = CopyString(path);
        if (!file->path) return WASP_ERROR_OUT_OF_MEMORY;
        ++vm->fileCount;
    }
    file->stamp = FileStamp(path);
    return RunFile(vm, file->path);
}

static void LuaUpdate(void* userData, WaspEngine* engine, float deltaSeconds) {
    LuaVm* vm = FindVm(engine);
    uint32_t i;
    (void)userData;
    if (!vm) return;
    lua_gc(vm->L, LUA_GCSTEP, 0);
    vm->pollTimer += (double)deltaSeconds;
    if (vm->pollTimer < POLL_SECONDS) return;
    vm->pollTimer = 0.0;
    for (i = 0; i < vm->fileCount; ++i) {
        const long long stamp = FileStamp(vm->files[i].path);
        if (stamp == 0 || stamp == vm->files[i].stamp) continue;
        vm->files[i].stamp = stamp;
        if (RunFile(vm, vm->files[i].path) == WASP_OK) Log(vm, WASP_LOG_INFO, "Lua: reloaded %s", vm->files[i].path);
    }
}

static const char* const g_extensions[] = {".lua"};

static const WaspScriptLanguageDesc g_language = {
    WASP_API_VERSION, "Lua", g_extensions, 1u, NULL, LuaInitialize, LuaShutdown, LuaLoadFile, LuaUpdate,
};

WASP_SCRIPT_PLUGIN_ENTRY(Lua) {
    return hostApiVersion == WASP_API_VERSION ? &g_language : NULL;
}
