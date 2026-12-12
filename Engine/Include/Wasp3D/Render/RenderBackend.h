// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// RenderBackend: the boundary between the engine and a graphics implementation.
// The engine core never includes TheForge headers; only the TheForge backend does
// (Engine/Source/Render/TheForge, milestone M1). Each frame the engine hands the
// backend the scenes to draw; the backend walks the typed pools (Camera,
// MeshObject, GUI) through Scene::ForEachOfType.
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Core/Types.h>
#include <wasp/wasp.h>

#include <memory>
#include <span>

namespace wasp {

class Scene;
class Engine;

struct RenderStats {
    u64 frameIndex = 0;
    u32 cameras = 0;
    u32 visibleMeshes = 0;
    u32 guiElements = 0;
    u32 drawCalls = 0;      // GPU backends only
    bool presented = false; // a frame reached the surface
    u32 deviceResets = 0;   // times the GPU device was lost and recreated (cumulative)
};

class RenderBackend {
public:
    virtual ~RenderBackend() = default;

    virtual const char* Name() const = 0;
    virtual Result Initialize(Engine& engine) = 0;
    virtual void Shutdown() = 0;
    virtual void RenderFrame(std::span<Scene* const> scenes) = 0;

    // Host-provided presentation surface (see WaspRenderSurfaceDesc). nullptr detaches.
    virtual Result SetSurface(const WaspRenderSurfaceDesc* desc) = 0;
    virtual Result ResizeSurface(u32 width, u32 height) = 0;
    virtual const RenderStats& Stats() const = 0;
};


} // namespace wasp
