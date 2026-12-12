// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "TestHelpers.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace wasp;

namespace {

struct TempContent {
    std::filesystem::path root;
    TempContent() {
        std::error_code ec;
        root = std::filesystem::temp_directory_path(ec) / "wasp_test_audio_fonts";
        std::filesystem::remove_all(root, ec);
        std::filesystem::create_directories(root, ec);
    }
    ~TempContent() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    void Write(const char* name, const std::string& bytes) const { std::ofstream(root / name, std::ios::binary) << bytes; }
};

void Le(std::string& s, u32 v, int bytes) {
    for (int i = 0; i < bytes; ++i) s.push_back(char((v >> (8 * i)) & 0xff));
}

// RIFF WAVE with the given format and raw sample bytes. 'extraChunk' adds an odd-sized
// LIST chunk before the data (tests padding); 'extensible' wraps the format.
std::string MakeWav(u16 format, u16 channels, u32 rate, u16 bits, const std::string& samples, bool extraChunk = false, bool extensible = false) {
    std::string fmt;
    Le(fmt, extensible ? 0xFFFE : format, 2);
    Le(fmt, channels, 2);
    Le(fmt, rate, 4);
    Le(fmt, rate * channels * bits / 8, 4);
    Le(fmt, u32(channels * bits / 8), 2);
    Le(fmt, bits, 2);
    if (extensible) {
        Le(fmt, 22, 2);   // cbSize
        Le(fmt, bits, 2); // valid bits
        Le(fmt, 0, 4);    // channel mask
        Le(fmt, format, 2);
        fmt.append("\x00\x00\x00\x00\x10\x00\x80\x00\x00\xAA\x00\x38\x9B\x71", 14); // rest of the GUID
    }
    std::string body = "WAVE";
    body += "fmt ";
    Le(body, u32(fmt.size()), 4);
    body += fmt;
    if (extraChunk) {
        body += "LIST";
        Le(body, 3, 4);
        body += std::string("abc\0", 4); // 3 bytes + pad byte
    }
    body += "data";
    Le(body, u32(samples.size()), 4);
    body += samples;
    std::string wav = "RIFF";
    Le(wav, u32(body.size()), 4);
    return wav + body;
}

// ---- a minimal TrueType font, built here (no font file can be embedded) ----
// Glyph 0: empty .notdef (advance 500). Glyph 1: a 500x700 square for 'A' (advance 600).
// unitsPerEm 1000, ascender 800, descender -200.
void Be(std::string& s, u32 v, int bytes) {
    for (int i = bytes - 1; i >= 0; --i) s.push_back(char((v >> (8 * i)) & 0xff));
}

std::string MakeTestFont() {
    std::string head;
    Be(head, 0x00010000, 4); Be(head, 0x00010000, 4); Be(head, 0, 4); Be(head, 0x5F0F3CF5, 4);
    Be(head, 0, 2); Be(head, 1000, 2);          // flags, unitsPerEm
    head += std::string(16, '\0');              // created, modified
    Be(head, 50, 2); Be(head, 0, 2); Be(head, 550, 2); Be(head, 700, 2); // bbox
    Be(head, 0, 2); Be(head, 8, 2); Be(head, 2, 2); // macStyle, lowestRecPPEM, fontDirectionHint
    Be(head, 0, 2); Be(head, 0, 2);             // indexToLocFormat (short), glyphDataFormat

    std::string hhea;
    Be(hhea, 0x00010000, 4); Be(hhea, 800, 2); Be(hhea, u32(u16(-200)), 2); Be(hhea, 0, 2);
    Be(hhea, 600, 2); hhea += std::string(22, '\0'); Be(hhea, 2, 2); // advanceWidthMax, ..., numberOfHMetrics

    std::string maxp;
    Be(maxp, 0x00005000, 4); Be(maxp, 2, 2);

    std::string hmtx;
    Be(hmtx, 500, 2); Be(hmtx, 0, 2); Be(hmtx, 600, 2); Be(hmtx, 50, 2);

    std::string glyph; // one contour, four on-curve points with 16-bit deltas
    Be(glyph, 1, 2); Be(glyph, 50, 2); Be(glyph, 0, 2); Be(glyph, 550, 2); Be(glyph, 700, 2);
    Be(glyph, 3, 2); Be(glyph, 0, 2);
    glyph += std::string(4, '\x01');
    for (int dx : {50, 500, 0, -500}) Be(glyph, u32(u16(dx)), 2);
    for (int dy : {0, 0, 700, 0}) Be(glyph, u32(u16(dy)), 2);
    if (glyph.size() % 2) glyph.push_back('\0');
    std::string loca;
    Be(loca, 0, 2); Be(loca, 0, 2); Be(loca, u32(glyph.size() / 2), 2);

    std::string cmap; // Windows Unicode BMP, format 4: 'A' -> glyph 1
    Be(cmap, 0, 2); Be(cmap, 1, 2); Be(cmap, 3, 2); Be(cmap, 1, 2); Be(cmap, 12, 4);
    Be(cmap, 4, 2); Be(cmap, 32, 2); Be(cmap, 0, 2); Be(cmap, 4, 2); Be(cmap, 4, 2); Be(cmap, 1, 2); Be(cmap, 0, 2);
    Be(cmap, 0x41, 2); Be(cmap, 0xFFFF, 2); Be(cmap, 0, 2);     // endCode, pad
    Be(cmap, 0x41, 2); Be(cmap, 0xFFFF, 2);                     // startCode
    Be(cmap, u32(u16(1 - 0x41)), 2); Be(cmap, 1, 2);            // idDelta
    Be(cmap, 0, 2); Be(cmap, 0, 2);                             // idRangeOffset

    const std::pair<const char*, std::string*> tables[] = {{"cmap", &cmap}, {"glyf", &glyph}, {"head", &head}, {"hhea", &hhea},
                                                           {"hmtx", &hmtx}, {"loca", &loca}, {"maxp", &maxp}};
    std::string font;
    Be(font, 0x00010000, 4); Be(font, 7, 2); Be(font, 64, 2); Be(font, 2, 2); Be(font, 48, 2);
    u32 offset = 12 + 7 * 16;
    std::string data;
    for (const auto& [tag, table] : tables) {
        font += tag;
        Be(font, 0, 4); // checksum (not verified)
        Be(font, offset + u32(data.size()), 4);
        Be(font, u32(table->size()), 4);
        data += *table;
        while (data.size() % 4) data.push_back('\0');
    }
    return font + data;
}

} // namespace

