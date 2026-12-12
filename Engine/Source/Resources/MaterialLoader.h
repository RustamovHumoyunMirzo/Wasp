// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Material text format (.wmat):
//   wasp-material 1
//   baseColor 1 0.5 0.5 1          # RGBA, multiplies object color and texture
//   baseTexture "Textures/a.tga"   # optional; empty / absent: white
// '#' starts a comment. Unknown keys are skipped with a warning (newer files load).
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/ResourceManager.h>

#include <string>
#include <string_view>

namespace wasp {

constexpr int kMaterialTextVersion = 1;

// "builtin:default": white, no texture.
bool MakeBuiltinMaterial(std::string_view name, MaterialAsset& out);
Result ParseMaterial(std::string_view text, MaterialAsset& out, std::string& error);

} // namespace wasp
