// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "TestHelpers.h"

#include <filesystem>
#include <fstream>
#include <string>

using namespace wasp;

namespace {

// A temporary content directory, removed afterwards.
struct ContentDir {
    std::filesystem::path root;
    ContentDir() {
        std::error_code ec;
        root = std::filesystem::temp_directory_path(ec) / "wasp_test_content";
        std::filesystem::remove_all(root, ec);
        std::filesystem::create_directories(root / "Meshes", ec);
    }
    ~ContentDir() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    void Write(const char* relative, const std::string& text) const {
        std::ofstream(root / relative, std::ios::binary) << text;
    }
    std::string Path() const { return root.string(); }
};

const char* kQuadObj =
    "# a unit quad, two triangles via one polygon\n"
    "o Quad\n"
    "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\n"
    "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
    "vn 0 0 1\n"
    "usemtl ignored\n"
    "f 1/1/1 2/2/1 3/3/1 4/4/1\n";

} // namespace

WASP_TEST(ResourcePathsAreNormalizedAndContained) {
    std::string out;
    WASP_CHECK(ResourceManager::NormalizePath("Meshes\\Props/./crate.obj", out) && out == "Meshes/Props/crate.obj");
    WASP_CHECK(ResourceManager::NormalizePath("Meshes/../crate.obj", out) && out == "crate.obj");
    WASP_CHECK(ResourceManager::NormalizePath("builtin:sphere", out) && out == "builtin:sphere");
    WASP_CHECK(!ResourceManager::NormalizePath("../secret.obj", out));
    WASP_CHECK(!ResourceManager::NormalizePath("/etc/model.obj", out));
    WASP_CHECK(!ResourceManager::NormalizePath("C:/model.obj", out));
    WASP_CHECK(!ResourceManager::NormalizePath("", out));
}

WASP_TEST(ResourceBuiltinMeshesAndCaching) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    MeshHandle cube, again, empty, sphere;
    WASP_REQUIRE(resources.LoadMesh("builtin:cube", cube).IsOk());
    WASP_REQUIRE(resources.LoadMesh("builtin:cube", again).IsOk());
    WASP_REQUIRE(resources.LoadMesh("", empty).IsOk()); // MeshObject default
    WASP_CHECK(cube == again && cube == empty);
    WASP_CHECK(resources.Get(cube)->indices.size() == 36 && resources.Get(cube)->vertices.size() == 24);
    WASP_CHECK(resources.Get(cube)->boundsMin[0] == -0.5f && resources.Get(cube)->boundsMax[2] == 0.5f);
    WASP_REQUIRE(resources.LoadMesh("builtin:sphere", sphere).IsOk());
    WASP_CHECK(!(sphere == cube));
    WASP_CHECK(resources.MeshCount() == 2);

    MeshHandle bad;
    WASP_CHECK(resources.LoadMesh("builtin:teapot", bad).Code() == ErrorCode::NotFound);
    WASP_CHECK(resources.LoadMesh("../escape.obj", bad).Code() == ErrorCode::InvalidArgument);
    WASP_CHECK(resources.LoadMesh("Meshes/model.fbx", bad).Code() == ErrorCode::NotSupported);
    WASP_CHECK(resources.State(bad) == LoadState::Failed && resources.Get(bad) == nullptr); // remembered, not retried

    resources.Unload(sphere);
    WASP_CHECK(!resources.IsAlive(sphere) && resources.Get(sphere) == nullptr);
    MeshHandle reloaded;
    WASP_REQUIRE(resources.LoadMesh("builtin:sphere", reloaded).IsOk());
    WASP_CHECK(reloaded.index == sphere.index && reloaded.generation != sphere.generation); // stale copies stay invalid
}

