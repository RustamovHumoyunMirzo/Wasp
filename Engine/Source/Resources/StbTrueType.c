/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * The only translation unit that compiles stb_truetype (MIT / public domain;
 * the copy bundled with TheForge, as modified by Dear ImGui: ADR 0017).
 * STBTT_STATIC keeps every stb symbol private to this file. Third-party code:
 * built without the engine's warning flags (Engine/CMakeLists.txt).
 */
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#include <stdlib.h>
#include <string.h>

#include "StbTrueType.h"

static int InitFont(stbtt_fontinfo* info, const unsigned char* font) {
    const int offset = stbtt_GetFontOffsetForIndex(font, 0);
    return offset >= 0 && stbtt_InitFont(info, font, offset);
}

int wasp_stbtt_metrics(const unsigned char* font, int* ascent, int* descent, int* lineGap) {
    stbtt_fontinfo info;
    if (!InitFont(&info, font)) return 0;
    stbtt_GetFontVMetrics(&info, ascent, descent, lineGap);
    return 1;
}

float wasp_stbtt_scale_for_pixel_height(const unsigned char* font, float pixelHeight) {
    stbtt_fontinfo info;
    return InitFont(&info, font) ? stbtt_ScaleForPixelHeight(&info, pixelHeight) : 0.f;
}

int wasp_stbtt_advance(const unsigned char* font, int codepoint) {
    stbtt_fontinfo info;
    int advance = 0, bearing = 0;
    if (!InitFont(&info, font)) return 0;
    stbtt_GetCodepointHMetrics(&info, codepoint, &advance, &bearing);
    return advance;
}

int wasp_stbtt_pack(const unsigned char* font, float pixelHeight, const int* first, const int* counts, int rangeCount,
                    unsigned char* pixels, int width, int height, WaspStbttGlyph* glyphs) {
    stbtt_pack_context pack;
    stbtt_pack_range ranges[8];
    stbtt_packedchar* packed;
    int total = 0, i, ok, written = 0;
    if (rangeCount <= 0 || rangeCount > 8 || stbtt_GetFontOffsetForIndex(font, 0) < 0) return -1;
    for (i = 0; i < rangeCount; ++i) total += counts[i];
    packed = (stbtt_packedchar*)calloc((size_t)total, sizeof(stbtt_packedchar));
    if (!packed) return -1;
    memset(pixels, 0, (size_t)width * (size_t)height);
    if (!stbtt_PackBegin(&pack, pixels, width, height, 0, 1, NULL)) {
        free(packed);
        return -1;
    }
    for (i = 0; i < rangeCount; ++i) {
        memset(&ranges[i], 0, sizeof(ranges[i]));
        ranges[i].font_size = pixelHeight;
        ranges[i].first_unicode_codepoint_in_range = first[i];
        ranges[i].num_chars = counts[i];
        ranges[i].chardata_for_range = packed + written;
        written += counts[i];
    }
    ok = stbtt_PackFontRanges(&pack, font, 0, ranges, rangeCount);
    stbtt_PackEnd(&pack);
    for (i = 0; i < total; ++i) {
        glyphs[i].x0 = packed[i].x0;
        glyphs[i].y0 = packed[i].y0;
        glyphs[i].x1 = packed[i].x1;
        glyphs[i].y1 = packed[i].y1;
        glyphs[i].xoff = packed[i].xoff;
        glyphs[i].yoff = packed[i].yoff;
        glyphs[i].xadvance = packed[i].xadvance;
    }
    free(packed);
    return ok ? 1 : 0;
}
