// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Headless backend: performs the frame's scene extraction (so it exercises the
// same data paths the GPU backends use) but submits nothing. Used by tests,
// dedicated servers and command-line tools.
#include <Wasp3D/Render/RenderBackend.h>

namespace wasp {

class NullRenderBackend final : public RenderBackend {
public:
    const char* Name() const override { return "Null"; }
    Result Initialize(Engine& engine) override;
    void Shutdown() override {}
    void RenderFrame(std::span<Scene* const> scenes) override;
    const RenderStats& Stats() const override { return m_stats; }
    // The Null backend accepts any surface and never presents to it.
    Result SetSurface(const WaspRenderSurfaceDesc*) override { return Result::Ok(); }
    Result ResizeSurface(u32, u32) override { return Result::Ok(); }

private:
    Engine* m_engine = nullptr;
    RenderStats m_stats;
};

} // namespace wasp
