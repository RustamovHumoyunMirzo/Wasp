// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// Asset cooking (ADR 0023): cook a content folder, then load everything from
// the cooked output and compare with what the sources give.
#include "BasisTestData.h"
#include "TestHelpers.h"
#include "TestImages.h"

#include <Wasp3D/Prefab/Prefab.h>
#include <Wasp3D/Resources/Cook.h>
#include <Wasp3D/Serialization/SceneBinary.h>
#include <Wasp3D/Serialization/SceneText.h>
#include <wasp/wasp.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace wasp;
namespace fs = std::filesystem;

namespace {

struct Folders {
    fs::path root, source, output;
    Folders() {
        std::error_code ec;
        root = fs::temp_directory_path(ec) / "wasp_test_cook";
        fs::remove_all(root, ec);
        source = root / "Content";
        output = root / "Cooked";
        for (const char* dir : {"Textures", "Meshes", "Materials", "Prefabs", "Scenes", "Scripts"}) fs::create_directories(source / dir, ec);
    }
    ~Folders() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    void Write(const char* name, const std::string& bytes) const { std::ofstream(source / name, std::ios::binary) << bytes; }
    std::string Read(const fs::path& path) const {
        std::ifstream f(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {});
    }
};

template <class T>
void Append(std::string& s, std::initializer_list<T> values) {
    for (T v : values) s.append(reinterpret_cast<const char*>(&v), sizeof(T));
}

const char* kGltf = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"Quad","mesh":0}],
  "meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3,"material":0}]}],
  "materials":[{"name":"Shiny","pbrMetallicRoughness":{"baseColorTexture":{"index":0},"metallicFactor":0.5},"alphaMode":"BLEND"}],
  "textures":[{"source":0}],"images":[{"uri":"../Textures/a.png"}],
  "buffers":[{"byteLength":140,"uri":"quad.bin"}],
  "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":128},{"buffer":0,"byteOffset":128,"byteLength":12}],
  "accessors":[
    {"bufferView":0,"byteOffset":0,"componentType":5126,"count":4,"type":"VEC3"},
    {"bufferView":0,"byteOffset":48,"componentType":5126,"count":4,"type":"VEC3"},
    {"bufferView":0,"byteOffset":96,"componentType":5126,"count":4,"type":"VEC2"},
    {"bufferView":1,"componentType":5123,"count":6,"type":"SCALAR"}]})";

std::string QuadBin() {
    std::string b;
    Append<f32>(b, {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0});
    Append<f32>(b, {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1});
    Append<f32>(b, {0, 1, 1, 1, 1, 0, 0, 0});
    Append<u16>(b, {0, 1, 2, 0, 2, 3});
    return b;
}

void WriteContent(const Folders& f) {
    f.Write("Textures/a.png", test::MakePng(2, 2, {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 9, 9, 9, 9}));
    f.Write("Textures/red.ktx2", test::kRedUastc); // Basis Universal: cooked encoded, transcoded at load
    f.Write("Meshes/tri.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\n");
    f.Write("Meshes/quad.gltf", kGltf);
    f.Write("Meshes/quad.bin", QuadBin());
    f.Write("Materials/m.wmat", "wasp-material 1\nbaseTexture \"Textures/a.png\"\nroughness 0.9\nwrap clamp\n");
    f.Write("Prefabs/tower.wprefab", "wasp-scene 2\nobject EmptyObject\n id 1\n name \"Tower\"\n object MeshObject\n  id 2\n"
                                     "  name \"Top\"\n  mesh \"Meshes/tri.obj\"\n  material \"Materials/m.wmat\"\n end\nend\n");
    f.Write("Scenes/main.wscene", "wasp-scene 2\nobject MeshObject\n id 1\n name \"Ground\"\n mesh \"Meshes/quad.gltf#mesh=0\"\nend\n"
                                  "instance \"Prefabs/tower.wprefab\"\n id 2\n name \"TowerA\"\n override 2\n  color 1 0 0 1\n end\nend\n");
    f.Write("Scripts/notes.txt", "not an asset: copied as is\n");
    f.Write("data.bin", "raw game data");
}

} // namespace

