// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Runtime type information for TBA object types and behaviors.
//
// A TypeInfo is the single source of truth about an object type: its native data
// layout, capabilities, fields and methods. The editor inspector, serialization,
// the C ABI and every scripting language read it instead of hand-written bindings.
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Core/Types.h>
#include <Wasp3D/Reflection/Value.h>
#include <Wasp3D/TBA/Capability.h>

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wasp {

class ObjectRef;
class TypeInfo;
struct FieldInfo;
struct MethodInfo;

enum class FieldFlags : u32 {
    None = 0,
    ReadOnly = WASP_FIELD_READ_ONLY,
    Hidden = WASP_FIELD_HIDDEN,
    NoScript = WASP_FIELD_NO_SCRIPT,
    Transient = WASP_FIELD_TRANSIENT,
};
WASP_ENUM_FLAGS(FieldFlags)

// Where the bytes behind a field live. Scene resolves the data pointer from this.
enum class FieldStorage : u8 {
    Common,   // ObjectRecord: data every object has (name, transform, ...)
    Native,   // the type's native data struct in its typed pool
    Behavior, // a behavior instance
};

using FieldGetFn = Result (*)(const FieldInfo& field, const void* data, Value& out);
using FieldSetFn = Result (*)(const FieldInfo& field, void* data, const Value& in);

struct FieldMeta {
    f32 min = 0.f; // min == max means "no range"
    f32 max = 0.f;
    std::string tooltip;
    std::string category;
};

struct FieldInfo {
    std::string name;
    ValueType type = ValueType::None;
    FieldFlags flags = FieldFlags::None;
    FieldStorage storage = FieldStorage::Native;
    FieldGetFn get = nullptr;
    FieldSetFn set = nullptr; // null => read-only
    FieldMeta meta;
    const TypeInfo* owner = nullptr; // null for behavior properties

    // Used by properties registered through the C ABI (script behaviors).
    void* userData = nullptr;
    WaspPropertyGetFn cGet = nullptr;
    WaspPropertySetFn cSet = nullptr;

    bool IsReadOnly() const { return set == nullptr || HasAny(flags, FieldFlags::ReadOnly); }
};

struct ParamInfo {
    std::string name;
    ValueType type = ValueType::None;
};

using MethodFn = Result (*)(const MethodInfo& method, ObjectRef self, std::span<const Value> args, Value& ret);

struct MethodInfo {
    std::string name;
    ValueType returnType = ValueType::None;
    std::vector<ParamInfo> params;
    MethodFn invoke = nullptr;
    FieldFlags flags = FieldFlags::None; // NoScript / Hidden apply
    const TypeInfo* owner = nullptr;
};

// How the scene's typed pool constructs, destroys and moves native data.
struct NativeOps {
    u32 size = 0;
    u32 align = 1;
    void (*construct)(void* at) = nullptr;
    void (*destruct)(void* at) = nullptr;
    void (*relocate)(void* dst, void* src) = nullptr; // move-construct dst from src, then destroy src
};

class WASP_API TypeInfo {
public:
    const std::string& Name() const { return m_name; }
    u32 Index() const { return m_index; } // dense, stable for the engine lifetime
    const TypeInfo* Parent() const { return m_parent; }
    Capabilities Caps() const { return m_caps; }
    bool IsAbstract() const { return m_abstract; }
    bool HasNativeData() const { return m_native.size != 0; }
    const NativeOps& Native() const { return m_native; }

    bool IsA(const TypeInfo* base) const;

    // All fields/methods including inherited ones, base-type entries first.
    std::span<const FieldInfo* const> Fields() const { return m_allFields; }
    std::span<const MethodInfo* const> Methods() const { return m_allMethods; }
    const FieldInfo* FindField(std::string_view name) const;
    const MethodInfo* FindMethod(std::string_view name) const;

    // Fields/methods declared on this type only.
    std::span<const FieldInfo> OwnFields() const { return m_fields; }
    std::span<const MethodInfo> OwnMethods() const { return m_methods; }

private:
    friend class TypeRegistry;
    template <class>
    friend class TypeBuilder;

    std::string m_name;
    u32 m_index = 0;
    const TypeInfo* m_parent = nullptr;
    Capabilities m_caps = Capability::None;
    bool m_abstract = false;
    FieldStorage m_storage = FieldStorage::Native;
    NativeOps m_native;
    std::vector<FieldInfo> m_fields;
    std::vector<MethodInfo> m_methods;
    std::vector<const FieldInfo*> m_allFields;   // built by TypeRegistry::Finalize
    std::vector<const MethodInfo*> m_allMethods; // built by TypeRegistry::Finalize
};

} // namespace wasp
