// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "TextureLoader.h"

#include "StbImage.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <mutex>

namespace wasp {
namespace {

constexpr u32 kMaxTextureSize = 16384;

void MakeSolid(TextureAsset& out, u8 r, u8 g, u8 b) {
    out.width = out.height = 1;
    out.mips = {{r, g, b, 255}};
}

} // namespace

bool MakeBuiltinTexture(std::string_view name, TextureAsset& out) {
    out = {};
    if (name == "builtin:white") MakeSolid(out, 255, 255, 255);
    else if (name == "builtin:black") MakeSolid(out, 0, 0, 0);
    else if (name == "builtin:normal") { // flat tangent-space normal, linear data
        MakeSolid(out, 128, 128, 255);
        out.srgb = false;
    }
    else if (name == "builtin:checker") {
        out.width = out.height = 64;
        std::vector<u8> pixels(64 * 64 * 4);
        for (u32 y = 0; y < 64; ++y)
            for (u32 x = 0; x < 64; ++x) {
                const u8 v = ((x / 8 + y / 8) % 2) ? 255 : 64;
                u8* p = &pixels[(y * 64 + x) * 4];
                p[0] = p[1] = p[2] = v;
                p[3] = 255;
            }
        out.mips.push_back(std::move(pixels));
    } else {
        return false;
    }
    GenerateMips(out);
    return true;
}

void GenerateMips(TextureAsset& texture) {
    // Continue the chain from the last level present.
    u32 w = texture.width, h = texture.height;
    for (usize level = 1; level < texture.mips.size(); ++level) w = std::max(1u, w / 2), h = std::max(1u, h / 2);
    while (w > 1 || h > 1) {
        const std::vector<u8>& src = texture.mips.back();
        const u32 nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
        std::vector<u8> dst(usize(nw) * nh * 4);
        for (u32 y = 0; y < nh; ++y)
            for (u32 x = 0; x < nw; ++x) {
                const u32 x0 = std::min(x * 2, w - 1), x1 = std::min(x * 2 + 1, w - 1);
                const u32 y0 = std::min(y * 2, h - 1), y1 = std::min(y * 2 + 1, h - 1);
                for (u32 c = 0; c < 4; ++c) {
                    const u32 sum = u32(src[(usize(y0) * w + x0) * 4 + c]) + src[(usize(y0) * w + x1) * 4 + c] +
                                    src[(usize(y1) * w + x0) * 4 + c] + src[(usize(y1) * w + x1) * 4 + c];
                    dst[(usize(y) * nw + x) * 4 + c] = u8((sum + 2) / 4);
                }
            }
        texture.mips.push_back(std::move(dst));
        w = nw;
        h = nh;
    }
}

Result ParseTga(std::string_view data, TextureAsset& out, std::string& error) {
    out = {};
    auto fail = [&](const char* message) {
        error = std::string("TGA: ") + message;
        out = {};
        return Result{ErrorCode::InvalidArgument, error.c_str()};
    };
    const auto* bytes = reinterpret_cast<const u8*>(data.data());
    if (data.size() < 18) return fail("file too small");
    const u8 idLength = bytes[0];
    const u8 colorMapType = bytes[1];
    const u8 imageType = bytes[2];
    const u32 width = u32(bytes[12]) | (u32(bytes[13]) << 8);
    const u32 height = u32(bytes[14]) | (u32(bytes[15]) << 8);
    const u8 bpp = bytes[16];
    const u8 descriptor = bytes[17];
    if (colorMapType != 0) return fail("color-mapped images are not supported");
    const bool rle = imageType == 10 || imageType == 11;
    const bool gray = imageType == 3 || imageType == 11;
    if (imageType != 2 && imageType != 3 && imageType != 10 && imageType != 11) return fail("unsupported image type (supported: true-color, grayscale, RLE)");
    if (gray ? bpp != 8 : (bpp != 24 && bpp != 32)) return fail("unsupported bits per pixel");
    if (width == 0 || height == 0 || width > kMaxTextureSize || height > kMaxTextureSize) return fail("bad image size");

    const usize pixelBytes = bpp / 8;
    const usize count = usize(width) * height;
    usize pos = 18 + idLength;
    std::vector<u8> rgba(count * 4);
    auto readPixel = [&](usize at, u8* dst) {
        const u8* p = bytes + at;
        if (gray) {
            dst[0] = dst[1] = dst[2] = p[0];
            dst[3] = 255;
        } else { // stored BGR(A)
            dst[0] = p[2];
            dst[1] = p[1];
            dst[2] = p[0];
            dst[3] = pixelBytes == 4 ? p[3] : 255;
        }
    };
    if (!rle) {
        if (data.size() < pos || data.size() - pos < count * pixelBytes) return fail("pixel data ends early");
        for (usize i = 0; i < count; ++i) readPixel(pos + i * pixelBytes, &rgba[i * 4]);
    } else {
        usize i = 0;
        while (i < count) {
            if (pos >= data.size()) return fail("RLE data ends early");
            const u8 header = bytes[pos++];
            const usize run = usize(header & 0x7f) + 1;
            if (run > count - i) return fail("RLE packet runs past the image");
            if (header & 0x80) {
                if (data.size() - pos < pixelBytes) return fail("RLE data ends early");
                u8 pixel[4];
                readPixel(pos, pixel);
                pos += pixelBytes;
                for (usize k = 0; k < run; ++k) std::memcpy(&rgba[(i + k) * 4], pixel, 4);
            } else {
                if (data.size() - pos < run * pixelBytes) return fail("RLE data ends early");
                for (usize k = 0; k < run; ++k) readPixel(pos + k * pixelBytes, &rgba[(i + k) * 4]);
                pos += run * pixelBytes;
            }
            i += run;
        }
    }
    // Origin: bit 5 set = top-left; otherwise bottom-left (flip). Bit 4 = right-to-left (mirror).
    const usize row = usize(width) * 4;
    if (!(descriptor & 0x20))
        for (u32 y = 0; y < height / 2; ++y) std::swap_ranges(rgba.begin() + std::ptrdiff_t(y * row), rgba.begin() + std::ptrdiff_t((y + 1) * row),
                                                              rgba.begin() + std::ptrdiff_t((height - 1 - y) * row));
    if (descriptor & 0x10)
        for (u32 y = 0; y < height; ++y)
            for (u32 x = 0; x < width / 2; ++x)
                for (u32 c = 0; c < 4; ++c) std::swap(rgba[y * row + x * 4 + c], rgba[y * row + (width - 1 - x) * 4 + c]);

    out.width = width;
    out.height = height;
    out.mips.push_back(std::move(rgba));
    GenerateMips(out);
    return Result::Ok();
}

Result ParseImage(std::string_view data, TextureAsset& out, std::string& error) {
    out = {};
    if (data.size() > usize(INT_MAX)) {
        error = "image file too large";
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    // stb_image keeps its last error in a global: one decode at a time.
    static std::mutex s_stbMutex;
    std::lock_guard lock(s_stbMutex);
    const auto* bytes = reinterpret_cast<const unsigned char*>(data.data());
    const int length = int(data.size());
    int width = 0, height = 0;
    // Check the size from the header before decoding allocates anything.
    if (!wasp_stbi_info(bytes, length, &width, &height)) {
        error = std::string("image: ") + wasp_stbi_failure_reason();
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    if (width <= 0 || height <= 0 || u32(width) > kMaxTextureSize || u32(height) > kMaxTextureSize) {
        error = "image: bad image size (max " + std::to_string(kMaxTextureSize) + ")";
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    unsigned char* pixels = wasp_stbi_load_rgba(bytes, length, &width, &height);
    if (!pixels) {
        error = std::string("image: ") + wasp_stbi_failure_reason();
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    out.width = u32(width);
    out.height = u32(height);
    out.mips.emplace_back(pixels, pixels + usize(width) * usize(height) * 4);
    wasp_stbi_free(pixels);
    GenerateMips(out);
    return Result::Ok();
}

} // namespace wasp
