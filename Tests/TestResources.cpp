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
    WASP_CHECK(!bad.IsValid());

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
    engine->Tick(0.016f);
    engine->Tick(0.016f);
    WASP_CHECK(engine->Resources().MeshCount() == 1);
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
    wasp_engine_destroy(engine);
}
