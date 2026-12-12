/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/* Engine-private wrapper around stb_truetype (StbTrueType.c). stb_truetype does
 * not range-check font data: callers validate the table directory first
 * (FontLoader.cpp). Reentrant (no global state). */
#ifndef WASP_STB_TRUETYPE_H
#define WASP_STB_TRUETYPE_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct WaspStbttGlyph {
    unsigned short x0, y0, x1, y1; /* rectangle in the atlas */
    float xoff, yoff, xadvance;    /* pixels */
} WaspStbttGlyph;

/* Non-zero on success; font units. */
int wasp_stbtt_metrics(const unsigned char* font, int* ascent, int* descent, int* lineGap);
float wasp_stbtt_scale_for_pixel_height(const unsigned char* font, float pixelHeight);
/* Advance width of a codepoint in font units (0 if the font cannot be read). */
int wasp_stbtt_advance(const unsigned char* font, int codepoint);
/* Packs 'count' codepoints starting at each first[i] (rangeCount ranges) into
 * pixels (w x h, alpha). glyphs receives sum(counts) entries. Returns 1 if all
 * fit, 0 if the atlas is too small, -1 on error. */
int wasp_stbtt_pack(const unsigned char* font, float pixelHeight, const int* first, const int* counts, int rangeCount,
                    unsigned char* pixels, int width, int height, WaspStbttGlyph* glyphs);

#ifdef __cplusplus
}
#endif

#endif
