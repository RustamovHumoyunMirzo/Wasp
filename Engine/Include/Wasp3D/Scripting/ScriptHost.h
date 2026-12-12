// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// ScriptHost: owns scripting languages. Languages arrive as plugins
// (WaspScript*.dll/.so/.dylib exporting wasp_script_plugin_entry) or are
// registered directly by the host. The engine never knows any language by name.
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Core/Types.h>
#include <wasp/wasp_script.h>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace wasp {

class Engine;

class WASP_API ScriptHost : NonCopyable {
public:
    explicit ScriptHost(Engine& engine);
    ~ScriptHost();

    Result RegisterLanguage(const WaspScriptLanguageDesc& desc);
    // Loads every WaspScript* plugin in 'directory'. A failing plugin is logged and skipped.
    Result LoadPlugins(std::string_view directory);
    Result LoadFile(std::string_view path);
    // True if a registered language claims the file's extension.
    bool HandlesFile(std::string_view path) const;

    void Update(float deltaSeconds);
    void Shutdown();

    u32 LanguageCount() const { return static_cast<u32>(m_languages.size()); }
    const char* LanguageName(u32 index) const;

private:
    struct Language;
    Result LoadPlugin(const std::string& path);

    Engine& m_engine;
    std::vector<std::unique_ptr<Language>> m_languages;
};

} // namespace wasp