WASP_TEST(CookRoundTrip) {
    Folders f;
    WriteContent(f);

    auto cookEngine = MakeTestEngine();
    WASP_REQUIRE(cookEngine);
    CookReport report;
    const Result cooked = CookContent(*cookEngine, f.source.string(), f.output.string(), report);
    WASP_REQUIRE(cooked.IsOk());
    WASP_CHECK(report.errors.empty() && report.warnings.empty());
    // tri.obj, a.png, m.wmat, tower.wprefab, quad.gltf as mesh and prefab, #mesh=0,
    // #mesh=0&primitive=0, #material=0, #image=0.
    WASP_CHECK(report.resources == 11 && report.scenes == 1 && report.copied == 2);

    // Output: manifest, blobs, binary scene, copied files; no cooked sources.
    WASP_CHECK(fs::exists(f.output / "cooked.manifest"));
    usize blobs = 0;
    for (const auto& entry : fs::directory_iterator(f.output / "Cooked")) blobs += entry.path().extension() == ".wca" ? 1 : 0;
    WASP_CHECK(blobs == 11);
    for (const char* gone : {"Textures/a.png", "Meshes/tri.obj", "Meshes/quad.gltf", "Meshes/quad.bin", "Materials/m.wmat", "Prefabs/tower.wprefab"})
        WASP_CHECK(!fs::exists(f.output / gone));
    WASP_CHECK(f.Read(f.output / "Scripts/notes.txt") == "not an asset: copied as is\n" && f.Read(f.output / "data.bin") == "raw game data");
    const std::string scene = f.Read(f.output / "Scenes/main.wscene");
    WASP_CHECK(IsSceneBinary(std::span(reinterpret_cast<const u8*>(scene.data()), scene.size())));

    // Load everything from both folders and compare.
    auto sourceEngine = MakeTestEngine();
    auto shipEngine = MakeTestEngine();
    WASP_REQUIRE(sourceEngine && shipEngine);
    ResourceManager& src = sourceEngine->Resources();
    ResourceManager& ship = shipEngine->Resources();
    src.SetContentDirectory(f.source.string());
    ship.SetContentDirectory(f.output.string());
    src.SetAsyncLoading(false);
    ship.SetAsyncLoading(false);
    WASP_CHECK(!src.HasCookedContent() && ship.HasCookedContent());

    for (const char* path : {"Meshes/tri.obj", "Meshes/quad.gltf", "Meshes/quad.gltf#mesh=0", "Meshes/quad.gltf#mesh=0&primitive=0"}) {
        MeshHandle a, b;
        WASP_REQUIRE(src.Load(path, a).IsOk());
        WASP_REQUIRE(ship.Load(path, b).IsOk());
        const MeshAsset &ma = *src.Get(a), &mb = *ship.Get(b);
        WASP_CHECK(ma.indices == mb.indices && ma.vertices.size() == mb.vertices.size());
        WASP_CHECK(std::memcmp(ma.vertices.data(), mb.vertices.data(), ma.vertices.size() * sizeof(MeshVertex)) == 0);
        WASP_CHECK(std::memcmp(ma.boundsMax, mb.boundsMax, sizeof(ma.boundsMax)) == 0);
    }
    for (const char* path : {"Textures/a.png", "Meshes/quad.gltf#image=0"}) {
        TextureHandle a, b;
        WASP_REQUIRE(src.Load(path, a).IsOk());
        WASP_REQUIRE(ship.Load(path, b).IsOk());
        WASP_CHECK(src.Get(a)->mips == ship.Get(b)->mips && src.Get(a)->srgb == ship.Get(b)->srgb && ship.Get(b)->width == 2);
    }
    for (ResourceManager* resources : {&src, &ship}) {
        TextureHandle h;
        WASP_REQUIRE(resources->Load("Textures/red.ktx2", h).IsOk());
        const TextureAsset* t = resources->Get(h);
        WASP_CHECK(t->format == TextureFormat::RGBA8 && t->mips.size() == 4 && t->mips[0][0] > 240 && t->mips[0][1] < 16);
    }
    ship.SetGpuTextureFormats(TextureFormatBit(TextureFormat::ASTC_4x4));
    TextureHandle astc;
    WASP_REQUIRE(ship.Reload("Textures/red.ktx2").IsOk());
    WASP_REQUIRE(ship.Load("Textures/red.ktx2", astc).IsOk());
    WASP_CHECK(ship.Get(astc)->format == TextureFormat::ASTC_4x4);
    for (const char* path : {"Materials/m.wmat", "Meshes/quad.gltf#material=0"}) {
        MaterialHandle a, b;
        WASP_REQUIRE(src.Load(path, a).IsOk());
        WASP_REQUIRE(ship.Load(path, b).IsOk());
        const MaterialAsset &ma = *src.Get(a), &mb = *ship.Get(b);
        WASP_CHECK(ma.baseTexture == mb.baseTexture && ma.roughness == mb.roughness && ma.metallic == mb.metallic);
        WASP_CHECK(ma.alphaMode == mb.alphaMode && ma.sampler == mb.sampler && ma.baseColor == mb.baseColor);
    }
    MaterialHandle gltfMaterial;
    WASP_REQUIRE(ship.Load("Meshes/quad.gltf#material=0", gltfMaterial).IsOk());
    WASP_CHECK(ship.Get(gltfMaterial)->baseTexture == "Textures/a.png" && ship.Get(gltfMaterial)->alphaMode == AlphaMode::Blend);
    for (const char* path : {"Prefabs/tower.wprefab", "Meshes/quad.gltf"}) {
        PrefabHandle a, b;
        WASP_REQUIRE(src.Load(path, a).IsOk());
        WASP_REQUIRE(ship.Load(path, b).IsOk());
        const PrefabAsset &pa = *src.Get(a), &pb = *ship.Get(b);
        WASP_REQUIRE(pa.nodes.size() == pb.nodes.size());
        for (usize i = 0; i < pa.nodes.size(); ++i) {
            WASP_CHECK(pa.nodes[i].path == pb.nodes[i].path && pa.nodes[i].type == pb.nodes[i].type && pa.nodes[i].parent == pb.nodes[i].parent);
            WASP_CHECK(pa.nodes[i].fields.size() == pb.nodes[i].fields.size());
        }
    }

    // The binary scene loads (its prefab instance comes expanded) and so does a prefab from cooked data.
    Scene* shipScene = shipEngine->CreateScene("Shipped");
    std::vector<ObjectId> roots;
    WASP_REQUIRE(LoadSceneFile(*shipScene, (f.output / "Scenes/main.wscene").string().c_str(), {}, &roots).IsOk());
    WASP_CHECK(roots.size() == 2 && shipScene->ObjectCount() == 3);
    ObjectId tower;
    WASP_REQUIRE(InstantiatePrefab(*shipScene, "Prefabs/tower.wprefab", {}, tower).IsOk());
    WASP_CHECK(shipScene->ObjectCount() == 5);

    // A damaged blob is an error on reload; the data loaded before stays.
    MeshHandle tri;
    WASP_REQUIRE(ship.Load("Meshes/tri.obj", tri).IsOk());
    const std::string manifest = f.Read(f.output / "cooked.manifest");
    const usize line = manifest.find(" Meshes/tri.obj\n");
    WASP_REQUIRE(line != std::string::npos);
    const usize blobStart = manifest.rfind(' ', line - 1) + 1;
    const std::string blobPath = manifest.substr(blobStart, line - blobStart);
    std::string blob = f.Read(f.output / blobPath);
    blob.resize(blob.size() - 3);
    std::ofstream(f.output / blobPath, std::ios::binary) << blob;
    const Result reload = ship.Reload("Meshes/tri.obj");
    WASP_CHECK(!reload.IsOk() && std::string(reload.Message()).find("cooked data") != std::string::npos);
    WASP_CHECK(ship.Get(tri) != nullptr && ship.Get(tri)->indices.size() == 3);
}

