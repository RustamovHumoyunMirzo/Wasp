// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// The scene text format (ADR 0011; prefab instances: ADR 0019) parsed into plain
// data, without an engine: values stay text until a type gives them meaning.
// Scenes are built from it on the engine thread; prefab assets on the loader thread.
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Core/Types.h>

#include <string>
#include <string_view>
#include <vector>

namespace wasp {

struct DocValue {
    std::string name;
    std::string text; // as written, comment removed
    int line = 0;
};

struct DocBehavior {
    std::string name;
    std::vector<DocValue> values;
    int line = 0;
};

struct DocBehaviorOverride {
    u32 index = 0; // the prefab's behavior on that object
    std::vector<DocValue> values;
    int line = 0;
};

struct DocObject;

// Changes to one object of a prefab instance. Path "" is the instance root.
struct DocOverride {
    std::string path;
    u32 id = 0;
    std::vector<DocValue> fields;
    std::vector<DocBehaviorOverride> behaviorOverrides;
    std::vector<u32> removedBehaviors;
    std::vector<DocBehavior> addedBehaviors;
    std::vector<DocObject> children; // objects added under it
    int line = 0;
};

struct DocRemoved {
    std::string path;
    int line = 0;
};

// 'object <Type> ... end' or 'instance "<prefab>" ... end'.
struct DocObject {
    std::string type;   // object block
    std::string prefab; // instance block
    u32 id = 0;
    int line = 0;
    // object block
    std::vector<DocValue> fields;
    std::vector<DocBehavior> behaviors;
    std::vector<DocObject> children;
    // instance block: overrides[0] is the root ("" path)
    std::vector<DocOverride> overrides;
    std::vector<DocRemoved> removed;

    bool IsInstance() const { return !prefab.empty(); }
};

struct SceneDocument {
    int version = 0;
    std::vector<DocObject> roots;
};

// Format errors name the line: "scene text line 4: ...". 'error' backs the Result.
Result ParseSceneDocument(std::string_view text, SceneDocument& out, std::string& error);

} // namespace wasp
