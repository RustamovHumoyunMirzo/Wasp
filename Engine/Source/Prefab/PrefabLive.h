// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Prefab data meeting live objects (ADR 0019): which objects form an instance,
// what value a prefab gives a field, and creating objects from prefab nodes.
// Shared by the scene text format and the prefab operations. Engine thread only.
#include <Wasp3D/Reflection/TypeInfo.h>
#include <Wasp3D/Resources/PrefabAsset.h>
#include <Wasp3D/Scene/Scene.h>

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace wasp {
struct BehaviorInfo;
}

namespace wasp::prefab {

using ObjectMap = std::unordered_map<std::string, ObjectId>; // node path -> live object
using PathResolver = std::function<ObjectId(std::string_view path)>;

// The instance's objects by node path: its root, and every object linked to it
// that is reached from the root through linked objects.
ObjectMap LinkedObjects(const Scene& scene, ObjectId root);

// What a new object of 'type' holds in 'field'.
bool DefaultFieldValue(const TypeInfo& type, const FieldInfo& field, Value& out, std::string& storage);

// Text of a field or property as a Value. References: "none", or "@<path>" through 'resolve'.
bool TextToValue(const FieldInfo& field, std::string_view text, const PathResolver& resolve, Value& out, std::string& storage,
                 std::string& error);

// The value the prefab node gives 'field' (the type's default when the node does not set it).
bool PrefabFieldValue(const TypeInfo& type, const PrefabNode& node, const FieldInfo& field, const PathResolver& resolve, Value& out,
                      std::string& storage);

// Which live behavior plays each of the node's behaviors: matched in order by
// name. liveForNode[i] = live index or -1 (removed); unmatched live ones were added.
struct BehaviorMatch {
    std::vector<i32> liveForNode;
    std::vector<bool> liveMatched;
};
BehaviorMatch MatchBehaviors(const Scene& scene, ObjectId object, const PrefabNode& node);

// "@<file id>" values met while creating objects for a scene file.
struct FileReference {
    ObjectId object;
    i64 behavior = -1; // -1: object field
    const FieldInfo* field = nullptr;
    u32 fileId = 0;
    int line = 0;
};

struct CreateContext {
    explicit CreateContext(Scene& s) : scene(s) {}
    Scene& scene;
    ObjectMap objects;                                // node path -> created or existing object
    std::vector<FileReference>* fileRefs = nullptr;   // null: "@<file id>" is an error
    bool strict = true;                               // false: unknown fields and behaviors only warn
    std::string error;
    int line = 0;                                     // file line for FileReference

    struct PathReference {
        ObjectId object;
        i64 behavior;
        const FieldInfo* field;
        std::string path;
    };
    std::vector<PathReference> pathRefs; // resolved by ResolvePaths
};

// Creates the object for 'node' under 'parent', linked to instance 'root' (an
// invalid root makes this object the root), with its fields and behaviors.
// References to other nodes wait for ResolvePaths.
bool CreateObject(CreateContext& ctx, const PrefabNode& node, ObjectId parent, ObjectId root, ObjectId& out);
// Sets one field (behavior < 0) or behavior property from prefab text.
bool ApplyValue(CreateContext& ctx, ObjectId object, i64 behavior, const PrefabValue& value);
bool ResolvePaths(CreateContext& ctx);

// Creates every node of an InstanceResult/PrefabAsset-shaped list (parents
// first; parent indices into 'nodes') under 'parent'. 'root' receives the root.
bool CreateNodes(CreateContext& ctx, const std::vector<PrefabNode>& nodes, ObjectId parent, ObjectId& root);

} // namespace wasp::prefab
