// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Prefabs (Docs/Architecture/Prefabs.md, ADR 0019): reusable object trees stored
// as files (.wprefab; .gltf/.glb as read-only sources). An instance stays linked
// to its prefab. An override is any value that differs from the prefab; there
// is nothing to register. Saving a scene writes only the overrides. When the
// prefab changes, instances update in place and keep their overrides.
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Handle.h>
#include <Wasp3D/Core/Result.h>

#include <string>
#include <string_view>
#include <vector>

namespace wasp {

class Scene;

// Creates an instance of the prefab at 'path' (content-relative) under 'parent'
// (or as a scene root). Loads the prefab synchronously if needed.
WASP_API Result InstantiatePrefab(Scene& scene, std::string_view path, ObjectId parent, ObjectId& outRoot);

// Writes the subtree at 'root' to a new prefab file at 'path' (content-relative,
// replaced atomically) and turns the subtree into an instance of it. Prefab
// instances inside become nested prefabs; if 'root' is itself an instance, the
// new prefab is a variant of that prefab.
WASP_API Result CreatePrefab(Scene& scene, ObjectId root, std::string_view path);

// Writes the instance's current state, overrides included, back to its prefab
// file, then updates every instance of that prefab (and prefabs that nest it).
// Not available for prefabs made from glTF files.
WASP_API Result ApplyPrefabInstance(Scene& scene, ObjectId instanceRoot);

// Resets 'field' of an instance object to the prefab's value; an empty name
// resets every field and behavior property of the object.
WASP_API Result RevertPrefabOverride(Scene& scene, ObjectId object, std::string_view field = {});

// Breaks the link: the instance's objects become plain objects.
WASP_API Result UnpackPrefabInstance(Scene& scene, ObjectId instanceRoot);

// The root of the instance 'object' belongs to (itself for a root); invalid if none.
WASP_API ObjectId PrefabInstanceRootOf(const Scene& scene, ObjectId object);
// Path of the prefab 'object' belongs to ("" if none).
WASP_API std::string PrefabPathOf(const Scene& scene, ObjectId object);
// True when the object's field differs from its prefab.
WASP_API bool IsPrefabOverride(const Scene& scene, ObjectId object, std::string_view field);
// Names of the object's overridden fields, in reflection order.
WASP_API std::vector<std::string> PrefabOverrides(const Scene& scene, ObjectId object);

// Brings instances up to date with reloaded prefabs. Engine::Tick calls it for
// every scene; tools call it after a Reload to see the result at once.
WASP_API void SyncPrefabInstances(Scene& scene);

} // namespace wasp
