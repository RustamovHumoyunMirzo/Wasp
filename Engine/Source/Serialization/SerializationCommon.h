// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Rules shared by the text and binary scene formats (ADR 0011, 0012), so both
// save exactly the same data.
#include <Wasp3D/Reflection/TypeInfo.h>
#include <Wasp3D/Scene/Scene.h>

namespace wasp::serialization {

// Saved: not Transient and writable (read-only fields cannot be restored).
inline bool IsSerializable(const FieldInfo& field) {
    return !HasAny(field.flags, FieldFlags::Transient) && !field.IsReadOnly();
}

inline int ComponentCount(ValueType type) {
    switch (type) {
    case ValueType::Vec2: return 2;
    case ValueType::Vec3: return 3;
    case ValueType::Vec4:
    case ValueType::Quat:
    case ValueType::Color: return 4;
    default: return 0;
    }
}

// Live objects that are not about to be destroyed.
inline bool IsSaved(const Scene& scene, ObjectId id) {
    const ObjectRecord* rec = scene.Record(id);
    return rec && !rec->pendingDestroy;
}

// Pre-order walk (parent before children, siblings in order): the file order.
template <class Fn>
void VisitPreOrder(const Scene& scene, ObjectId id, Fn& fn) {
    if (!IsSaved(scene, id)) return;
    fn(id);
    for (ObjectId child = scene.Record(id)->firstChild; child.IsValid(); child = scene.Record(child)->nextSibling)
        VisitPreOrder(scene, child, fn);
}

template <class Fn>
void ForEachSavedObject(const Scene& scene, Fn fn) {
    for (ObjectId root = scene.FirstRoot(); root.IsValid(); root = scene.Record(root)->nextSibling) VisitPreOrder(scene, root, fn);
}

} // namespace wasp::serialization
