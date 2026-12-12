// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// A prefab as loaded: a flattened tree of object descriptions, with nested
// prefabs and variants already resolved (Docs/Architecture/Prefabs.md, ADR 0019).
// Plain data, independent of any scene: built on the resource loader thread.
#include <Wasp3D/Core/Types.h>

#include <string>
#include <string_view>
#include <vector>

namespace wasp {

// A field or behavior property value as text, in the scene text syntax
// ("1 0 0", "\"name\"", "true"). Object references are "@<node path>" or "none".
struct PrefabValue {
    std::string name;
    std::string text;
    bool fileReference = false; // internal: "@<file id>" still to be resolved while building
};

struct PrefabBehavior {
    std::string name;
    std::vector<PrefabValue> properties;
};

struct PrefabNode {
    // Stable identity inside the prefab: the object's id in the prefab file ("3"),
    // or "<id>/<path>" for an object that comes from a nested prefab ("4/2").
    std::string path;
    std::string type; // object type name
    i32 parent = -1;  // index into PrefabAsset::nodes; -1 for the root
    std::vector<PrefabValue> fields;
    std::vector<PrefabBehavior> behaviors;
    // Set on the root node of a nested prefab instance: that prefab's path.
    std::string nestedPrefab;

    const PrefabValue* FindField(std::string_view name) const {
        for (const PrefabValue& v : fields)
            if (v.name == name) return &v;
        return nullptr;
    }
};

struct PrefabAsset {
    std::vector<PrefabNode> nodes; // nodes[0] is the root; parents come before their children

    i32 Find(std::string_view path) const {
        for (usize i = 0; i < nodes.size(); ++i)
            if (nodes[i].path == path) return i32(i);
        return -1;
    }
    const PrefabNode& Root() const { return nodes.front(); }
};

} // namespace wasp
