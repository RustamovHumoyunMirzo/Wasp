/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * wasp_script.h - scripting-language plugin interface (part of the stable C ABI).
 *
 * A scripting language is a plugin that:
 *   1. implements WaspScriptLanguageDesc;
 *   2. binds the engine GENERICALLY through the reflection functions in wasp.h
 *      (wasp_type_*, wasp_object_get/set/call). It must not hand-write a binding
 *      per engine type: that is what makes one engine change reach every language;
 *   3. turns script-defined behaviors into wasp_behavior_register() calls.
 *
 * Plugins are shared libraries named WaspScript<Language>.(dll|so|dylib) placed in
 * WaspEngineDesc.pluginDirectory. They export WASP_SCRIPT_PLUGIN_ENTRY_NAME and
 * link only against the C ABI of Wasp3D. On iOS they are static libraries that
 * the host registers with wasp_script_register_language (see WASP_SCRIPT_PLUGIN_ENTRY).
 * See Docs/Guides/AddingAScriptingLanguage.md.
 */
#ifndef WASP_SCRIPT_H
#define WASP_SCRIPT_H

#include "wasp.h"
#include "wasp_platform.h"

typedef struct WaspScriptLanguageDesc {
    uint32_t apiVersion;                 /* WASP_API_VERSION the plugin was built against */
    const char* name;                    /* "Lua", "CSharp", ...                          */
    const char* const* fileExtensions;   /* {".lua"}; used by wasp_script_load_file       */
    uint32_t fileExtensionCount;
    void* userData;
    /* Called once after the engine registered all native types. Register behaviors,
     * build the generic binding layer from reflection, create the VM. */
    WaspResult (*initialize)(void* userData, WaspEngine* engine);
    /* Called before the engine is destroyed. Scenes are already gone. */
    void (*shutdown)(void* userData, WaspEngine* engine);
    /* Loads a script file; typically registers the behaviors it defines. */
    WaspResult (*loadFile)(void* userData, WaspEngine* engine, const char* path);
    /* Optional, once per engine tick after behaviors updated (GC step, hot reload). */
    void (*update)(void* userData, WaspEngine* engine, float deltaSeconds);
} WaspScriptLanguageDesc;

typedef const WaspScriptLanguageDesc* (*WaspScriptPluginEntryFn)(uint32_t hostApiVersion);
#define WASP_SCRIPT_PLUGIN_ENTRY_NAME "wasp_script_plugin_entry"

/*
 * Declares a plugin's entry point. Use it instead of writing the signature:
 *
 *     WASP_SCRIPT_PLUGIN_ENTRY(Lua) { return hostApiVersion == WASP_API_VERSION ? &g_desc : NULL; }
 *
 * Dynamic builds export wasp_script_plugin_entry, which ScriptHost finds by name.
 * Static builds (WASP_STATIC_PLUGINS: iOS, where loading code at runtime is not
 * allowed) define wasp_script_plugin_entry_<Name> instead, so several languages can
 * link into one app; the host registers each one:
 *
 *     wasp_script_register_language(engine, wasp_script_plugin_entry_Lua(WASP_API_VERSION));
 */
#if defined(WASP_STATIC_PLUGINS)
#    define WASP_SCRIPT_PLUGIN_ENTRY(Name) \
        WASP_EXTERN_C const WaspScriptLanguageDesc* wasp_script_plugin_entry_##Name(uint32_t hostApiVersion)
#else
#    define WASP_SCRIPT_PLUGIN_ENTRY(Name) \
        WASP_EXTERN_C WASP_PLUGIN_EXPORT const WaspScriptLanguageDesc* wasp_script_plugin_entry(uint32_t hostApiVersion)
#endif

/* Registers a language compiled into the host instead of loaded from a plugin. */
WASP_C_API WaspResult wasp_script_register_language(WaspEngine* engine, const WaspScriptLanguageDesc* desc);
WASP_C_API uint32_t wasp_script_language_count(const WaspEngine* engine);
WASP_C_API const char* wasp_script_language_name(const WaspEngine* engine, uint32_t index);
/* Picks the language by file extension and forwards to its loadFile. */
WASP_C_API WaspResult wasp_script_load_file(WaspEngine* engine, const char* path);

#endif /* WASP_SCRIPT_H */
