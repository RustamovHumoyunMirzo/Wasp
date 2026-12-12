/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/* Engine-private wrapper around stb_image (StbImage.c). Not thread-safe: serialize calls. */
#ifndef WASP_STB_IMAGE_H
#define WASP_STB_IMAGE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Non-zero if the header could be read; fills the size without decoding. */
int wasp_stbi_info(const unsigned char* data, int length, int* width, int* height);
/* RGBA8, rows top to bottom; NULL on failure. Free with wasp_stbi_free. */
unsigned char* wasp_stbi_load_rgba(const unsigned char* data, int length, int* width, int* height);
void wasp_stbi_free(void* pixels);
const char* wasp_stbi_failure_reason(void);

#ifdef __cplusplus
}
#endif

#endif
