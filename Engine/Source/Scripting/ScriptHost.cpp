// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scripting/ScriptHost.h>

#include "Internal/CHandles.h"
#include "Platform/DynamicLibrary.h"

#include <filesystem>
#include <system_error>

namespace wasp {

struct ScriptHost::Language {
    WaspScriptLanguageDesc desc{};
    std::string name;
    std::vector<std::string> extensions;
    DynamicLibrary library; // empty for host-registered languages
    bool initialized = false;
};

ScriptHost::ScriptHost(Engine& engine) : m_engine(engine) {}

ScriptHost::~ScriptHost() { Shutdown(); }

Result ScriptHost::RegisterLanguage(const WaspScriptLanguageDesc& desc) {
    if (desc.apiVersion != WASP_API_VERSION) return {ErrorCode::VersionMismatch, "script language built against another API version"};
    if (!desc.name || !desc.initialize) return {ErrorCode::InvalidArgument, "script language needs a name and initialize()"};
    for (const auto& lang : m_languages)
        if (lang->name == desc.name) return {ErrorCode::AlreadyExists, "script language already registered"};

    auto lang = std::make_unique<Language>();
    lang->desc = desc;
    lang->name = desc.name;
    for (u32 i = 0; i < desc.fileExtensionCount; ++i)
        if (desc.fileExtensions[i]) lang->extensions.emplace_back(desc.fileExtensions[i]);

    const WaspResult result = desc.initialize(desc.userData, ToC(&m_engine));
    if (result != WASP_OK) {
        WASP_LOG_ERROR("Script language '%s' failed to initialize (%s)", desc.name, wasp_result_string(result));
        return {static_cast<ErrorCode>(result), "script language initialize() failed"};
    }
    lang->initialized = true;
    WASP_LOG_INFO("Script language '%s' registered", desc.name);
    m_languages.push_back(std::move(lang));
    return Result::Ok();
}

Result ScriptHost::LoadPlugin(const std::string& path) {
    DynamicLibrary library;
    if (!library.Open(path)) {
        WASP_LOG_ERROR("Cannot load script plugin '%s': %s", path.c_str(), DynamicLibrary::LastError().c_str());
        return {ErrorCode::NotFound, "cannot load plugin library"};
    }
    auto entry = library.Function<WaspScriptPluginEntryFn>(WASP_SCRIPT_PLUGIN_ENTRY_NAME);
    if (!entry) {
        WASP_LOG_ERROR("Script plugin '%s' does not export %s", path.c_str(), WASP_SCRIPT_PLUGIN_ENTRY_NAME);
        return {ErrorCode::NotFound, "plugin entry point missing"};
    }
    const WaspScriptLanguageDesc* desc = entry(WASP_API_VERSION);
    if (!desc) return {ErrorCode::VersionMismatch, "plugin refused the host API version"};
    WASP_TRY(RegisterLanguage(*desc));
    m_languages.back()->library = std::move(library);
    return Result::Ok();
}

Result ScriptHost::LoadPlugins(std::string_view directory) {
#if !defined(WASP_PLATFORM_DYNAMIC_PLUGINS)
    (void)directory;
    return {ErrorCode::NotSupported, "this platform links script languages statically; register them with RegisterLanguage"};
#else
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir(reinterpret_cast<const char8_t*>(std::string(directory).c_str()));
    if (!fs::is_directory(dir, ec)) return {ErrorCode::NotFound, "plugin directory does not exist"};

    for (const fs::directory_entry& entry : fs::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const fs::path& p = entry.path();
        const std::u8string stem = p.stem().u8string();
#if defined(WASP_PLATFORM_ANDROID)
        const std::u8string prefix = u8"libWaspScript"; // Android installs only lib*.so from an APK
#else
        const std::u8string prefix = u8"WaspScript";
#endif
        if (p.extension().string() != DynamicLibrary::Extension() || stem.rfind(prefix, 0) != 0) continue;
        const std::u8string utf8 = p.u8string();
        (void)LoadPlugin(std::string(utf8.begin(), utf8.end())); // failures are logged, others still load
    }
    return Result::Ok();
#endif
}

Result ScriptHost::LoadFile(std::string_view path) {
    const std::filesystem::path p(reinterpret_cast<const char8_t*>(std::string(path).c_str()));
    const std::string extension = p.extension().string();
    for (const auto& lang : m_languages) {
        for (const std::string& ext : lang->extensions) {
            if (ext != extension) continue;
            if (!lang->desc.loadFile) return {ErrorCode::NotSupported, "script language cannot load files"};
            const WaspResult result = lang->desc.loadFile(lang->desc.userData, ToC(&m_engine), std::string(path).c_str());
            return Result(static_cast<ErrorCode>(result), "script loadFile() failed");
        }
    }
    return {ErrorCode::NotSupported, "no script language handles this file extension"};
}

bool ScriptHost::HandlesFile(std::string_view path) const {
    const std::filesystem::path p(reinterpret_cast<const char8_t*>(std::string(path).c_str()));
    const std::string extension = p.extension().string();
    for (const auto& lang : m_languages)
        for (const std::string& ext : lang->extensions)
            if (ext == extension) return true;
    return false;
}

void ScriptHost::Update(float deltaSeconds) {
    for (const auto& lang : m_languages)
        if (lang->desc.update) lang->desc.update(lang->desc.userData, ToC(&m_engine), deltaSeconds);
}

void ScriptHost::Shutdown() {
    // Reverse order; libraries unload after their shutdown() returns.
    while (!m_languages.empty()) {
        auto& lang = m_languages.back();
        if (lang->initialized && lang->desc.shutdown) lang->desc.shutdown(lang->desc.userData, ToC(&m_engine));
        m_languages.pop_back();
    }
}

const char* ScriptHost::LanguageName(u32 index) const {
    return index < m_languages.size() ? m_languages[index]->name.c_str() : nullptr;
}

} // namespace wasp