WASP_TEST(ResourceObjLoading) {
    ContentDir content;
    content.Write("Meshes/quad.obj", kQuadObj);
    content.Write("Meshes/flat.obj", "v 0 0 0\nv 1 0 0\nv 0 0 -1\nf -3 -2 -1\n"); // relative indices, no normals
    content.Write("Meshes/broken.obj", "v 0 0 0\nv 1 0 0\nf 1 2 7\n");

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.Path());

    MeshHandle quad;
    WASP_REQUIRE(resources.LoadMesh("Meshes/quad.obj", quad).IsOk());
    const MeshAsset* mesh = resources.Get(quad);
    WASP_CHECK(mesh->vertices.size() == 4 && mesh->indices.size() == 6); // fan-triangulated, shared corners
    WASP_CHECK(mesh->vertices[2].uv[0] == 1.f && mesh->vertices[2].uv[1] == 0.f); // flipped to top-down
    WASP_CHECK(mesh->boundsMax[0] == 1.f && mesh->boundsMax[1] == 1.f);

    MeshHandle flat;
    WASP_REQUIRE(resources.LoadMesh("Meshes/flat.obj", flat).IsOk());
    WASP_CHECK(resources.Get(flat)->vertices[0].normal[1] == 1.f); // flat normal faces +Y (CCW from above)

    MeshHandle broken;
    const Result r = resources.LoadMesh("Meshes/broken.obj", broken);
    WASP_CHECK(r.Code() == ErrorCode::InvalidArgument && std::string(r.Message()).find("line 3") != std::string::npos);
    WASP_CHECK(resources.LoadMesh("Meshes/missing.obj", broken).Code() == ErrorCode::NotFound);

    // Hot reload: same handle, new revision and data; a failed reload keeps the old data.
    const u32 revision = resources.Revision(quad);
    content.Write("Meshes/quad.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    WASP_REQUIRE(resources.Reload("Meshes/quad.obj").IsOk());
    WASP_CHECK(resources.Revision(quad) == revision + 1 && resources.Get(quad)->indices.size() == 3);
    content.Write("Meshes/quad.obj", "nonsense\nf 9 9 9\n");
    WASP_CHECK(!resources.Reload("Meshes/quad.obj").IsOk());
    WASP_CHECK(resources.Get(quad)->indices.size() == 3);

    // A path that failed is retried only by Reload.
    content.Write("Meshes/broken.obj", kQuadObj);
    WASP_CHECK(!resources.LoadMesh("Meshes/broken.obj", broken).IsOk());
    WASP_CHECK(resources.Reload("Meshes/broken.obj").IsOk());
    WASP_CHECK(resources.LoadMesh("Meshes/broken.obj", broken).IsOk());
}

WASP_TEST(ResourceMeshesResolveWhenRendering) {
    ContentDir content;
    content.Write("Meshes/quad.obj", kQuadObj);
    EngineConfig config;
    config.contentDirectory = content.Path();
    std::unique_ptr<Engine> engine;
    WASP_REQUIRE(Engine::Create(config, engine).IsOk());
    Scene* scene = engine->CreateScene("Scene");
    MeshObject a = scene->Create<MeshObject>("A");
    a.Native().mesh = "Meshes/quad.obj";
    MeshObject b = scene->Create<MeshObject>("B");
    b.Native().mesh = "Meshes/nope.obj"; // logged once, drawn as nothing
    engine->Tick(0.016f);                 // requests both meshes (background thread)
    engine->Resources().WaitForAll();
    engine->Tick(0.016f);                 // mesh ready: requests its material
    engine->Resources().WaitForAll();
    engine->Tick(0.016f);                 // material ready: requests its texture
    WASP_CHECK(engine->Resources().MeshCount() == 1); // quad; nope.obj failed
    WASP_CHECK(engine->Resources().Count<MaterialAsset>() == 1); // builtin:default for both
}

WASP_TEST(CApiResources) {
    ContentDir content;
    content.Write("Meshes/quad.obj", kQuadObj);
    WaspEngineDesc desc = {};
    desc.apiVersion = WASP_API_VERSION;
    WaspEngine* engine = nullptr;
    WASP_REQUIRE(wasp_engine_create(&desc, &engine) == WASP_OK);
    const std::string dir = content.Path();
    WASP_CHECK(wasp_resources_set_content_directory(engine, dir.c_str()) == WASP_OK);
    uint32_t vertices = 0, indices = 0;
    WASP_CHECK(wasp_resources_mesh_info(engine, "Meshes/quad.obj", &vertices, &indices) == WASP_OK);
    WASP_CHECK(vertices == 4 && indices == 6);
    WASP_CHECK(wasp_resources_mesh_info(engine, "builtin:plane", nullptr, &indices) == WASP_OK && indices == 6);
    WASP_CHECK(wasp_resources_mesh_info(engine, "../x.obj", nullptr, nullptr) == WASP_ERROR_INVALID_ARGUMENT);
    WASP_CHECK(wasp_resources_reload(engine, "Meshes/quad.obj") == WASP_OK);
    WASP_CHECK(wasp_resources_mesh_info(nullptr, "builtin:cube", nullptr, nullptr) == WASP_ERROR_INVALID_ARGUMENT);
    WASP_CHECK(wasp_resources_set_async_loading(engine, 1) == WASP_OK);
    wasp_resources_wait_all(engine);
    WASP_CHECK(wasp_resources_pending_count(engine) == 0);
    wasp_engine_destroy(engine);
}

