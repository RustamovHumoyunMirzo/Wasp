/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * The only translation unit that compiles stb_image (public domain / MIT, the
 * copy bundled with TheForge: ADR 0016). Everything stb defines is static
 * (STB_IMAGE_STATIC), so it cannot clash with another copy in a game or host;
 * the engine calls the three wasp_stbi_* functions below. Only PNG and JPEG are
 * compiled in, to keep the decoder surface small. This file is third-party code
 * and is built without the engine's warning flags (cmake: Engine/CMakeLists.txt).
 * stb keeps its last error in a global: callers serialize (TextureLoader.cpp).
 */
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#include <stb_image.h>

#include "StbImage.h"

int wasp_stbi_info(const unsigned char* data, int length, int* width, int* height) {
    int components = 0;
    return stbi_info_from_memory(data, length, width, height, &components);
}

unsigned char* wasp_stbi_load_rgba(const unsigned char* data, int length, int* width, int* height) {
    int components = 0;
    return stbi_load_from_memory(data, length, width, height, &components, 4);
}

void wasp_stbi_free(void* pixels) { stbi_image_free(pixels); }

const char* wasp_stbi_failure_reason(void) {
    const char* reason = stbi_failure_reason();
    return reason ? reason : "unknown error";
}
