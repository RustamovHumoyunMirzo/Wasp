// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Engine: the root object of Wasp3D. Owns registries, scenes, the script host
// and the render backend. One Engine per process is the expected use, but no
// global state prevents more (except the process-wide log sink).
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Render/RenderBackend.h>
#include <Wasp3D/Scripting/ScriptHost.h>
#include <Wasp3D/TBA/BehaviorRegistry.h>

#include <memory>
#include <string>
#include <vector>

namespace wasp {

class Scene;

struct EngineConfig {
    std::string appName = "Wasp";
    std::string pluginDirectory; // empty: do not load script plugins
    WaspRenderBackend renderBackend = WASP_RENDER_BACKEND_NULL;
};

class WASP_API Engine : NonCopyable {
public:
    static Result Create(const EngineConfig& config, std::unique_ptr<Engine>& out);
    ~Engine();

    const EngineConfig& Config() const { return m_config; }
    TypeRegistry& Types() { return *m_types; }
    const TypeRegistry& Types() const { return *m_types; }
    BehaviorRegistry& Behaviors() { return *m_behaviors; }
    const BehaviorRegistry& Behaviors() const { return *m_behaviors; }
    ScriptHost& Scripts() { return *m_scripts; }
    const ScriptHost& Scripts() const { return *m_scripts; }
    RenderBackend& Renderer() { return *m_renderer; }

    Scene* CreateScene(std::string_view name);
    void DestroyScene(Scene* scene);
    std::span<Scene* const> Scenes() const { return m_sceneList; }

    void Tick(float deltaSeconds);
    u64 FrameIndex() const { return m_frameIndex; }

private:
    Engine() = default;
    Result Initialize(const EngineConfig& config);

    EngineConfig m_config;
    std::unique_ptr<TypeRegistry> m_types;
    std::unique_ptr<BehaviorRegistry> m_behaviors;
    std::unique_ptr<RenderBackend> m_renderer;
    std::unique_ptr<ScriptHost> m_scripts;
    std::vector<std::unique_ptr<Scene>> m_scenes;
    std::vector<Scene*> m_sceneList;
    u64 m_frameIndex = 0;
};

} // namespace wasp
