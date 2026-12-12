// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Core/Types.h>

#include <algorithm>
#include <string>
#include <vector>

namespace wasp::test {

// Minimal PNG writer for tests: RGBA8, one IDAT with "stored" (uncompressed)
// deflate blocks, so no compressor is needed.
inline u32 Crc32(const std::string& data, usize from) {
    u32 crc = 0xffffffffu;
    for (usize i = from; i < data.size(); ++i) {
        crc ^= u8(data[i]);
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

inline void PutBe32(std::string& s, u32 v) {
    for (int shift = 24; shift >= 0; shift -= 8) s.push_back(char((v >> shift) & 0xff));
}

inline void Chunk(std::string& png, const char* type, const std::string& data) {
    PutBe32(png, u32(data.size()));
    const usize start = png.size();
    png += type;
    png += data;
    PutBe32(png, Crc32(png, start));
}

inline std::string MakePng(u32 w, u32 h, const std::vector<u8>& rgba) {
    std::string raw; // filter byte 0 per row
    for (u32 y = 0; y < h; ++y) {
        raw.push_back('\0');
        raw.append(reinterpret_cast<const char*>(&rgba[y * w * 4]), w * 4);
    }
    std::string z = "\x78\x01"; // zlib header, no compression
    for (usize pos = 0; pos < raw.size() || pos == 0;) {
        const usize n = std::min<usize>(65535, raw.size() - pos);
        const bool last = pos + n == raw.size();
        z.push_back(char(last ? 1 : 0));
        z.push_back(char(n & 0xff));
        z.push_back(char(n >> 8));
        z.push_back(char(~n & 0xff));
        z.push_back(char((~n >> 8) & 0xff));
        z.append(raw, pos, n);
        pos += n;
        if (last) break;
    }
    u32 a = 1, b = 0; // Adler-32
    for (char c : raw) {
        a = (a + u8(c)) % 65521;
        b = (b + a) % 65521;
    }
    PutBe32(z, (b << 16) | a);
    std::string ihdr;
    PutBe32(ihdr, w);
    PutBe32(ihdr, h);
    ihdr += std::string("\x08\x06\x00\x00\x00", 5); // 8-bit RGBA
    std::string png = "\x89PNG\r\n\x1a\n";
    Chunk(png, "IHDR", ihdr);
    Chunk(png, "IDAT", z);
    Chunk(png, "IEND", "");
    return png;
}

} // namespace wasp::test