WASP_TEST(AudioClipWavDecoding) {
    TempContent content;
    std::string pcm16; // stereo, 2 frames: (0.5, -0.5), (-1, 32767/32768)
    for (int v : {16384, -16384, -32768, 32767}) Le(pcm16, u32(u16(i16(v))), 2);
    content.Write("stereo16.wav", MakeWav(1, 2, 48000, 16, pcm16, true));
    std::string pcm24;
    for (i32 v : {4194304, -8388608}) Le(pcm24, u32(v) & 0xFFFFFF, 3);
    content.Write("mono24.wav", MakeWav(1, 1, 22050, 24, pcm24, false, true));
    std::string f32s;
    for (float v : {0.25f, -2.0f}) {
        u32 bits;
        std::memcpy(&bits, &v, 4);
        Le(f32s, bits, 4);
    }
    content.Write("float.wav", MakeWav(3, 1, 44100, 32, f32s));
    content.Write("u8.wav", MakeWav(1, 1, 8000, 8, std::string("\x80\xff\x00", 3)));
    content.Write("adpcm.wav", MakeWav(2, 1, 8000, 4, std::string(4, '\0')));
    content.Write("noise.wav", "RIFF....WAVEjunk");
    std::string cut = MakeWav(1, 2, 48000, 16, pcm16);
    cut.resize(cut.size() - 3); // truncated data chunk: whole frames that are there still load
    content.Write("cut.wav", cut);

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.root.string());

    AudioClipHandle h;
    WASP_REQUIRE(resources.Load("stereo16.wav", h).IsOk());
    const AudioClipAsset* clip = resources.Get(h);
    WASP_CHECK(clip->sampleRate == 48000 && clip->channels == 2 && clip->FrameCount() == 2);
    WASP_CHECK(clip->samples[0] == 0.5f && clip->samples[1] == -0.5f && clip->samples[2] == -1.f);
    WASP_CHECK(std::fabs(clip->DurationSeconds() - 2.0 / 48000.0) < 1e-12);

    WASP_REQUIRE(resources.Load("mono24.wav", h).IsOk());
    clip = resources.Get(h);
    WASP_CHECK(clip->channels == 1 && clip->samples.size() == 2 && clip->samples[0] == 0.5f && clip->samples[1] == -1.f);

    WASP_REQUIRE(resources.Load("float.wav", h).IsOk());
    clip = resources.Get(h);
    WASP_CHECK(clip->samples[0] == 0.25f && clip->samples[1] == -1.f); // clamped

    WASP_REQUIRE(resources.Load("u8.wav", h).IsOk());
    clip = resources.Get(h);
    WASP_CHECK(clip->samples[0] == 0.f && clip->samples[2] == -1.f);

    WASP_REQUIRE(resources.Load("cut.wav", h).IsOk());
    WASP_CHECK(resources.Get(h)->FrameCount() == 1);

    AudioClipHandle bad;
    WASP_CHECK(resources.Load("adpcm.wav", bad).Code() == ErrorCode::InvalidArgument);
    WASP_CHECK(resources.Load("noise.wav", bad).Code() == ErrorCode::InvalidArgument);
    WASP_CHECK(resources.Load("music.ogg", bad).Code() == ErrorCode::NotSupported);
    AudioClipHandle silence;
    WASP_REQUIRE(resources.Load("", silence).IsOk()); // builtin:silence
    WASP_CHECK(resources.Get(silence)->DurationSeconds() > 0.09);
}

