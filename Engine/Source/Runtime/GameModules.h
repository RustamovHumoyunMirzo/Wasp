// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Loads native game modules and runs their registration phases (ADR 0013).
#include <Wasp3D/Core/Types.h>
#include <Wasp3D/Runtime/GameModule.h>

#include "Platform/DynamicLibrary.h"

#include <string>
#include <vector>

namespace wasp {

class GameModuleHost {
public:
    GameModuleHost() = default;
    GameModuleHost(const GameModuleHost&) = delete;
    GameModuleHost& operator=(const GameModuleHost&) = delete;
    ~GameModuleHost(); // closes the libraries (after the engine released everything else)

    Result Load(const std::string& utf8Path);
    Result AddStatic(const GameModule* module);

    Result RegisterTypes(TypeRegistry& types);
    Result RegisterBehaviors(Engine& engine);
    void Shutdown(Engine& engine); // reverse load order

    u32 Count() const { return static_cast<u32>(m_modules.size()); }
    const GameModule* At(u32 index) const { return index < m_modules.size() ? m_modules[index].api : nullptr; }

private:
    struct Loaded {
        DynamicLibrary library; // closed when the host is destroyed
        const GameModule* api = nullptr;
    };
    Result Add(const GameModule* module, DynamicLibrary library, const std::string& origin);

    std::vector<Loaded> m_modules;
};

} // namespace wasp
