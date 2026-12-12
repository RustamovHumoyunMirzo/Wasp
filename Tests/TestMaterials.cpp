// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// PBR material files (.wmat), KTX2 textures, mesh tangents.
#include "TestHelpers.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace wasp;

namespace {

struct ContentDir {
    std::filesystem::path root;
    ContentDir() {
        std::error_code ec;
        root = std::filesystem::temp_directory_path(ec) / "wasp_test_materials";
        std::filesystem::remove_all(root, ec);
        std::filesystem::create_directories(root, ec);
    }
    ~ContentDir() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    void Write(const char* name, const std::string& bytes) const { std::ofstream(root / name, std::ios::binary) << bytes; }
};

void Put32(std::string& s, u32 v) {
    for (int i = 0; i < 4; ++i) s.push_back(char((v >> (8 * i)) & 0xFF));
}
void Put64(std::string& s, u64 v) {
    Put32(s, u32(v));
    Put32(s, u32(v >> 32));
}

// A zstd frame holding 'raw' in one raw (stored) block: valid zstd without a compressor.
std::string ZstdStored(const std::string& raw) {
    std::string f;
    Put32(f, 0xFD2FB528u);
    f.push_back(char(u8(0xA0))); // 4-byte content size, single segment
    Put32(f, u32(raw.size()));
    const u32 block = 1u | (0u << 1) | (u32(raw.size()) << 3); // last, raw
    f.push_back(char(block & 0xFF));
    f.push_back(char((block >> 8) & 0xFF));
    f.push_back(char((block >> 16) & 0xFF));
    return f + raw;
}

// A zstd frame of 'size' copies of 'byte' in one RLE block.
std::string ZstdRle(u8 byte, u32 size) {
    std::string f;
    Put32(f, 0xFD2FB528u);
    f.push_back(char(u8(0xA0)));
    Put32(f, size);
    const u32 block = 1u | (1u << 1) | (size << 3); // last, RLE
    f.push_back(char(block & 0xFF));
    f.push_back(char((block >> 8) & 0xFF));
    f.push_back(char((block >> 16) & 0xFF));
    f.push_back(char(byte));
    return f;
}

struct Level {
    std::string stored;
    u64 uncompressed;
};

// A KTX2 file: header, level index, then the level data (no DFD/KVD: the reader takes the format from vkFormat).
std::string Ktx2(u32 vkFormat, u32 width, u32 height, u32 levelCount, u32 scheme, const std::vector<Level>& levels) {
    std::string f("\xABKTX 20\xBB\r\n\x1A\n", 12);
    for (u32 v : {vkFormat, 1u, width, height, 0u, 0u, 1u, levelCount, scheme}) Put32(f, v);
    for (int i = 0; i < 4; ++i) Put32(f, 0); // dfd, kvd
    Put64(f, 0);
    Put64(f, 0); // sgd
    u64 offset = 80 + 24 * levels.size();
    for (const Level& l : levels) {
        Put64(f, offset);
        Put64(f, l.stored.size());
        Put64(f, l.uncompressed);
        offset += l.stored.size();
    }
    for (const Level& l : levels) f += l.stored;
    return f;
}

bool Near(f32 a, f32 b) { return std::fabs(a - b) < 1e-4f; }

} // namespace

