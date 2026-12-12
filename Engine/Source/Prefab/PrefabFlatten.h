// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Engine-independent prefab building (ADR 0019): prefab files and glTF files
// into flattened PrefabAssets, and an instance block's overrides applied to a
// prefab's nodes. Runs on the resource loader thread: no engine, no scene.
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/PrefabAsset.h>

#include "Resources/GltfLoader.h"
#include "Serialization/SceneDocument.h"

#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wasp {

struct PrefabSource {
    // Reads a content-relative file; 'normalized' receives its normalized path.
    std::function<Result(std::string_view path, std::string& out, std::string& normalized)> read;
    // Buffer reader for a glTF file at a normalized path.
    std::function<GltfFileReader(std::string_view file)> gltfReader;
    std::vector<std::string> stack; // prefabs being built, for cycle detection
};

// 'path' is the normalized path of the file ('bytes'): .wprefab, .gltf or .glb.
Result BuildPrefabAsset(std::string_view path, std::string_view bytes, PrefabSource& source, PrefabAsset& out, std::string& error);

// An instance block applied to the prefab it instantiates.
struct InstanceResult {
    std::vector<PrefabNode> nodes;      // the prefab's nodes, paths mapped, overrides applied, removed ones gone
    std::vector<std::string> basePaths; // per node: its path in the base prefab
    // Objects the block adds, with the mapped path of the node they go under.
    std::vector<std::pair<std::string, const DocObject*>> added;
    // 'id' lines of the block: file id -> mapped node path.
    std::vector<std::pair<u32, std::string>> ids;
    std::vector<std::string> warnings;  // overrides that no longer match the prefab
};

// 'map' turns a base path into the result's path ('identity' for a scene
// instance; "<id>" / "<id>/<path>" for a prefab nested in a prefab). Values from
// the block keep their text with fileReference = true when they are "@<id>".
void ApplyInstance(const DocObject& block, const PrefabAsset& base, const std::function<std::string(const std::string&)>& map,
                   InstanceResult& out);

} // namespace wasp
