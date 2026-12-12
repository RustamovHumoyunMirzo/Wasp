// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Engine: the root object of Wasp3D. Owns registries, scenes, the script host
// and the render backend. One Engine per process is the expected use, but no
// global state prevents more (except the process-wide log sink).
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Render/RenderBackend.h>
#include <Wasp3D/Resources/ResourceManager.h>
#include <Wasp3D/Scripting/ScriptHost.h>
#include <Wasp3D/TBA/BehaviorRegistry.h>

#include <memory>
#include <string>
#include <vector>

namespace wasp {

class Scene;
class GameModuleHost;
struct GameModule;

struct EngineConfig {
    std::string appName = "Wasp";
    std::string pluginDirectory; // empty: do not load script plugins
    std::string contentDirectory; // asset paths resolve here (empty: working directory)
    bool asyncResourceLoading = true; // false: resources load synchronously on first use
    WaspRenderBackend renderBackend = WASP_RENDER_BACKEND_NULL;
    // Native game modules (ADR 0013): library paths (shared builds) and modules
    // linked into the executable (static builds, WASP_DECLARE_GAME_MODULE).
    // A module that fails to load or register fails engine creation.
    std::vector<std::string> gameModules;
    std::vector<const GameModule*> staticGameModules;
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
    ResourceManager& Resources() { return *m_resources; }
    const ResourceManager& Resources() const { return *m_resources; }
    u32 GameModuleCount() const;
    const GameModule* GameModuleAt(u32 index) const;

    Scene* CreateScene(std::string_view name);
    void DestroyScene(Scene* scene);
    std::span<Scene* const> Scenes() const { return m_sceneList; }

    void Tick(float deltaSeconds);
    u64 FrameIndex() const { return m_frameIndex; }

private:
    Engine(); // out of line: members hold types that are incomplete here (MSVC instantiates exported members)
    Result Initialize(const EngineConfig& config);

    EngineConfig m_config;
    // First member: destroyed last, so module libraries stay mapped while the
    // registries that point into their code are torn down.
    std::unique_ptr<GameModuleHost> m_modules;
    std::unique_ptr<TypeRegistry> m_types;
    std::unique_ptr<BehaviorRegistry> m_behaviors;
    std::unique_ptr<ResourceManager> m_resources;
    std::unique_ptr<RenderBackend> m_renderer;
    std::unique_ptr<ScriptHost> m_scripts;
    std::vector<std::unique_ptr<Scene>> m_scenes;
    std::vector<Scene*> m_sceneList;
    u64 m_frameIndex = 0;
};

} // namespace wasp
