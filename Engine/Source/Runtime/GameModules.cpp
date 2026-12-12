// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "GameModules.h"

#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Runtime/Engine.h>

#include <cstring>

namespace wasp {

GameModuleHost::~GameModuleHost() {
    // Newest first, mirroring load order.
    while (!m_modules.empty()) m_modules.pop_back();
}

Result GameModuleHost::Load(const std::string& utf8Path) {
#if !defined(WASP_PLATFORM_DYNAMIC_PLUGINS)
    (void)utf8Path;
    return {ErrorCode::NotSupported, "this platform links game modules statically: use EngineConfig::staticGameModules"};
#else
    DynamicLibrary library;
    if (!library.Open(utf8Path)) {
        WASP_LOG_ERROR("Game module '%s' could not be loaded: %s", utf8Path.c_str(), DynamicLibrary::LastError().c_str());
        return {ErrorCode::NotFound, "game module library could not be loaded (see log)"};
    }
    const auto entry = library.Function<GameModuleEntryFn>(kGameModuleEntryPoint);
    if (!entry) {
        WASP_LOG_ERROR("Game module '%s' has no %s() (define it with WASP_GAME_MODULE)", utf8Path.c_str(), kGameModuleEntryPoint);
        return {ErrorCode::InvalidArgument, "library is not a Wasp game module (see log)"};
    }
    return Add(entry(), std::move(library), utf8Path);
#endif
}

Result GameModuleHost::AddStatic(const GameModule* module) { return Add(module, DynamicLibrary(), "linked into the host"); }

Result GameModuleHost::Add(const GameModule* module, DynamicLibrary library, const std::string& origin) {
    if (!module) return {ErrorCode::InvalidArgument, "game module entry returned null"};
    // A C++ module shares class layouts with Wasp3D: same compiler, standard
    // library, debug/release STL and C++ API version, or it must not run.
    if (!module->abiTag || std::strcmp(module->abiTag, kGameModuleAbiTag) != 0) {
        WASP_LOG_ERROR("Game module '%s' (%s) was built for '%s', this Wasp3D is '%s': rebuild it with the same toolchain and configuration",
                       module->name ? module->name : "?", origin.c_str(), module->abiTag ? module->abiTag : "?", kGameModuleAbiTag);
        return {ErrorCode::VersionMismatch, "game module was built with an incompatible toolchain or Wasp version (see log)"};
    }
    for (const Loaded& loaded : m_modules)
        if (std::strcmp(loaded.api->name, module->name) == 0) {
            WASP_LOG_ERROR("Game module '%s' is loaded twice (%s)", module->name, origin.c_str());
            return {ErrorCode::AlreadyExists, "game module is already loaded"};
        }
    WASP_LOG_INFO("Game module '%s' loaded (%s)", module->name, origin.c_str());
    m_modules.push_back({std::move(library), module});
    return Result::Ok();
}

Result GameModuleHost::RegisterTypes(TypeRegistry& types) {
    for (const Loaded& m : m_modules) {
        if (!m.api->registerTypes) continue;
        if (Result r = m.api->registerTypes(types); !r.IsOk()) {
            WASP_LOG_ERROR("Game module '%s': registerTypes failed: %s", m.api->name, r.Message());
            return r;
        }
    }
    return Result::Ok();
}

Result GameModuleHost::RegisterBehaviors(Engine& engine) {
    for (const Loaded& m : m_modules) {
        if (!m.api->registerBehaviors) continue;
        if (Result r = m.api->registerBehaviors(engine); !r.IsOk()) {
            WASP_LOG_ERROR("Game module '%s': registerBehaviors failed: %s", m.api->name, r.Message());
            return r;
        }
    }
    return Result::Ok();
}

void GameModuleHost::Shutdown(Engine& engine) {
    for (auto it = m_modules.rbegin(); it != m_modules.rend(); ++it)
        if (it->api->shutdown) it->api->shutdown(engine);
}

} // namespace wasp
