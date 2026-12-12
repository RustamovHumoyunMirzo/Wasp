// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Asset cooking (ADR 0023): turns a content folder of source files into the
// folder a game ships. Every resource is stored decoded ("cooked"), so loading
// it skips parsing, image decoding and mip generation; text scenes become
// binary scenes at the same paths. Tools/WaspCook is the command line front end.
//
// Output layout:
//   cooked.manifest              which resource (kind + path) is in which blob
//   Cooked/<hash>.wca            one blob per resource (format: Engine/Source/Resources/CookedAsset.h)
//   <scene>.wscene               binary scene (LoadSceneFile reads both formats)
//   anything else                copied as is (scripts, unknown files)
// Source files whose every use was cooked (images, .obj, .wav, .wmat, fonts,
// .wprefab, .gltf/.glb with their .bin buffers) are not copied.
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Core/Types.h>

#include <string>
#include <string_view>
#include <vector>

namespace wasp {

class Engine;

struct CookReport {
    u32 resources = 0; // cooked blobs written
    u32 scenes = 0;    // text scenes written as binary
    u32 copied = 0;    // files copied unchanged
    std::vector<std::string> errors;   // files that could not be cooked (the cook result is an error)
    std::vector<std::string> warnings; // parts skipped (for example a glTF material that does not parse)
};

// Cooks every file under 'sourceDirectory' (UTF-8) into 'outputDirectory',
// which must not be inside it. The engine supplies the types and behaviors
// that scenes use: load its game modules and script plugins first. Script
// files of registered languages are loaded before scenes are converted, so
// scripted behaviors resolve. Uses engine.Resources() with its content
// directory set to the source (restored afterwards). Continues past errors and
// reports them all; the result is the first error.
WASP_API Result CookContent(Engine& engine, std::string_view sourceDirectory, std::string_view outputDirectory, CookReport& report);

} // namespace wasp
