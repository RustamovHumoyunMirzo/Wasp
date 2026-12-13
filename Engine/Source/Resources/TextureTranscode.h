// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Turns a loaded texture into a format the GPU samples (ADR 0024): Basis
// Universal sources are transcoded (Basis Universal transcoder), block formats
// the GPU cannot read (or whose size is not a multiple of 4) are decoded to
// RGBA8. The only engine file that includes Basis Universal headers.
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/ResourceManager.h>

#include <string>

namespace wasp {

// Cooking: keep every format as loaded (Basis sources stay encoded).
constexpr u32 kKeepTextureFormats = ~0u;

// gpuFormats: TextureFormatBit mask (RGBA8 is implied).
Result FinishTexture(TextureAsset& texture, u32 gpuFormats, std::string& error);

} // namespace wasp
