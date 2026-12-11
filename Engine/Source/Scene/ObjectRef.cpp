// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/ObjectRef.h>
#include <Wasp3D/Scene/Scene.h>

namespace wasp {
namespace {
const std::string kEmptyName;
const Mat4 kIdentity;
} // namespace

bool ObjectRef::IsValid() const { return m_scene && m_scene->IsAlive(m_id); }

const TypeInfo* ObjectRef::Type() const {
    const ObjectRecord* rec = m_scene ? m_scene->Record(m_id) : nullptr;
    return rec ? rec->type : nullptr;
}

bool ObjectRef::IsA(std::string_view typeName) const {
    const TypeInfo* type = Type();
    if (!type) return false;
    const TypeInfo* base = m_scene->GetEngine().Types().Find(typeName);
    return base && type->IsA(base);
}

#define WASP_RECORD_OR(fallback)                                         \
    ObjectRecord* rec = m_scene ? m_scene->Record(m_id) : nullptr;       \
    if (!rec) return fallback

const std::string& ObjectRef::Name() const { WASP_RECORD_OR(kEmptyName); return rec->name; }
void ObjectRef::SetName(std::string_view name) const { WASP_RECORD_OR(); rec->name = name; }
bool ObjectRef::IsActive() const { WASP_RECORD_OR(false); return rec->active; }
void ObjectRef::SetActive(bool active) const { WASP_RECORD_OR(); rec->active = active; }
Vec3 ObjectRef::Position() const { WASP_RECORD_OR({}); return rec->position; }
void ObjectRef::SetPosition(const Vec3& p) const { WASP_RECORD_OR(); rec->position = p; }
Quat ObjectRef::Rotation() const { WASP_RECORD_OR({}); return rec->rotation; }
void ObjectRef::SetRotation(const Quat& r) const { WASP_RECORD_OR(); rec->rotation = r; }
Vec3 ObjectRef::Scale() const { WASP_RECORD_OR({}); return rec->scale; }
void ObjectRef::SetScale(const Vec3& s) const { WASP_RECORD_OR(); rec->scale = s; }
const Mat4& ObjectRef::WorldMatrix() const { WASP_RECORD_OR(kIdentity); return rec->world; }
ObjectRef ObjectRef::Parent() const { WASP_RECORD_OR({}); return ObjectRef(m_scene, rec->parent); }

#undef WASP_RECORD_OR

Result ObjectRef::SetParent(ObjectRef parent) const {
    if (!m_scene) return {ErrorCode::InvalidHandle, "null object reference"};
    if (parent.m_scene && parent.m_scene != m_scene) return {ErrorCode::InvalidArgument, "objects belong to different scenes"};
    return m_scene->SetParent(m_id, parent.m_id);
}

Result ObjectRef::Get(std::string_view field, Value& out) const {
    const TypeInfo* type = Type();
    if (!type) return {ErrorCode::InvalidHandle, "object is not alive"};
    const FieldInfo* info = type->FindField(field);
    if (!info) return {ErrorCode::NotFound, "no such field"};
    return m_scene->GetField(m_id, *info, out);
}

Result ObjectRef::Set(std::string_view field, const Value& value) const {
    const TypeInfo* type = Type();
    if (!type) return {ErrorCode::InvalidHandle, "object is not alive"};
    const FieldInfo* info = type->FindField(field);
    if (!info) return {ErrorCode::NotFound, "no such field"};
    return m_scene->SetField(m_id, *info, value);
}

Result ObjectRef::Call(std::string_view method, std::span<const Value> args, Value& ret) const {
    const TypeInfo* type = Type();
    if (!type) return {ErrorCode::InvalidHandle, "object is not alive"};
    const MethodInfo* info = type->FindMethod(method);
    if (!info) return {ErrorCode::NotFound, "no such method"};
    return m_scene->CallMethod(m_id, *info, args, ret);
}

void* ObjectRef::NativeDataPtr() const { return m_scene ? m_scene->NativeData(m_id) : nullptr; }

} // namespace wasp
