// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
// Loads the Example language plugin (WaspScriptExample) and drives a
// script-defined behavior end to end. Shared builds discover it in the bin folder;
// static builds (iOS) link it and register it the way an iOS host must.
#include "TestHelpers.h"

#include <wasp/wasp_script.h>

#include <cmath>
#include <cstdio>

using namespace wasp;

#if defined(WASP_STATIC_PLUGINS)
WASP_SCRIPT_PLUGIN_ENTRY(Example);
#endif

namespace {
std::unique_ptr<Engine> MakeScriptingEngine() {
#if defined(WASP_STATIC_PLUGINS)
    auto engine = MakeTestEngine();
    if (engine && !engine->Scripts().RegisterLanguage(*wasp_script_plugin_entry_Example(WASP_API_VERSION))) return nullptr;
    return engine;
#else
    return MakeTestEngine(".");
#endif
}
} // namespace

WASP_TEST(ExamplePluginLoadsAndRuns) {
    auto engine = MakeScriptingEngine();
    WASP_REQUIRE(engine);
    // Shared builds load every plugin in the folder (Example and Lua).
    bool found = false;
    for (u32 i = 0; i < engine->Scripts().LanguageCount(); ++i) found |= std::string(engine->Scripts().LanguageName(i)) == "Example";
    WASP_REQUIRE(found);

    const BehaviorInfo* spinner = engine->Behaviors().Find("ExampleSpinner");
    WASP_REQUIRE(spinner);
    WASP_CHECK(spinner->language == "Example");

    Scene* scene = engine->CreateScene("Test");
    Camera cam = scene->Create<Camera>("Cam"); // Transform-only behavior attaches to anything
    WASP_REQUIRE(scene->AddBehavior(cam.Id(), *spinner).IsOk());
    WASP_CHECK(scene->SetBehaviorProperty(cam.Id(), 0, "speed", Value::Of(2.0)).IsOk());
    engine->Tick(0.5f); // angle = 1 rad
    WASP_CHECK(std::fabs(cam.Rotation().y - std::sin(0.5f)) < 1e-5f);
}

WASP_TEST(ExamplePluginLoadsScriptFiles) {
    auto engine = MakeScriptingEngine();
    WASP_REQUIRE(engine);
    const char* path = "wasp_test_script.wex";
    if (FILE* file = std::fopen(path, "w")) {
        std::fputs("# test script\nspinner FastSpin 10\n", file);
        std::fclose(file);
    }
    WASP_CHECK(engine->Scripts().LoadFile(path).IsOk());
    WASP_CHECK(engine->Behaviors().Find("FastSpin") != nullptr);
    WASP_CHECK(engine->Scripts().LoadFile("script.unknown").Code() == ErrorCode::NotSupported);
    std::remove(path);
}
