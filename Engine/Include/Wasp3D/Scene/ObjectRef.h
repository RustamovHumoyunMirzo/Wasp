// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// ObjectRef: a cheap (scene, handle) reference to a scene object. Typed wrappers
// (Camera, MeshObject, ...) derive from it and expose the type's native API.
// Holding an ObjectRef does not keep the object alive; check IsValid().
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Handle.h>
#include <Wasp3D/Core/Math.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Reflection/Value.h>

#include <span>
#include <string>
#include <string_view>

namespace wasp {

class Scene;
class TypeInfo;

class WASP_API ObjectRef {
public:
    ObjectRef() = default;
    ObjectRef(Scene* scene, ObjectId id) : m_scene(scene), m_id(id) {}

    Scene* GetScene() const { return m_scene; }
    ObjectId Id() const { return m_id; }
    bool IsValid() const;
    explicit operator bool() const { return IsValid(); }

    const TypeInfo* Type() const;
    bool IsA(std::string_view typeName) const;

    // Typed view if the object is (a subtype of) T, otherwise an invalid T.
    template <class T>
    T As() const {
        return IsA(T::kTypeName) ? T(m_scene, m_id) : T();
    }

    // Common data every object has.
    const std::string& Name() const;
    void SetName(std::string_view name) const;
    bool IsActive() const;
    void SetActive(bool active) const;
    Vec3 Position() const;
    void SetPosition(const Vec3& p) const;
    Quat Rotation() const;
    void SetRotation(const Quat& r) const;
    Vec3 Scale() const;
    void SetScale(const Vec3& s) const;
    const Mat4& WorldMatrix() const; // resolved during Scene::Update

    ObjectRef Parent() const;
    Result SetParent(ObjectRef parent) const;

    // Reflection access (what the editor and scripting languages use).
    Result Get(std::string_view field, Value& out) const;
    Result Set(std::string_view field, const Value& value) const;
    Result Call(std::string_view method, std::span<const Value> args, Value& ret) const;

    friend bool operator==(const ObjectRef& a, const ObjectRef& b) { return a.m_scene == b.m_scene && a.m_id == b.m_id; }

protected:
    void* NativeDataPtr() const;
    template <class D>
    D& NativeAs() const {
        return *static_cast<D*>(NativeDataPtr());
    }

    Scene* m_scene = nullptr;
    ObjectId m_id;
};

} // namespace wasp
