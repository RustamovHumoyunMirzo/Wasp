// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Wasp3D.h>

#include "WaspTest.h"

#include <memory>

inline std::unique_ptr<wasp::Engine> MakeTestEngine(const char* pluginDirectory = "") {
    wasp::EngineConfig config;
    config.appName = "WaspTests";
    config.pluginDirectory = pluginDirectory;
    std::unique_ptr<wasp::Engine> engine;
    if (!wasp::Engine::Create(config, engine)) return nullptr;
    return engine;
}