namespace {

// Minimal TGA writer for tests: 2x2, given origin, 32-bit, optional RLE.
std::string MakeTga(bool topLeft, bool rle) {
    std::string t(18, '\0');
    t[2] = char(rle ? 10 : 2);
    t[12] = 2; t[14] = 2; t[16] = 32;
    t[17] = char(topLeft ? 0x28 : 0x08);
    // Pixels in file order (BGRA): red, green / blue, white (top-left origin);
    // a bottom-left file stores the bottom row first.
    const unsigned char red[4] = {0, 0, 255, 255}, green[4] = {0, 255, 0, 255}, blue[4] = {255, 0, 0, 255}, white[4] = {255, 255, 255, 255};
    const unsigned char* order[4] = {red, green, blue, white};
    if (!topLeft) {
        const unsigned char* flipped[4] = {blue, white, red, green};
        for (int i = 0; i < 4; ++i) order[i] = flipped[i];
    }
    if (rle) t.push_back(char(0x03)); // one raw packet of 4 pixels
    for (auto* p : order) t.append(reinterpret_cast<const char*>(p), 4);
    return t;
}

} // namespace

WASP_TEST(ResourceTexturesAndMaterials) {
    ContentDir content;
    std::error_code ec;
    std::filesystem::create_directories(content.root / "Textures", ec);
    content.Write("Textures/bl.tga", MakeTga(false, false));
    content.Write("Textures/tl_rle.tga", MakeTga(true, true));
    content.Write("Textures/bad.tga", std::string(10, 'x'));
    content.Write("crate.wmat", "wasp-material 1  # header\nbaseColor 1 0.5 0.25 1\nbaseTexture \"Textures/bl.tga\" # comment\nfutureKey 7\n");
    content.Write("bad.wmat", "wasp-material 1\nbaseColor 1 2\n");
    content.Write("future.wmat", "wasp-material 9\n");

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.Path());

    for (const char* path : {"Textures/bl.tga", "Textures/tl_rle.tga"}) {
        TextureHandle t;
        WASP_REQUIRE(resources.Load(path, t).IsOk());
        const TextureAsset* tex = resources.Get(t);
        WASP_CHECK(tex->width == 2 && tex->height == 2 && tex->mips.size() == 2);
        const auto& px = tex->mips[0];
        WASP_CHECK(px[0] == 255 && px[1] == 0 && px[2] == 0);        // top-left red
        WASP_CHECK(px[4] == 0 && px[5] == 255 && px[6] == 0);        // top-right green
        WASP_CHECK(px[8] == 0 && px[9] == 0 && px[10] == 255);       // bottom-left blue
        WASP_CHECK(tex->mips[1][0] == 128 && tex->mips[1][1] == 128); // 1x1 average (rounded)
    }
    TextureHandle bad;
    WASP_CHECK(resources.Load("Textures/bad.tga", bad).Code() == ErrorCode::InvalidArgument);
    TextureHandle checker, white;
    WASP_REQUIRE(resources.Load("builtin:checker", checker).IsOk());
    WASP_CHECK(resources.Get(checker)->width == 64 && resources.Get(checker)->mips.size() == 7);
    WASP_REQUIRE(resources.Load("", white).IsOk()); // default texture
    WASP_CHECK(resources.Get(white)->width == 1);

    MaterialHandle crate, def, broken, future;
    WASP_REQUIRE(resources.Load("crate.wmat", crate).IsOk());
    WASP_CHECK(resources.Get(crate)->baseColor.g == 0.5f && resources.Get(crate)->baseTexture == "Textures/bl.tga");
    WASP_REQUIRE(resources.Load("", def).IsOk());
    WASP_CHECK(resources.Get(def)->baseTexture.empty());
    const Result r = resources.Load("bad.wmat", broken);
    WASP_CHECK(r.Code() == ErrorCode::InvalidArgument && std::string(r.Message()).find("line 2") != std::string::npos);
    WASP_CHECK(resources.Load("future.wmat", future).Code() == ErrorCode::VersionMismatch);
    WASP_CHECK(resources.Load("crate.obj", future).Code() == ErrorCode::NotSupported);

    // Reload by path covers whichever kinds use it.
    content.Write("crate.wmat", "wasp-material 1\nbaseColor 0 0 1 1\n");
    WASP_REQUIRE(resources.Reload("crate.wmat").IsOk());
    WASP_CHECK(resources.Get(crate)->baseColor.b == 1.f && resources.Get(crate)->baseTexture.empty());
}

