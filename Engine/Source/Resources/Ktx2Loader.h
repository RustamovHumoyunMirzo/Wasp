// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// KTX 2.0 textures (our own reader, ADR 0021): 2D images in 8-bit formats
// (R, RG, RGB, RGBA, BGRA; UNORM or SRGB), stored plain or zstd-supercompressed
// (zstd: the copy bundled with TheForge). Mip levels in the file are used;
// missing ones are generated. Basis Universal (BasisLZ, UASTC) and GPU block
// formats (BCn, ETC2, ASTC) are refused with a message.
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/ResourceManager.h>

#include <string>
#include <string_view>

namespace wasp {

bool IsKtx2(std::string_view data);
Result ParseKtx2(std::string_view data, TextureAsset& out, std::string& error);

} // namespace wasp
