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