WASP_TEST(MaterialPbrFileKeys) {
    ContentDir content;
    content.Write("full.wmat", "wasp-material 1\n"
                               "baseColor 1 1 1 0.5\nbaseTexture \"a.png\"\n"
                               "metallic 0.8\nroughness 0.2\nmetallicRoughnessTexture \"mr.png\"\n"
                               "normalTexture \"n.ktx2\"\nnormalScale 0.5\n"
                               "occlusionTexture \"ao.png\"\nocclusionStrength 0.25\n"
                               "emissive 2 1 0\nemissiveTexture \"e.png\"\n"
                               "alphaMode mask\nalphaCutoff 0.3\ndoubleSided true\n"
                               "filter nearest\nmipFilter nearest\nwrapU clamp\nwrapV mirror\n");
    content.Write("wrap.wmat", "wasp-material 1\nwrap clamp\nalphaMode blend\n");
    content.Write("badmode.wmat", "wasp-material 1\nalphaMode glass\n");
    content.Write("badwrap.wmat", "wasp-material 1\n\nwrap sideways\n");
    content.Write("badbool.wmat", "wasp-material 1\ndoubleSided maybe\n");
    content.Write("badrange.wmat", "wasp-material 1\nroughness 2\n");

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.root.string());
    resources.SetAsyncLoading(false);

    MaterialHandle full, wrap, def;
    WASP_REQUIRE(resources.Load("full.wmat", full).IsOk());
    const MaterialAsset* m = resources.Get(full);
    WASP_CHECK(m->baseColor.a == 0.5f && m->baseTexture == "a.png");
    WASP_CHECK(Near(m->metallic, 0.8f) && Near(m->roughness, 0.2f) && m->metallicRoughnessTexture == "mr.png");
    WASP_CHECK(m->normalTexture == "n.ktx2" && Near(m->normalScale, 0.5f));
    WASP_CHECK(m->occlusionTexture == "ao.png" && Near(m->occlusionStrength, 0.25f));
    WASP_CHECK(Near(m->emissive.r, 2.f) && Near(m->emissive.g, 1.f) && m->emissiveTexture == "e.png");
    WASP_CHECK(m->alphaMode == AlphaMode::Mask && Near(m->alphaCutoff, 0.3f) && m->doubleSided);
    WASP_CHECK(m->sampler.magFilter == TextureFilter::Nearest && m->sampler.minFilter == TextureFilter::Nearest &&
               m->sampler.mipFilter == TextureFilter::Nearest);
    WASP_CHECK(m->sampler.wrapU == TextureWrap::Clamp && m->sampler.wrapV == TextureWrap::Mirror);

    WASP_REQUIRE(resources.Load("wrap.wmat", wrap).IsOk());
    m = resources.Get(wrap);
    WASP_CHECK(m->sampler.wrapU == TextureWrap::Clamp && m->sampler.wrapV == TextureWrap::Clamp && m->alphaMode == AlphaMode::Blend);

    // Defaults of a material with no file: dielectric, half rough, opaque.
    WASP_REQUIRE(resources.Load("", def).IsOk());
    m = resources.Get(def);
    WASP_CHECK(m->metallic == 0.f && m->roughness == 0.5f && m->alphaMode == AlphaMode::Opaque && !m->doubleSided);

    for (const char* bad : {"badmode.wmat", "badwrap.wmat", "badbool.wmat", "badrange.wmat"}) {
        MaterialHandle h;
        const Result r = resources.Load(bad, h);
        WASP_CHECK(r.Code() == ErrorCode::InvalidArgument);
        const std::string line = std::string(bad) == "badwrap.wmat" ? "line 3" : "line 2";
        WASP_CHECK(std::string(r.Message()).find(line) != std::string::npos);
    }
}

