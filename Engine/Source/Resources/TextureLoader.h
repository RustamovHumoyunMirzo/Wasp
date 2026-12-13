// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Texture decoding: TGA with our own decoder (uncompressed and RLE; true-color
// 24/32-bit and 8-bit grayscale), PNG and JPEG through stb_image, plus built-in
// textures. Output is RGBA8 with a full box-filtered mip chain.
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/ResourceManager.h>

#include <string>
#include <string_view>

namespace wasp {

// "builtin:white", "builtin:black", "builtin:normal" (flat normal map),
// "builtin:checker" (8x8 tiles, 64x64). False otherwise.
bool MakeBuiltinTexture(std::string_view name, TextureAsset& out);

// On error, 'error' holds the reason and the Result points into it.
Result ParseTga(std::string_view data, TextureAsset& out, std::string& error);
// PNG and JPEG through stb_image (ADR 0016). Thread-safe (serialized internally).
Result ParseImage(std::string_view data, TextureAsset& out, std::string& error);

// Completes an RGBA8 chain down to 1x1 from its last level (2x2 box filter,
// odd edges clamped).
void GenerateMips(TextureAsset& texture);

} // namespace wasp
