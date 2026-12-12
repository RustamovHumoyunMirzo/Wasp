// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Font loading: TrueType (.ttf, glyf outlines) and OpenType (.otf, CFF) through
// the stb_truetype bundled with TheForge (ADR 0017). The table directory is
// validated against the file size before stb_truetype sees the data.
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/ResourceManager.h>

#include <string>
#include <string_view>

namespace wasp {

Result ParseFont(std::string_view data, FontAsset& out, std::string& error);

} // namespace wasp
