// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "Ktx2Loader.h"

#include "TextureLoader.h"

#include <zstd.h>

#include <algorithm>
#include <cstring>

namespace wasp {
namespace {

constexpr char kIdentifier[12] = {'\xAB', 'K', 'T', 'X', ' ', '2', '0', '\xBB', '\r', '\n', '\x1A', '\n'};
constexpr u32 kMaxSize = 16384;
constexpr usize kHeaderSize = 80; // identifier + 9 u32 + 4 index u32 + 2 u64

u32 Le32(const char* p) {
    const auto* b = reinterpret_cast<const u8*>(p);
    return u32(b[0]) | (u32(b[1]) << 8) | (u32(b[2]) << 16) | (u32(b[3]) << 24);
}
u64 Le64(const char* p) { return u64(Le32(p)) | (u64(Le32(p + 4)) << 32); }

// The 8-bit VkFormats we read: components, sRGB, and whether red/blue are swapped.
struct Format {
    u32 vkFormat;
    u32 components;
    bool srgb;
    bool bgr;
};
constexpr Format kFormats[] = {
    {9, 1, false, false},  {15, 1, true, false},  // R8
    {16, 2, false, false}, {22, 2, true, false},  // R8G8
    {23, 3, false, false}, {29, 3, true, false},  // R8G8B8
    {30, 3, false, true},  {36, 3, true, true},   // B8G8R8
    {37, 4, false, false}, {43, 4, true, false},  // R8G8B8A8
    {44, 4, false, true},  {50, 4, true, true},   // B8G8R8A8
};

Result Fail(std::string& error, std::string message) {
    error = "KTX2: " + std::move(message);
    return {ErrorCode::InvalidArgument, error.c_str()};
}

std::string Describe(u32 vkFormat) {
    if (vkFormat == 0) return "Basis Universal (UASTC or ETC1S) payload";
    if (vkFormat >= 131 && vkFormat <= 146) return "BC block-compressed format";
    if (vkFormat >= 147 && vkFormat <= 156) return "ETC2/EAC block-compressed format";
    if ((vkFormat >= 157 && vkFormat <= 184) || (vkFormat >= 1000066000 && vkFormat <= 1000066013)) return "ASTC block-compressed format";
    return "VkFormat " + std::to_string(vkFormat);
}

} // namespace

bool IsKtx2(std::string_view data) { return data.size() >= 12 && std::memcmp(data.data(), kIdentifier, 12) == 0; }

Result ParseKtx2(std::string_view data, TextureAsset& out, std::string& error) {
    out = {};
    if (!IsKtx2(data)) return Fail(error, "not a KTX 2.0 file");
    if (data.size() < kHeaderSize) return Fail(error, "file too small");
    const char* h = data.data();
    const u32 vkFormat = Le32(h + 12);
    const u32 width = Le32(h + 20), height = Le32(h + 24), depth = Le32(h + 28);
    const u32 layers = Le32(h + 32), faces = Le32(h + 36), levelCount = Le32(h + 40), scheme = Le32(h + 44);
    if (scheme == 1) return Fail(error, "BasisLZ (ETC1S) supercompression needs a Basis Universal transcoder, which Wasp does not include");
    if (scheme != 0 && scheme != 2) return Fail(error, "unsupported supercompression scheme " + std::to_string(scheme) + " (supported: none, zstd)");
    const Format* format = nullptr;
    for (const Format& f : kFormats)
        if (f.vkFormat == vkFormat) format = &f;
    if (!format) return Fail(error, Describe(vkFormat) + " is not supported (8-bit R/RG/RGB/RGBA/BGRA only)");
    if (depth > 1 || layers > 1 || faces != 1) return Fail(error, "only 2D textures are supported (no arrays, cube maps or 3D)");
    if (width == 0 || height == 0 || width > kMaxSize || height > kMaxSize) return Fail(error, "bad image size (max " + std::to_string(kMaxSize) + ")");
    u32 full = 1; // levels of a full chain down to 1x1
    for (u32 w = width, hh = height; w > 1 || hh > 1; w = std::max(1u, w / 2), hh = std::max(1u, hh / 2)) ++full;
    const u32 levels = levelCount == 0 ? 1 : levelCount; // 0: generate the chain
    if (levels > full) return Fail(error, "more mip levels than the image size allows");
    if (data.size() < kHeaderSize + usize(levels) * 24) return Fail(error, "level index runs past the end of the file");

    out.width = width;
    out.height = height;
    out.srgb = format->srgb;
    for (u32 level = 0; level < levels; ++level) {
        const u32 w = std::max(1u, width >> level), hgt = std::max(1u, height >> level);
        const char* entry = h + kHeaderSize + usize(level) * 24;
        const u64 offset = Le64(entry), length = Le64(entry + 8), uncompressed = Le64(entry + 16);
        if (offset > data.size() || length > data.size() - offset) return Fail(error, "level " + std::to_string(level) + " runs past the end of the file");
        const usize expected = usize(w) * hgt * format->components;
        std::string_view stored = data.substr(usize(offset), usize(length));
        std::string inflated;
        if (scheme == 2) {
            if (uncompressed != expected) return Fail(error, "level " + std::to_string(level) + " has the wrong uncompressed size");
            inflated.resize(expected);
            const size_t got = ZSTD_decompress(inflated.data(), inflated.size(), stored.data(), stored.size());
            if (ZSTD_isError(got) || got != expected) return Fail(error, "level " + std::to_string(level) + ": zstd data is corrupt");
            stored = inflated;
        } else if (stored.size() != expected) {
            return Fail(error, "level " + std::to_string(level) + " has the wrong size");
        }
        std::vector<u8> rgba(usize(w) * hgt * 4);
        const auto* src = reinterpret_cast<const u8*>(stored.data());
        for (usize p = 0; p < usize(w) * hgt; ++p) {
            const u8* s = src + p * format->components;
            u8* d = &rgba[p * 4];
            switch (format->components) {
            case 1: d[0] = s[0], d[1] = 0, d[2] = 0, d[3] = 255; break;
            case 2: d[0] = s[0], d[1] = s[1], d[2] = 0, d[3] = 255; break;
            case 3: d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = 255; break;
            default: d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = s[3]; break;
            }
            if (format->bgr) std::swap(d[0], d[2]);
        }
        out.mips.push_back(std::move(rgba));
    }
    // Missing levels (none in the file, or a partial chain) are generated.
    if (out.mips.size() == 1) GenerateMips(out);
    else if (out.mips.size() < full) {
        TextureAsset tail;
        tail.width = std::max(1u, width >> (out.mips.size() - 1));
        tail.height = std::max(1u, height >> (out.mips.size() - 1));
        tail.mips.push_back(out.mips.back());
        GenerateMips(tail);
        for (usize i = 1; i < tail.mips.size(); ++i) out.mips.push_back(std::move(tail.mips[i]));
    }
    return Result::Ok();
}

} // namespace wasp
