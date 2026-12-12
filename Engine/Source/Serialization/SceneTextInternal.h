// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// The scene text writer, also used to write prefab files (ADR 0019).
#include <Wasp3D/Core/Handle.h>
#include <Wasp3D/Core/Result.h>

#include <string>
#include <utility>
#include <vector>

namespace wasp {

class Scene;
class ResourceManager;

struct TextWriteOptions {
    // Invalid: write the whole scene. Otherwise write the subtree at prefabRoot
    // as a prefab file: every object gets an id.
    ObjectId prefabRoot;
    // Prefab mode, applying an instance: prefabRoot is that instance's root and
    // the prefab is written from it, keeping its objects' ids.
    bool applying = false;
    ResourceManager* resources = nullptr; // prefab mode: loads nested prefabs
};

struct TextWriteReport {
    std::vector<std::pair<ObjectId, u32>> plainIds;    // objects written as 'object' blocks, with their ids
    std::vector<std::pair<ObjectId, u32>> instanceIds; // scene instances written as 'instance' blocks, with their ids
};

Result WriteSceneText(const Scene& scene, const TextWriteOptions& options, std::string& out, TextWriteReport* report = nullptr);

} // namespace wasp
