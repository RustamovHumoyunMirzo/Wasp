// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "AudioLoader.h"

#include <cmath>
#include <cstring>

namespace wasp {
namespace {

constexpr u16 kFormatPcm = 1;
constexpr u16 kFormatFloat = 3;
constexpr u16 kFormatExtensible = 0xFFFE;
constexpr u32 kMaxChannels = 32;
constexpr u32 kMaxSampleRate = 768000;
constexpr u64 kMaxSamples = u64(1) << 30; // 4 GiB of floats: refuse anything bigger

u16 Le16(const u8* p) { return u16(p[0] | (p[1] << 8)); }
u32 Le32(const u8* p) { return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24); }

} // namespace

bool MakeBuiltinAudioClip(std::string_view name, AudioClipAsset& out) {
    out = {};
    if (name != "builtin:silence") return false;
    out.sampleRate = 44100;
    out.channels = 1;
    out.samples.assign(4410, 0.f);
    return true;
}

Result ParseWav(std::string_view text, AudioClipAsset& out, std::string& error) {
    out = {};
    auto fail = [&](const char* message) {
        error = std::string("WAV: ") + message;
        out = {};
        return Result{ErrorCode::InvalidArgument, error.c_str()};
    };
    const auto* data = reinterpret_cast<const u8*>(text.data());
    const usize size = text.size();
    if (size < 12 || std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) return fail("not a RIFF WAVE file");

    u16 format = 0, channels = 0, bits = 0, blockAlign = 0;
    u32 sampleRate = 0;
    const u8* samples = nullptr;
    usize sampleBytes = 0;
    bool haveFormat = false;
    for (usize pos = 12; pos + 8 <= size;) {
        const u8* chunk = data + pos;
        const u32 chunkSize = Le32(chunk + 4);
        const usize body = pos + 8;
        // A truncated last data chunk is common (recorders that crashed): use what is there.
        const usize available = std::min<usize>(chunkSize, size - body);
        if (std::memcmp(chunk, "fmt ", 4) == 0) {
            if (available < 16) return fail("fmt chunk too small");
            const u8* f = data + body;
            format = Le16(f);
            channels = Le16(f + 2);
            sampleRate = Le32(f + 4);
            blockAlign = Le16(f + 12);
            bits = Le16(f + 14);
            if (format == kFormatExtensible) {
                if (available < 40) return fail("extensible fmt chunk too small");
                format = Le16(f + 24); // first two bytes of the sub-format GUID
            }
            haveFormat = true;
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            samples = data + body;
            sampleBytes = available;
        }
        if (chunkSize > size - body) break;
        pos = body + chunkSize + (chunkSize & 1); // chunks are padded to even sizes
    }
    if (!haveFormat) return fail("no fmt chunk");
    if (!samples) return fail("no data chunk");
    if (format != kFormatPcm && format != kFormatFloat) return fail("unsupported encoding (supported: PCM, IEEE float)");
    if (channels == 0 || channels > kMaxChannels) return fail("bad channel count");
    if (sampleRate == 0 || sampleRate > kMaxSampleRate) return fail("bad sample rate");
    const bool validBits = format == kFormatPcm ? (bits == 8 || bits == 16 || bits == 24 || bits == 32) : (bits == 32 || bits == 64);
    if (!validBits) return fail("unsupported bits per sample");
    const u32 bytesPerSample = bits / 8u;
    if (blockAlign != bytesPerSample * channels) return fail("block size does not match the format");

    const usize frames = sampleBytes / blockAlign; // a partial last frame is dropped
    const u64 total = u64(frames) * channels;
    if (total > kMaxSamples) return fail("clip too long");
    out.sampleRate = sampleRate;
    out.channels = channels;
    out.samples.resize(usize(total));
    for (usize i = 0; i < usize(total); ++i) {
        const u8* p = samples + i * bytesPerSample;
        f32 v = 0.f;
        if (format == kFormatFloat) {
            if (bits == 32) {
                f32 f;
                std::memcpy(&f, p, 4);
                v = f;
            } else {
                f64 d;
                std::memcpy(&d, p, 8);
                v = f32(d);
            }
            if (!std::isfinite(v)) v = 0.f;
            v = std::fmin(1.f, std::fmax(-1.f, v));
        } else {
            switch (bits) {
            case 8: v = (f32(p[0]) - 128.f) / 128.f; break; // 8-bit WAV is unsigned
            case 16: v = f32(i16(Le16(p))) / 32768.f; break;
            case 24: {
                i32 s = i32(u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16));
                if (s & 0x800000) s -= 0x1000000;
                v = f32(s) / 8388608.f;
                break;
            }
            default: v = f32(f64(i32(Le32(p))) / 2147483648.0); break;
            }
        }
        out.samples[i] = v;
    }
    return Result::Ok();
}

} // namespace wasp