WASP_TEST(Ktx2Textures) {
    ContentDir content;
    // 2x2 RGBA8 sRGB with its full chain (2 levels), uncompressed.
    const std::string rgba = {'\xFF', 0, 0, '\xFF', 0, '\xFF', 0, '\xFF', 0, 0, '\xFF', '\xFF', '\x80', '\x80', '\x80', '\x80'};
    content.Write("plain.ktx2", Ktx2(43, 2, 2, 2, 0, {{rgba, 0}, {std::string("\x40\x50\x60\x70", 4), 0}}));
    // 4x2 BGR8 UNORM, zstd: one stored level; the rest of the chain is generated.
    std::string bgr;
    for (int i = 0; i < 8; ++i) bgr += std::string("\x10\x20\x30", 3);
    content.Write("zstd.ktx2", Ktx2(30, 4, 2, 1, 2, {{ZstdStored(bgr), bgr.size()}}));
    // levelCount 0 ("generate mips"), R8 in an RLE zstd block.
    content.Write("rle.ktx2", Ktx2(9, 4, 4, 0, 2, {{ZstdRle(0x7F, 16), 16}}));
    // Errors.
    content.Write("basis.ktx2", Ktx2(0, 4, 4, 1, 1, {}));
    content.Write("bc7.ktx2", Ktx2(145, 4, 4, 1, 0, {{std::string(16, 'x'), 0}}));
    content.Write("short.ktx2", Ktx2(37, 2, 2, 1, 0, {{std::string(15, 'x'), 0}}));
    content.Write("levels.ktx2", Ktx2(37, 2, 2, 3, 0, {}));
    std::string corrupt = ZstdStored(bgr);
    corrupt[5] = '\x01'; // wrong content size
    content.Write("corrupt.ktx2", Ktx2(30, 4, 2, 1, 2, {{corrupt, bgr.size()}}));
    std::string cut = Ktx2(43, 2, 2, 1, 0, {{rgba, 0}});
    cut.resize(cut.size() - 4);
    content.Write("cut.ktx2", cut);

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.root.string());
    resources.SetAsyncLoading(false);

    TextureHandle h;
    WASP_REQUIRE(resources.Load("plain.ktx2", h).IsOk());
    const TextureAsset* t = resources.Get(h);
    WASP_CHECK(t->width == 2 && t->height == 2 && t->srgb && t->mips.size() == 2);
    WASP_CHECK(t->mips[0] == std::vector<u8>(rgba.begin(), rgba.end()) && t->mips[1] == (std::vector<u8>{0x40, 0x50, 0x60, 0x70}));

    WASP_REQUIRE(resources.Load("zstd.ktx2", h).IsOk());
    t = resources.Get(h);
    WASP_CHECK(t->width == 4 && t->height == 2 && !t->srgb && t->mips.size() == 3);
    WASP_CHECK(t->mips[0][0] == 0x30 && t->mips[0][1] == 0x20 && t->mips[0][2] == 0x10 && t->mips[0][3] == 255); // BGR swapped
    WASP_CHECK(t->mips[2].size() == 4 && t->mips[2][0] == 0x30);

    WASP_REQUIRE(resources.Load("rle.ktx2", h).IsOk());
    t = resources.Get(h);
    WASP_CHECK(t->mips.size() == 3 && t->mips[0][0] == 0x7F && t->mips[0][1] == 0 && t->mips[0][3] == 255);

    struct Bad {
        const char* path;
        const char* message;
    };
    for (const Bad& bad : {Bad{"basis.ktx2", "Basis Universal"}, Bad{"bc7.ktx2", "BC block-compressed"}, Bad{"short.ktx2", "wrong size"},
                           Bad{"levels.ktx2", "more mip levels"}, Bad{"corrupt.ktx2", "zstd"}, Bad{"cut.ktx2", "past the end"}}) {
        const Result r = resources.Load(bad.path, h);
        WASP_CHECK(r.Code() == ErrorCode::InvalidArgument);
        WASP_CHECK(std::string(r.Message()).find(bad.message) != std::string::npos);
    }
}

WASP_TEST(MeshTangents) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    for (const char* name : {"builtin:cube", "builtin:sphere", "builtin:plane"}) {
        MeshHandle h;
        WASP_REQUIRE(resources.Load(name, h).IsOk());
        for (const MeshVertex& v : resources.Get(h)->vertices) {
            const f32* n = v.normal;
            const f32* t = v.tangent;
            WASP_CHECK(Near(t[0] * t[0] + t[1] * t[1] + t[2] * t[2], 1.f)); // unit
            WASP_CHECK(std::fabs(n[0] * t[0] + n[1] * t[1] + n[2] * t[2]) < 1e-3f); // perpendicular to the normal
            WASP_CHECK(t[3] == 1.f || t[3] == -1.f);
        }
    }

    // No UVs (all zero): any tangent perpendicular to the normal.
    ContentDir content;
    content.Write("flat.obj", "v 0 0 0\nv 1 0 0\nv 0 0 1\nvn 0 1 0\nf 1//1 3//1 2//1\n");
    resources.SetContentDirectory(content.root.string());
    resources.SetAsyncLoading(false);
    MeshHandle flat;
    WASP_REQUIRE(resources.Load("flat.obj", flat).IsOk());
    for (const MeshVertex& v : resources.Get(flat)->vertices)
        WASP_CHECK(Near(std::fabs(v.tangent[0]) + std::fabs(v.tangent[2]), 1.f) && v.tangent[1] == 0.f);
}
