// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// KTX 2.0 textures (our own reader, ADR 0021, 0024): 2D images in 8-bit
// formats (R, RG, RGB, RGBA, BGRA; UNORM or SRGB) stored plain or
// zstd-supercompressed (the zstd bundled with TheForge), become RGBA8 with a
// full mip chain. Block formats (BC1/3/4/5/7, ETC2/EAC, ASTC 4x4) keep their
// blocks and the levels in the file. Basis Universal (ETC1S/BasisLZ, UASTC)
// and other ASTC block sizes are kept encoded (TextureFormat::Ktx2Encoded) for
// FinishTexture to transcode.
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/ResourceManager.h>

#include <string>
#include <string_view>

namespace wasp {

bool IsKtx2(std::string_view data);
Result ParseKtx2(std::string_view data, TextureAsset& out, std::string& error);

} // namespace wasp
