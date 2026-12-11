// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Objects/BuiltinTypes.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>

#include "Render/RenderBackendFactory.h"

#include <algorithm>

namespace wasp {

Result Engine::Create(const EngineConfig& config, std::unique_ptr<Engine>& out) {
    std::unique_ptr<Engine> engine(new Engine());
    WASP_TRY(engine->Initialize(config));
    out = std::move(engine);
    return Result::Ok();
}

Result Engine::Initialize(const EngineConfig& config) {
    m_config = config;
    WASP_LOG_INFO("Wasp3D %s starting on %s (%s)", wasp_version_string(), WASP_PLATFORM_NAME, config.appName.c_str());

    // 1. Types: built-ins, then (future) native game modules. Locked afterwards.
    m_types = std::make_unique<TypeRegistry>();
    RegisterBuiltinTypes(*m_types);
    WASP_TRY(m_types->Finalize());

    // 2. Behaviors are registered by native code and by script languages.
    m_behaviors = std::make_unique<BehaviorRegistry>(*m_types);

    // 3. Rendering.
    WASP_TRY(CreateRenderBackend(config.renderBackend, m_renderer));
    WASP_TRY(m_renderer->Initialize(*this));
    WASP_LOG_INFO("Render backend: %s", m_renderer->Name());

    // 4. Scripting languages (they may register behaviors immediately).
    m_scripts = std::make_unique<ScriptHost>(*this);
    if (!config.pluginDirectory.empty()) {
        const Result r = m_scripts->LoadPlugins(config.pluginDirectory);
        if (!r) WASP_LOG_WARNING("Script plugins not loaded from '%s': %s", config.pluginDirectory.c_str(), r.Message());
    }
    return Result::Ok();
}

Engine::~Engine() {
    // Order matters: behavior instances may live in plugin code, so scenes go
    // before languages, and languages before the libraries that hold them.
    m_sceneList.clear();
    m_scenes.clear();
    if (m_scripts) m_scripts->Shutdown();
    if (m_renderer) m_renderer->Shutdown();
    WASP_LOG_INFO("Wasp3D shut down");
}

Scene* Engine::CreateScene(std::string_view name) {
    m_scenes.push_back(std::make_unique<Scene>(*this, name));
    m_sceneList.push_back(m_scenes.back().get());
    return m_sceneList.back();
}

void Engine::DestroyScene(Scene* scene) {
    std::erase(m_sceneList, scene);
    std::erase_if(m_scenes, [scene](const std::unique_ptr<Scene>& s) { return s.get() == scene; });
}

void Engine::Tick(float deltaSeconds) {
    // Index loop: a behavior may create a scene mid-tick (destroying one mid-tick is not allowed).
    for (usize i = 0; i < m_sceneList.size(); ++i) m_sceneList[i]->Update(deltaSeconds);
    m_scripts->Update(deltaSeconds);
    m_renderer->RenderFrame(m_sceneList);
    ++m_frameIndex;
}

} // namespace wasp