WASP_TEST(ResourceAsyncLoading) {
    ContentDir content;
    content.Write("Meshes/quad.obj", kQuadObj);
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.Path());
    WASP_REQUIRE(resources.AsyncLoading());

    const MeshHandle quad = resources.Request<MeshAsset>("Meshes/quad.obj");
    const MeshHandle missing = resources.Request<MeshAsset>("Meshes/missing.obj");
    WASP_CHECK(quad.IsValid() && missing.IsValid());
    WASP_CHECK(resources.Request<MeshAsset>("Meshes/quad.obj") == quad); // one load per path
    // Nothing is published before Update, even if the thread is done.
    WASP_CHECK(resources.State(quad) == LoadState::Loading && !resources.Get(quad));
    resources.WaitForAll();
    WASP_CHECK(resources.State(quad) == LoadState::Ready && resources.Get(quad)->indices.size() == 6);
    WASP_CHECK(resources.State(missing) == LoadState::Failed);
    WASP_CHECK(resources.PendingCount() == 0);

    // Unloading while a load is in flight discards the stale result.
    const MeshHandle sphere = resources.Request<MeshAsset>("builtin:sphere");
    resources.Unload(sphere);
    resources.WaitForAll();
    WASP_CHECK(!resources.IsAlive(sphere) && resources.Count<MeshAsset>() == 1);

    // Many requests at once all finish.
    for (int i = 0; i < 50; ++i) (void)resources.Request<TextureAsset>(i % 2 ? "builtin:checker" : "builtin:white");
    resources.WaitForAll();
    WASP_CHECK(resources.Count<TextureAsset>() == 2);

    // Synchronous Load of a path that is still loading waits for it.
    const MaterialHandle pending = resources.Request<MaterialAsset>("");
    MaterialHandle loaded;
    WASP_CHECK(resources.Load("", loaded).IsOk() && loaded == pending && resources.Get(loaded));
}

