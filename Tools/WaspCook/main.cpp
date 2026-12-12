// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// WaspCook: cooks a content folder into the folder a game ships (ADR 0023).
//
//   WaspCook <source dir> <output dir> [--plugins <dir>] [--module <library>]...
//
// --plugins loads the script language plugins of a folder, --module a native
// game module: whatever registers the types and behaviors the scenes use.
// Exit code 0 on success, 1 if any file failed to cook, 2 for bad arguments.
#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Resources/Cook.h>
#include <Wasp3D/Runtime/Engine.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

namespace {

int Usage() {
    std::fprintf(stderr, "usage: WaspCook <source dir> <output dir> [--plugins <dir>] [--module <library>]...\n");
    return 2;
}

} // namespace

int main(int argc, char** argv) {
    wasp::EngineConfig config;
    config.appName = "WaspCook";
    config.asyncResourceLoading = false;
    std::string source, output;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (std::strcmp(arg, "--plugins") == 0 && i + 1 < argc) config.pluginDirectory = argv[++i];
        else if (std::strcmp(arg, "--module") == 0 && i + 1 < argc) config.gameModules.push_back(argv[++i]);
        else if (std::strncmp(arg, "--", 2) == 0) return Usage();
        else if (source.empty()) source = arg;
        else if (output.empty()) output = arg;
        else return Usage();
    }
    if (source.empty() || output.empty()) return Usage();

    std::unique_ptr<wasp::Engine> engine;
    if (wasp::Result r = wasp::Engine::Create(config, engine); !r.IsOk()) {
        std::fprintf(stderr, "WaspCook: engine creation failed: %s\n", r.Message());
        return 1;
    }
    wasp::CookReport report;
    const wasp::Result r = wasp::CookContent(*engine, source, output, report);
    std::printf("WaspCook: %u resources, %u scenes, %u files copied -> %s\n", report.resources, report.scenes, report.copied, output.c_str());
    for (const std::string& w : report.warnings) std::printf("  warning: %s\n", w.c_str());
    for (const std::string& e : report.errors) std::fprintf(stderr, "  error: %s\n", e.c_str());
    if (!r.IsOk()) {
        std::fprintf(stderr, "WaspCook: %u file(s) failed\n", unsigned(report.errors.size()));
        return 1;
    }
    return 0;
}