WASP_TEST(CookErrors) {
    Folders f;
    WriteContent(f);
    f.Write("Textures/broken.png", "not a png");
    f.Write("Scenes/bad.wscene", "wasp-scene 2\nobject NoSuchType\n id 1\nend\n");

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    CookReport report;
    // The output may not be inside the source (or contain it).
    WASP_CHECK(CookContent(*engine, f.source.string(), (f.source / "Out").string(), report).Code() == ErrorCode::InvalidArgument);
    WASP_CHECK(CookContent(*engine, f.source.string(), f.root.string(), report).Code() == ErrorCode::InvalidArgument);
    WASP_CHECK(CookContent(*engine, (f.root / "Missing").string(), f.output.string(), report).Code() == ErrorCode::NotFound);

    // Bad files are reported; everything else still cooks.
    const Result r = CookContent(*engine, f.source.string(), f.output.string(), report);
    WASP_CHECK(!r.IsOk() && report.errors.size() == 2);
    WASP_CHECK(report.resources == 11 && report.scenes == 1);
    WASP_CHECK(std::string(r.Message()).find("broken.png") != std::string::npos);
    WASP_CHECK(!fs::exists(f.output / "Scenes/bad.wscene"));
    // The engine's resource manager is left as it was.
    WASP_CHECK(engine->Resources().ContentDirectory().empty() && engine->Resources().AsyncLoading());

    // A damaged manifest is ignored: resources then load from their files (none here).
    std::ofstream(f.output / "cooked.manifest", std::ios::binary) << "wasp-cooked 7\n";
    auto ship = MakeTestEngine();
    WASP_REQUIRE(ship);
    ship->Resources().SetContentDirectory(f.output.string());
    WASP_CHECK(!ship->Resources().HasCookedContent());
}