namespace {

// Minimal PNG writer for tests: RGBA8, one IDAT with "stored" (uncompressed)
// deflate blocks, so no compressor is needed.
u32 Crc32(const std::string& data, usize from) {
    u32 crc = 0xffffffffu;
    for (usize i = from; i < data.size(); ++i) {
        crc ^= u8(data[i]);
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

void PutBe32(std::string& s, u32 v) {
    for (int shift = 24; shift >= 0; shift -= 8) s.push_back(char((v >> shift) & 0xff));
}

void Chunk(std::string& png, const char* type, const std::string& data) {
    PutBe32(png, u32(data.size()));
    const usize start = png.size();
    png += type;
    png += data;
    PutBe32(png, Crc32(png, start));
}

std::string MakePng(u32 w, u32 h, const std::vector<u8>& rgba) {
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

// 8x8 solid (200, 30, 30) JPEG, generated with .NET System.Drawing for this test.
const unsigned char kRedJpeg[] = {
    0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46, 0x00, 0x01, 0x01, 0x01, 0x00, 0x60,
    0x00, 0x60, 0x00, 0x00, 0xff, 0xdb, 0x00, 0x43, 0x00, 0x03, 0x02, 0x02, 0x03, 0x02, 0x02, 0x03,
    0x03, 0x03, 0x03, 0x04, 0x03, 0x03, 0x04, 0x05, 0x08, 0x05, 0x05, 0x04, 0x04, 0x05, 0x0a, 0x07,
    0x07, 0x06, 0x08, 0x0c, 0x0a, 0x0c, 0x0c, 0x0b, 0x0a, 0x0b, 0x0b, 0x0d, 0x0e, 0x12, 0x10, 0x0d,
    0x0e, 0x11, 0x0e, 0x0b, 0x0b, 0x10, 0x16, 0x10, 0x11, 0x13, 0x14, 0x15, 0x15, 0x15, 0x0c, 0x0f,
    0x17, 0x18, 0x16, 0x14, 0x18, 0x12, 0x14, 0x15, 0x14, 0xff, 0xdb, 0x00, 0x43, 0x01, 0x03, 0x04,
    0x04, 0x05, 0x04, 0x05, 0x09, 0x05, 0x05, 0x09, 0x14, 0x0d, 0x0b, 0x0d, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0xff, 0xc0,
    0x00, 0x11, 0x08, 0x00, 0x08, 0x00, 0x08, 0x03, 0x01, 0x22, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11,
    0x01, 0xff, 0xc4, 0x00, 0x1f, 0x00, 0x00, 0x01, 0x05, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
    0x0a, 0x0b, 0xff, 0xc4, 0x00, 0xb5, 0x10, 0x00, 0x02, 0x01, 0x03, 0x03, 0x02, 0x04, 0x03, 0x05,
    0x05, 0x04, 0x04, 0x00, 0x00, 0x01, 0x7d, 0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21,
    0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23,
    0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17,
    0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a,
    0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a,
    0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a,
    0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99,
    0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7,
    0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5,
    0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1,
    0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xff, 0xc4, 0x00, 0x1f, 0x01, 0x00, 0x03,
    0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0xff, 0xc4, 0x00, 0xb5, 0x11, 0x00,
    0x02, 0x01, 0x02, 0x04, 0x04, 0x03, 0x04, 0x07, 0x05, 0x04, 0x04, 0x00, 0x01, 0x02, 0x77, 0x00,
    0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13,
    0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15,
    0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27,
    0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
    0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88,
    0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6,
    0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4,
    0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9,
    0xfa, 0xff, 0xda, 0x00, 0x0c, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11, 0x00, 0x3f, 0x00, 0xf0,
    0x2a, 0x28, 0xa2, 0xbf, 0x32, 0x3f, 0xb8, 0xcf, 0xff, 0xd9,
};

} // namespace

WASP_TEST(ResourcePngAndJpegTextures) {
    ContentDir content;
    std::error_code ec;
    std::filesystem::create_directories(content.root / "Textures", ec);
    // 3x2: top row red, green, blue; bottom row white, black, half-transparent gray.
    const std::vector<u8> rgba = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255,
                                  255, 255, 255, 255, 0, 0, 0, 255, 128, 128, 128, 128};
    content.Write("Textures/a.png", MakePng(3, 2, rgba));
    content.Write("Textures/b.JPG", std::string(reinterpret_cast<const char*>(kRedJpeg), sizeof(kRedJpeg)));
    std::string truncated = MakePng(3, 2, rgba);
    truncated.resize(truncated.size() / 2);
    content.Write("Textures/cut.png", truncated);
    content.Write("Textures/fake.jpeg", "not a jpeg at all");
    std::string huge = MakePng(1, 1, {0, 0, 0, 255});
    huge[18] = '\x4e'; // IHDR width = 0x4e01 (19969): over the engine's 16384 limit,
    huge[19] = '\x01'; // rejected from the header before any pixel memory is allocated
    content.Write("Textures/huge.png", huge);

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.Path());

    TextureHandle png;
    WASP_REQUIRE(resources.Load("Textures/a.png", png).IsOk());
    const TextureAsset* t = resources.Get(png);
    WASP_CHECK(t->width == 3 && t->height == 2 && t->mips.size() == 2);
    WASP_CHECK(t->mips[0] == rgba);

    TextureHandle jpg;
    WASP_REQUIRE(resources.Load("Textures/b.JPG", jpg).IsOk()); // extensions are case-insensitive
    t = resources.Get(jpg);
    WASP_CHECK(t->width == 8 && t->height == 8);
    const auto near = [](u8 v, int expected) { return v >= expected - 12 && v <= expected + 12; }; // lossy
    WASP_CHECK(near(t->mips[0][0], 200) && near(t->mips[0][1], 30) && near(t->mips[0][2], 30) && t->mips[0][3] == 255);

    for (const char* path : {"Textures/cut.png", "Textures/fake.jpeg", "Textures/huge.png"}) {
        TextureHandle bad;
        const Result r = resources.Load(path, bad);
        WASP_CHECK(r.Code() == ErrorCode::InvalidArgument);
        WASP_CHECK(std::string(r.Message()).find(path) != std::string::npos);
        if (std::string(path) == "Textures/huge.png") WASP_CHECK(std::string(r.Message()).find("max 16384") != std::string::npos);
    }
    TextureHandle bmp;
    WASP_CHECK(resources.Load("Textures/x.bmp", bmp).Code() == ErrorCode::NotSupported); // not compiled in
}
