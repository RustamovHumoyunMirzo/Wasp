// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Audio clip decoding (our own, no dependency): RIFF WAVE with integer PCM
// (8/16/24/32-bit), IEEE float (32/64-bit) and WAVE_FORMAT_EXTENSIBLE wrapping
// either. Output: interleaved float samples in [-1, 1].
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/ResourceManager.h>

#include <string>
#include <string_view>

namespace wasp {

// "builtin:silence": 0.1 s of mono silence at 44.1 kHz.
bool MakeBuiltinAudioClip(std::string_view name, AudioClipAsset& out);
Result ParseWav(std::string_view data, AudioClipAsset& out, std::string& error);

} // namespace wasp