WASP_TEST(CookThroughCApi) {
    Folders f;
    WriteContent(f);
    f.Write("Textures/broken.png", "not a png");
    WaspEngineDesc desc = {};
    desc.apiVersion = WASP_API_VERSION;
    WaspEngine* engine = nullptr;
    WASP_REQUIRE(wasp_engine_create(&desc, &engine) == WASP_OK);
    uint32_t resources = 0, scenes = 0, errors = 0;
    const std::string src = f.source.string(), out = f.output.string();
    WASP_CHECK(wasp_resources_cook(engine, src.c_str(), out.c_str(), &resources, &scenes, &errors) == WASP_ERROR_INVALID_ARGUMENT);
    WASP_CHECK(resources == 11 && scenes == 1 && errors == 1);
    WASP_CHECK(std::string(wasp_last_error()).find("broken.png") != std::string::npos);
    fs::remove(f.source / "Textures/broken.png");
    WASP_CHECK(wasp_resources_cook(engine, src.c_str(), out.c_str(), nullptr, nullptr, &errors) == WASP_OK && errors == 0);
    WASP_CHECK(wasp_resources_cook(engine, nullptr, out.c_str(), nullptr, nullptr, nullptr) == WASP_ERROR_INVALID_ARGUMENT);
    // The shipped folder answers through the C ABI too.
    WASP_CHECK(wasp_resources_set_content_directory(engine, out.c_str()) == WASP_OK);
    uint32_t vertices = 0;
    WASP_CHECK(wasp_resources_mesh_info(engine, "Meshes/tri.obj", &vertices, nullptr) == WASP_OK && vertices == 3);
    // Any spelling of a glTF part names the same (cooked) resource.
    WASP_CHECK(wasp_resources_mesh_info(engine, "Meshes/quad.gltf#primitive=00&mesh=0", &vertices, nullptr) == WASP_OK && vertices == 4);
    wasp_engine_destroy(engine);
}
