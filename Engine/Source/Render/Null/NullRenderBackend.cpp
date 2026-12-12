// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "NullRenderBackend.h"
#include "../RenderResources.h"

#include <Wasp3D/Objects/BuiltinTypes.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>

namespace wasp {

Result NullRenderBackend::Initialize(Engine& engine) {
    m_engine = &engine;
    return Result::Ok();
}

void NullRenderBackend::RenderFrame(std::span<Scene* const> scenes) {
    const TypeRegistry& types = m_engine->Types();
    const TypeInfo* cameraType = types.Find(Camera::kTypeName);
    const TypeInfo* meshType = types.Find(MeshObject::kTypeName);

    RenderStats stats;
    stats.frameIndex = m_stats.frameIndex + 1;
    for (Scene* scene : scenes) {
        scene->ForEachOfType(*cameraType, [&](ObjectId id, void*) {
            if (scene->Record(id)->active) ++stats.cameras;
        });
        scene->ForEachOfType(*meshType, [&](ObjectId id, void* data) {
            const auto* mesh = static_cast<MeshObjectData*>(data);
            if (!scene->Record(id)->active || !mesh->visible) return;
            ++stats.visibleMeshes;
            // Resolve like a real backend, so headless runs load (and report bad) asset paths too.
            ResolvedMesh resolved;
            (void)ResolveMeshObject(m_engine->Resources(), *mesh, resolved);
        });
        for (u32 i = 0; i < types.Count(); ++i) {
            const TypeInfo& type = *types.At(i);
            if (type.IsAbstract() || !HasCapabilities(type.Caps(), Capability::Gui)) continue;
            scene->ForEachOfType(type, [&](ObjectId, void*) { ++stats.guiElements; });
        }
    }
    m_stats = stats;
}

} // namespace wasp
