// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// ObjectRecord: the data EVERY object has, regardless of type. The reflected part
// (name, active, transform) is exposed as fields of the root "Object" type; the
// rest is engine bookkeeping. Type-specific data lives in typed pools instead.
#include <Wasp3D/Core/Handle.h>
#include <Wasp3D/Core/Math.h>

#include <string>
#include <vector>

namespace wasp {

class TypeInfo;

struct ObjectRecord {
    // --- reflected as "Object" fields ---
    std::string name;
    bool active = true;
    Vec3 position;
    Quat rotation;
    Vec3 scale{1.f, 1.f, 1.f};

    // --- engine bookkeeping ---
    const TypeInfo* type = nullptr;
    u32 generation = 1;
    u32 nativeIndex = 0; // slot in the type's pool
    bool alive = false;
    bool pendingDestroy = false;
    ObjectId parent;
    ObjectId firstChild;
    ObjectId lastChild;
    ObjectId prevSibling;
    ObjectId nextSibling;
    Mat4 world;
    std::vector<u32> behaviors; // behavior slot indices, in attach order

    // --- prefab link (Docs/Architecture/Prefabs.md) ---
    ObjectId prefabInstance; // root object of the prefab instance this object came from; invalid if none
    std::string prefabNode;  // its node path in that prefab ("3", "4/2")
};

} // namespace wasp
