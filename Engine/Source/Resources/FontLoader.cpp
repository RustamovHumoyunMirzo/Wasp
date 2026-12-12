// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "FontLoader.h"

#include "StbTrueType.h"

#include <algorithm>
#include <cstring>

namespace wasp {
namespace {

constexpr usize kMaxFontBytes = usize(64) << 20;
constexpr int kFirst[] = {0x20, 0xA0};  // ASCII printable, Latin-1 supplement
constexpr int kCounts[] = {0x5F, 0x60}; // U+0020-U+007E, U+00A0-U+00FF
constexpr u32 kGlyphCount = 0x5F + 0x60;

u16 Be16(const u8* p) { return u16((p[0] << 8) | p[1]); }
u32 Be32(const u8* p) { return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | u32(p[3]); }

// Checks the sfnt table directory of the font at 'offset': every table inside
// the file, and the tables stb_truetype needs present.
bool ValidateSfnt(const u8* data, usize size, usize offset, std::string& why) {
    if (offset > size || size - offset < 12) return why = "file too small", false;
    const u32 version = Be32(data + offset);
    if (version != 0x00010000u && version != 0x4F54544Fu /*OTTO*/ && version != 0x74727565u /*true*/)
        return why = "not a TrueType/OpenType font", false;
    const u16 tables = Be16(data + offset + 4);
    if (tables == 0 || size - offset - 12 < usize(tables) * 16) return why = "table directory runs past the end of the file", false;
    bool cmap = false, head = false, hhea = false, hmtx = false, maxp = false, glyf = false, loca = false, cff = false;
    for (u16 i = 0; i < tables; ++i) {
        const u8* record = data + offset + 12 + usize(i) * 16;
        const u32 tableOffset = Be32(record + 8), length = Be32(record + 12);
        if (tableOffset > size || length > size - tableOffset) return why = "a table runs past the end of the file", false;
        const std::string_view tag(reinterpret_cast<const char*>(record), 4);
        cmap |= tag == "cmap";
        head |= tag == "head";
        hhea |= tag == "hhea";
        hmtx |= tag == "hmtx";
        maxp |= tag == "maxp";
        glyf |= tag == "glyf";
        loca |= tag == "loca";
        cff |= tag == "CFF ";
    }
    if (!(cmap && head && hhea && hmtx && maxp)) return why = "required tables missing (cmap, head, hhea, hmtx, maxp)", false;
    if (!(glyf && loca) && !cff) return why = "no glyph outlines (glyf/loca or CFF)", false;
    return true;
}

// Decodes one UTF-8 code point; invalid bytes become U+FFFD.
u32 NextCodepoint(std::string_view& s) {
    const u8 c = u8(s[0]);
    int length = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
    if (length == 0 || usize(length) > s.size()) {
        s.remove_prefix(1);
        return 0xFFFD;
    }
    u32 cp = length == 1 ? c : length == 2 ? (c & 0x1Fu) : length == 3 ? (c & 0x0Fu) : (c & 0x07u);
    for (int i = 1; i < length; ++i) {
        const u8 cc = u8(s[usize(i)]);
        if ((cc >> 6) != 0x2) {
            s.remove_prefix(1);
            return 0xFFFD;
        }
        cp = (cp << 6) | (cc & 0x3Fu);
    }
    s.remove_prefix(usize(length));
    return cp;
}

} // namespace

Result ParseFont(std::string_view text, FontAsset& out, std::string& error) {
    out = {};
    const auto* data = reinterpret_cast<const u8*>(text.data());
    const usize size = text.size();
    std::string why;
    if (size > kMaxFontBytes) why = "font file too large";
    else if (size >= 12 && std::memcmp(data, "ttcf", 4) == 0) {
        // Collection: validate the first font, which is the one used.
        if (Be32(data + 8) == 0) why = "empty font collection";
        else ValidateSfnt(data, size, Be32(data + 12), why);
    } else {
        ValidateSfnt(data, size, 0, why);
    }
    if (!why.empty()) {
        error = "font: " + why;
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    out.data.assign(data, data + size);
    if (!wasp_stbtt_metrics(out.data.data(), &out.ascent, &out.descent, &out.lineGap)) {
        error = "font: cannot be read";
        out = {};
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    return Result::Ok();
}

const FontGlyph* FontAtlas::Find(u32 codepoint) const {
    auto it = std::lower_bound(glyphs.begin(), glyphs.end(), codepoint, [](const FontGlyph& g, u32 cp) { return g.codepoint < cp; });
    return it != glyphs.end() && it->codepoint == codepoint ? &*it : nullptr;
}

f32 FontScale(const FontAsset& font, f32 pixelHeight) {
    return font.data.empty() ? 0.f : wasp_stbtt_scale_for_pixel_height(font.data.data(), pixelHeight);
}

Result BakeFontAtlas(const FontAsset& font, f32 pixelHeight, FontAtlas& out) {
    out = {};
    if (font.data.empty()) return {ErrorCode::InvalidArgument, "font has no data"};
    if (!(pixelHeight >= 1.f && pixelHeight <= 512.f)) return {ErrorCode::InvalidArgument, "font pixel height must be 1..512"};
    WaspStbttGlyph packed[kGlyphCount];
    for (u32 side = 128; side <= 4096; side *= 2) {
        std::vector<u8> pixels(usize(side) * side);
        const int r = wasp_stbtt_pack(font.data.data(), pixelHeight, kFirst, kCounts, 2, pixels.data(), int(side), int(side), packed);
        if (r < 0) return {ErrorCode::Internal, "font rasterization failed"};
        if (r == 0) continue; // did not fit: try a larger atlas
        const f32 scale = FontScale(font, pixelHeight);
        out.pixelHeight = pixelHeight;
        out.ascent = f32(font.ascent) * scale;
        out.descent = f32(font.descent) * scale;
        out.lineGap = f32(font.lineGap) * scale;
        out.width = out.height = side;
        out.alpha = std::move(pixels);
        out.glyphs.reserve(kGlyphCount);
        u32 i = 0;
        for (int range = 0; range < 2; ++range)
            for (int k = 0; k < kCounts[range]; ++k, ++i) {
                const WaspStbttGlyph& g = packed[i];
                out.glyphs.push_back({u32(kFirst[range] + k), g.x0, g.y0, u16(g.x1 - g.x0), u16(g.y1 - g.y0), g.xoff, g.yoff, g.xadvance});
            }
        return Result::Ok();
    }
    return {ErrorCode::InvalidArgument, "glyphs do not fit a 4096x4096 atlas at this pixel height"};
}

f32 MeasureText(const FontAsset& font, std::string_view utf8, f32 pixelHeight) {
    const f32 scale = FontScale(font, pixelHeight);
    if (scale <= 0.f) return 0.f;
    i64 units = 0;
    while (!utf8.empty()) units += wasp_stbtt_advance(font.data.data(), int(NextCodepoint(utf8)));
    return f32(units) * scale;
}

} // namespace wasp