WASP_TEST(FontLoadingAndAtlas) {
    TempContent content;
    const std::string font = MakeTestFont();
    content.Write("test.ttf", font);
    content.Write("cut.ttf", font.substr(0, font.size() - 40)); // a table now runs past the end
    std::string notFont = font;
    notFont[0] = 'X';
    content.Write("bad.ttf", notFont);

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.root.string());

    FontHandle h;
    WASP_REQUIRE(resources.Load("test.ttf", h).IsOk());
    const FontAsset* f = resources.Get(h);
    WASP_CHECK(f->ascent == 800 && f->descent == -200 && f->lineGap == 0);
    WASP_CHECK(std::fabs(FontScale(*f, 32.f) - 0.032f) < 1e-6f);
    // 'A' = 600 units, unmapped characters use .notdef (500 units).
    WASP_CHECK(std::fabs(MeasureText(*f, "AA", 32.f) - 38.4f) < 1e-3f);
    WASP_CHECK(std::fabs(MeasureText(*f, "A\xC3\xA9", 32.f) - (19.2f + 16.f)) < 1e-3f); // é is one code point
    WASP_CHECK(MeasureText(*f, "", 32.f) == 0.f);

    FontAtlas atlas;
    WASP_REQUIRE(BakeFontAtlas(*f, 32.f, atlas).IsOk());
    WASP_CHECK(atlas.glyphs.size() == 0x5F + 0x60 && atlas.width >= 128 && atlas.alpha.size() == usize(atlas.width) * atlas.height);
    WASP_CHECK(std::fabs(atlas.ascent - 25.6f) < 1e-3f && std::fabs(atlas.descent + 6.4f) < 1e-3f);
    const FontGlyph* a = atlas.Find('A');
    WASP_REQUIRE(a);
    WASP_CHECK(std::fabs(a->advance - 19.2f) < 1e-3f);
    WASP_CHECK(a->width >= 16 && a->width <= 18 && a->height >= 22 && a->height <= 24); // 500x700 units at 0.032
    WASP_CHECK(a->offsetY < 0.f);                                                     // above the baseline
    // The middle of the square is fully covered.
    const usize cx = a->x + a->width / 2u, cy = a->y + a->height / 2u;
    WASP_CHECK(atlas.alpha[cy * atlas.width + cx] == 255);
    WASP_CHECK(atlas.Find(0x10) == nullptr && atlas.Find(0xFF) != nullptr);
    WASP_CHECK(BakeFontAtlas(*f, 0.f, atlas).Code() == ErrorCode::InvalidArgument);

    FontHandle bad;
    Result r = resources.Load("cut.ttf", bad);
    WASP_CHECK(r.Code() == ErrorCode::InvalidArgument && std::string(r.Message()).find("past the end") != std::string::npos);
    WASP_CHECK(resources.Load("bad.ttf", bad).Code() == ErrorCode::InvalidArgument);
    WASP_CHECK(resources.Load("", bad).Code() == ErrorCode::InvalidArgument); // no default font
    WASP_CHECK(resources.Load("font.woff", bad).Code() == ErrorCode::NotSupported);
}

WASP_TEST(CApiAudioClipsAndFonts) {
    TempContent content;
    std::string pcm;
    for (int i = 0; i < 6; ++i) Le(pcm, 0, 2);
    content.Write("click.wav", MakeWav(1, 2, 22050, 16, pcm));
    content.Write("ui.ttf", MakeTestFont());

    WaspEngineDesc desc{};
    desc.apiVersion = WASP_API_VERSION;
    WaspEngine* engine = nullptr;
    WASP_REQUIRE(wasp_engine_create(&desc, &engine) == WASP_OK);
    WASP_CHECK(wasp_resources_set_content_directory(engine, content.root.string().c_str()) == WASP_OK);

    uint32_t rate = 0, channels = 0;
    uint64_t frames = 0;
    WASP_CHECK(wasp_resources_audio_clip_info(engine, "click.wav", &rate, &channels, &frames) == WASP_OK);
    WASP_CHECK(rate == 22050 && channels == 2 && frames == 3);
    WASP_CHECK(wasp_resources_audio_clip_info(engine, "", nullptr, nullptr, &frames) == WASP_OK && frames == 4410);
    WASP_CHECK(wasp_resources_audio_clip_info(engine, "missing.wav", nullptr, nullptr, nullptr) == WASP_ERROR_NOT_FOUND);

    float width = 0.f;
    WASP_CHECK(wasp_resources_measure_text(engine, "ui.ttf", "AAA", 10.f, &width) == WASP_OK);
    WASP_CHECK(std::fabs(width - 18.f) < 1e-3f); // 3 x 600 units at 0.01 px/unit
    WASP_CHECK(wasp_resources_measure_text(engine, "ui.ttf", "A", 0.f, &width) == WASP_ERROR_INVALID_ARGUMENT);
    WASP_CHECK(wasp_resources_measure_text(engine, "", "A", 10.f, &width) == WASP_ERROR_INVALID_ARGUMENT);
    WASP_CHECK(wasp_resources_measure_text(engine, "ui.ttf", nullptr, 10.f, &width) == WASP_ERROR_INVALID_ARGUMENT);
    wasp_engine_destroy(engine);
}
