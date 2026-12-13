// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "TextureTranscode.h"

#include "TextureLoader.h"

#include <basisu_transcoder.h>
#include <basisu_transcoder_internal.h>

#include <algorithm>
#include <cstring>
#include <mutex>

namespace wasp {
namespace {

constexpr u32 Bit(TextureFormat f) { return TextureFormatBit(f); }

// The transcoder's lookup tables (also used by the ASTC and BC7 decoders); built once.
void InitBasis() {
    static std::once_flag once;
    std::call_once(once, [] { basist::basisu_transcoder_init(); });
}

Result Fail(std::string& error, std::string message) {
    error = std::move(message);
    return {ErrorCode::InvalidArgument, error.c_str()};
}

// The block format to transcode a Basis source to, best first; RGBA8 when none fits.
TextureFormat PickTarget(u32 gpu, bool alpha, bool aligned) {
    if (!aligned) return TextureFormat::RGBA8;
    if (gpu & Bit(TextureFormat::BC7)) return TextureFormat::BC7;
    if (gpu & Bit(TextureFormat::ASTC_4x4)) return TextureFormat::ASTC_4x4;
    if (alpha && (gpu & Bit(TextureFormat::ETC2_RGBA))) return TextureFormat::ETC2_RGBA;
    if (!alpha && (gpu & Bit(TextureFormat::ETC2_RGB))) return TextureFormat::ETC2_RGB;
    if (alpha && (gpu & Bit(TextureFormat::BC3))) return TextureFormat::BC3;
    if (!alpha && (gpu & Bit(TextureFormat::BC1))) return TextureFormat::BC1;
    return TextureFormat::RGBA8;
}

basist::transcoder_texture_format BasisFormat(TextureFormat f) {
    switch (f) {
    case TextureFormat::BC1: return basist::transcoder_texture_format::cTFBC1_RGB;
    case TextureFormat::BC3: return basist::transcoder_texture_format::cTFBC3_RGBA;
    case TextureFormat::BC7: return basist::transcoder_texture_format::cTFBC7_RGBA;
    case TextureFormat::ETC2_RGB: return basist::transcoder_texture_format::cTFETC1_RGB; // ETC1 is a subset of ETC2
    case TextureFormat::ETC2_RGBA: return basist::transcoder_texture_format::cTFETC2_RGBA;
    case TextureFormat::ASTC_4x4: return basist::transcoder_texture_format::cTFASTC_LDR_4x4_RGBA;
    default: return basist::transcoder_texture_format::cTFRGBA32;
    }
}

Result Transcode(TextureAsset& t, u32 gpu, std::string& error) {
    InitBasis();
    const std::vector<u8> source = std::move(t.mips[0]);
    t.mips.clear();
    basist::ktx2_transcoder transcoder;
    if (!transcoder.init(source.data(), u32(source.size())))
        return Fail(error, "KTX2: the Basis Universal transcoder cannot read this file");
    if (transcoder.is_hdr()) return Fail(error, "KTX2: HDR Basis Universal textures are not supported");
    if (transcoder.get_faces() != 1 || transcoder.get_layers() > 1)
        return Fail(error, "KTX2: only 2D textures are supported (no arrays or cube maps)");
    if (!transcoder.start_transcoding()) return Fail(error, "KTX2: Basis Universal data is corrupt");
    t.width = transcoder.get_width();
    t.height = transcoder.get_height();
    const bool aligned = t.width % 4 == 0 && t.height % 4 == 0;
    const TextureFormat target = PickTarget(gpu, transcoder.get_has_alpha() != 0, aligned);
    const u32 levels = std::max(1u, transcoder.get_levels());
    for (u32 level = 0; level < levels; ++level) {
        const u32 w = std::max(1u, t.width >> level), h = std::max(1u, t.height >> level);
        std::vector<u8> out(TextureLevelSize(target, w, h));
        const u32 units = target == TextureFormat::RGBA8 ? w * h : u32(out.size() / (target == TextureFormat::BC1 || target == TextureFormat::ETC2_RGB ? 8 : 16));
        if (!transcoder.transcode_image_level(level, 0, 0, out.data(), units, BasisFormat(target)))
            return Fail(error, "KTX2: transcoding level " + std::to_string(level) + " failed");
        t.mips.push_back(std::move(out));
    }
    t.format = target;
    if (target == TextureFormat::RGBA8) GenerateMips(t);
    return Result::Ok();
}

// CPU decoding of one 4x4 block to RGBA8 pixels; false if the block is invalid.
bool DecodeBlock(TextureFormat format, bool srgb, const u8* block, u8 (&rgba)[64]) {
    basist::color_rgba pixels[16];
    for (basist::color_rgba& p : pixels) p.set(0, 0, 0, 255);
    switch (format) {
    case TextureFormat::BC1: basist::bcu::unpack_bc1(block, pixels, true); break;
    case TextureFormat::BC3: basist::bcu::unpack_bc3(block, pixels); break;
    case TextureFormat::BC4: basist::bcu::unpack_bc4(block, &pixels[0].r, 4); break;
    case TextureFormat::BC5: basist::bcu::unpack_bc5(block, pixels); break;
    case TextureFormat::BC7:
        if (!basist::bc7u::unpack_bc7(block, pixels)) return false;
        break;
    case TextureFormat::ASTC_4x4: {
        astc_helpers::log_astc_block logical;
        if (!astc_helpers::unpack_block(block, logical, 4, 4)) return false;
        return astc_helpers::decode_block(logical, rgba, 4, 4, srgb ? astc_helpers::cDecodeModeSRGB8 : astc_helpers::cDecodeModeLDR8);
    }
    default: return false;
    }
    for (u32 i = 0; i < 16; ++i) std::memcpy(&rgba[i * 4], pixels[i].m_comps, 4);
    return true;
}

Result Decode(TextureAsset& t, std::string& error) {
    if (t.format == TextureFormat::ETC2_RGB || t.format == TextureFormat::ETC2_RGBA || t.format == TextureFormat::EAC_R11 ||
        t.format == TextureFormat::EAC_RG11)
        return Fail(error, std::string("KTX2: ") + TextureFormatName(t.format) +
                               " needs a GPU that samples ETC2/EAC (most mobile GPUs); Basis Universal textures work everywhere");
    InitBasis();
    const usize blockBytes = TextureLevelSize(t.format, 4, 4);
    std::vector<std::vector<u8>> decoded;
    for (usize level = 0; level < t.mips.size(); ++level) {
        const u32 w = std::max(1u, t.width >> level), h = std::max(1u, t.height >> level);
        const u32 bw = (w + 3) / 4, bh = (h + 3) / 4;
        std::vector<u8> rgba(usize(w) * h * 4);
        for (u32 by = 0; by < bh; ++by)
            for (u32 bx = 0; bx < bw; ++bx) {
                u8 pixels[64];
                if (!DecodeBlock(t.format, t.srgb, &t.mips[level][(usize(by) * bw + bx) * blockBytes], pixels))
                    return Fail(error, std::string("KTX2: invalid ") + TextureFormatName(t.format) + " block in level " + std::to_string(level));
                for (u32 y = 0; y < 4 && by * 4 + y < h; ++y)
                    for (u32 x = 0; x < 4 && bx * 4 + x < w; ++x)
                        std::memcpy(&rgba[(usize(by * 4 + y) * w + bx * 4 + x) * 4], &pixels[(y * 4 + x) * 4], 4);
            }
        decoded.push_back(std::move(rgba));
    }
    t.mips = std::move(decoded);
    t.format = TextureFormat::RGBA8;
    GenerateMips(t);
    return Result::Ok();
}

} // namespace

Result FinishTexture(TextureAsset& t, u32 gpu, std::string& error) {
    if (gpu == kKeepTextureFormats || t.format == TextureFormat::RGBA8) return Result::Ok();
    gpu |= Bit(TextureFormat::RGBA8);
    if (t.mips.empty()) return Fail(error, "texture has no data");
    if (t.format == TextureFormat::Ktx2Encoded) return Transcode(t, gpu, error);
    const bool aligned = t.width % 4 == 0 && t.height % 4 == 0;
    if ((gpu & Bit(t.format)) && aligned) return Result::Ok();
    return Decode(t, error);
}

const char* TextureFormatName(TextureFormat format) {
    static constexpr const char* kNames[] = {"RGBA8", "BC1",     "BC3",      "BC4",      "BC5",         "BC7",
                                             "ETC2 RGB", "ETC2 RGBA", "EAC R11", "EAC RG11", "ASTC 4x4", "KTX2 (encoded)"};
    static_assert(std::size(kNames) == usize(TextureFormat::Count));
    return u32(format) < std::size(kNames) ? kNames[u32(format)] : "unknown";
}

usize TextureLevelSize(TextureFormat format, u32 width, u32 height) {
    const usize blocks = usize((width + 3) / 4) * ((height + 3) / 4);
    switch (format) {
    case TextureFormat::RGBA8: return usize(width) * height * 4;
    case TextureFormat::BC1:
    case TextureFormat::BC4:
    case TextureFormat::ETC2_RGB:
    case TextureFormat::EAC_R11: return blocks * 8;
    case TextureFormat::Ktx2Encoded:
    case TextureFormat::Count: return 0;
    default: return blocks * 16;
    }
}

} // namespace wasp
