// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "TestHelpers.h"
#include "TestImages.h"

#include <Wasp3D/Prefab/Prefab.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace wasp;

namespace {

struct GltfContent {
    std::filesystem::path root;
    GltfContent() {
        std::error_code ec;
        root = std::filesystem::temp_directory_path(ec) / "wasp_test_gltf";
        std::filesystem::remove_all(root, ec);
        std::filesystem::create_directories(root / "Meshes", ec);
    }
    ~GltfContent() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    void Write(const char* name, const std::string& bytes) const { std::ofstream(root / name, std::ios::binary) << bytes; }
};

template <class T>
void Append(std::string& s, std::initializer_list<T> values) {
    for (T v : values) s.append(reinterpret_cast<const char*>(&v), sizeof(T));
}

std::string Base64(const std::string& in) {
    static const char* kTable = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    usize i = 0;
    for (; i + 2 < in.size(); i += 3) {
        const u32 v = (u32(u8(in[i])) << 16) | (u32(u8(in[i + 1])) << 8) | u32(u8(in[i + 2]));
        for (int k = 3; k >= 0; --k) out.push_back(kTable[(v >> (6 * k)) & 63]);
    }
    if (i + 1 == in.size()) {
        const u32 v = u32(u8(in[i])) << 16;
        out += {kTable[(v >> 18) & 63], kTable[(v >> 12) & 63], '=', '='};
    } else if (i + 2 == in.size()) {
        const u32 v = (u32(u8(in[i])) << 16) | (u32(u8(in[i + 1])) << 8);
        out += {kTable[(v >> 18) & 63], kTable[(v >> 12) & 63], kTable[(v >> 6) & 63], '='};
    }
    return out;
}

// Unit quad in the XY plane facing +Z: 4 positions, 4 normals, 4 UVs, 6 u16 indices.
// Layout: positions @0 (48 bytes), normals @48 (48), uvs @96 (32), indices @128 (12).
std::string QuadBuffer() {
    std::string b;
    Append<f32>(b, {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0});
    Append<f32>(b, {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1});
    Append<f32>(b, {0, 1, 1, 1, 1, 0, 0, 0});
    Append<u16>(b, {0, 1, 2, 0, 2, 3});
    return b;
}

// glTF JSON for the quad; 'bufferJson' is the buffers array entry, 'nodesJson' the nodes array.
std::string QuadJson(const std::string& bufferJson, const std::string& nodesJson, const std::string& extra = "") {
    return R"({"asset":{"version":"2.0"},)" + extra + R"("scene":0,"scenes":[{"nodes":[0]}],"nodes":)" + nodesJson + R"(,
  "meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3}]}],
  "buffers":[)" + bufferJson + R"(],
  "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":128},{"buffer":0,"byteOffset":128,"byteLength":12}],
  "accessors":[
    {"bufferView":0,"byteOffset":0,"componentType":5126,"count":4,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},
    {"bufferView":0,"byteOffset":48,"componentType":5126,"count":4,"type":"VEC3"},
    {"bufferView":0,"byteOffset":96,"componentType":5126,"count":4,"type":"VEC2"},
    {"bufferView":1,"componentType":5123,"count":6,"type":"SCALAR"}]})";
}

std::string Glb(std::string json, std::string bin) {
    while (json.size() % 4) json.push_back(' ');
    while (bin.size() % 4) bin.push_back('\0');
    std::string glb;
    Append<u32>(glb, {0x46546C67u, 2u, u32(12 + 8 + json.size() + 8 + bin.size())});
    Append<u32>(glb, {u32(json.size()), 0x4E4F534Au});
    glb += json;
    Append<u32>(glb, {u32(bin.size()), 0x004E4942u});
    return glb + bin;
}

bool Near(f32 a, f32 b) { return std::fabs(a - b) < 1e-5f; }

// Every triangle's winding agrees with its vertex normals (front faces counter-clockwise).
bool WindingMatchesNormals(const MeshAsset& m) {
    for (usize t = 0; t + 2 < m.indices.size(); t += 3) {
        const f32* p0 = m.vertices[m.indices[t]].position;
        const f32* p1 = m.vertices[m.indices[t + 1]].position;
        const f32* p2 = m.vertices[m.indices[t + 2]].position;
        const f32 e1[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
        const f32 e2[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
        const f32 n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        const f32* vn = m.vertices[m.indices[t]].normal;
        if (n[0] * vn[0] + n[1] * vn[1] + n[2] * vn[2] <= 0.f) return false;
    }
    return true;
}

} // namespace

WASP_TEST(GltfMeshImport) {
    GltfContent content;
    const std::string buffer = QuadBuffer();
    const std::string dataUri = R"({"byteLength":140,"uri":"data:application/octet-stream;base64,)" + Base64(buffer) + R"("})";
    // Parent translated by (1,0,0), child (with the mesh) by (0,2,0).
    content.Write("Meshes/embedded.gltf",
                  QuadJson(dataUri, R"([{"translation":[1,0,0],"children":[1]},{"translation":[0,2,0],"mesh":0,"name":"Café"}])"));
    // GLB, mirrored in X by a matrix.
    content.Write("Meshes/mirrored.glb",
                  Glb(QuadJson(R"({"byteLength":140})", R"([{"mesh":0,"matrix":[-1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1]}])"), buffer));
    // External buffer with a percent-encoded and JSON-escaped name.
    content.Write("Meshes/quad data.bin", buffer);
    content.Write("Meshes/external.gltf", QuadJson(R"({"byteLength":140,"uri":"quad%20data.bin"})", R"([{"mesh":0}])"));

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.root.string());

    MeshHandle h;
    WASP_REQUIRE(resources.Load("Meshes/embedded.gltf", h).IsOk());
    const MeshAsset* m = resources.Get(h);
    WASP_CHECK(m->vertices.size() == 4 && m->indices.size() == 6);
    WASP_CHECK(Near(m->boundsMin[0], 1) && Near(m->boundsMin[1], 2) && Near(m->boundsMax[0], 2) && Near(m->boundsMax[1], 3));
    WASP_CHECK(Near(m->vertices[2].uv[0], 1) && Near(m->vertices[2].uv[1], 0)); // glTF UVs are already top-down
    WASP_CHECK(Near(m->vertices[0].normal[2], 1) && WindingMatchesNormals(*m));

    WASP_REQUIRE(resources.Load("Meshes/mirrored.glb", h).IsOk());
    m = resources.Get(h);
    WASP_CHECK(Near(m->boundsMin[0], -1) && Near(m->boundsMax[0], 0));
    WASP_CHECK(Near(m->vertices[0].normal[2], 1) && WindingMatchesNormals(*m)); // winding flipped back to CCW

    WASP_REQUIRE(resources.Load("Meshes/external.gltf", h).IsOk());
    WASP_CHECK(resources.Get(h)->indices.size() == 6);
}

WASP_TEST(GltfStripsFlatNormalsAndScenelessFiles) {
    GltfContent content;
    // Triangle strip of 4 vertices in the XY plane, no normals, no indices, no scenes or nodes.
    std::string b;
    Append<f32>(b, {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0});
    const std::string json = R"({"asset":{"version":"2.1"},
      "meshes":[{"primitives":[{"attributes":{"POSITION":0},"mode":5},{"attributes":{"POSITION":0},"mode":1}]}],
      "buffers":[{"byteLength":48,"uri":"data:application/octet-stream;base64,)" + Base64(b) + R"("}],
      "bufferViews":[{"buffer":0,"byteLength":48}],
      "accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3"}]})";
    content.Write("Meshes/strip.gltf", json);

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.root.string());
    MeshHandle h;
    WASP_REQUIRE(resources.Load("Meshes/strip.gltf", h).IsOk());
    const MeshAsset* m = resources.Get(h);
    WASP_CHECK(m->indices.size() == 6 && m->vertices.size() == 6); // 2 triangles, flat-shaded; the line primitive is skipped
    WASP_CHECK(WindingMatchesNormals(*m) && Near(m->vertices[0].normal[2], 1) && Near(m->vertices[3].normal[2], 1));
}

WASP_TEST(GltfRejectsMalformedFiles) {
    GltfContent content;
    const std::string buffer = QuadBuffer();
    const std::string uri = R"({"byteLength":140,"uri":"data:application/octet-stream;base64,)" + Base64(buffer) + R"("})";
    const std::string good = QuadJson(uri, R"([{"mesh":0}])");
    auto variant = [&](const std::string& from, const std::string& to) {
        std::string s = good;
        const usize at = s.find(from);
        WASP_CHECK(at != std::string::npos);
        if (at != std::string::npos) s.replace(at, from.size(), to);
        return s;
    };
    struct Case {
        const char* file;
        std::string data;
        const char* expect;
    };
    const Case cases[] = {
        {"Meshes/bad_json.gltf", good.substr(0, good.size() / 2), "JSON line"},
        {"Meshes/v1.gltf", variant(R"("version":"2.0")", R"("version":"1.0")"), "unsupported version"},
        {"Meshes/ext.gltf", QuadJson(uri, R"([{"mesh":0}])", R"("extensionsRequired":["KHR_draco_mesh_compression"],)"), "KHR_draco"},
        {"Meshes/overrun.gltf", variant(R"("count":4,"type":"VEC2")", R"("count":5,"type":"VEC2")"), "runs past the end"},
        {"Meshes/view.gltf", variant(R"("byteOffset":128,"byteLength":12)", R"("byteOffset":128,"byteLength":13)"), "runs past the end"},
        {"Meshes/index.gltf", good, "index out of range"}, // data replaced below: index 9 of 4 vertices
        {"Meshes/cycle.gltf", QuadJson(uri, R"([{"mesh":0,"children":[1]},{"children":[0]}])"), "cycle"},
        {"Meshes/type.gltf", variant(R"("count":4,"type":"VEC3","min")", R"("count":4,"type":"VEC4","min")"), "expected type VEC3"},
        {"Meshes/sparse.gltf", variant(R"("type":"VEC2"})", R"("type":"VEC2","sparse":{}})"), "sparse"},
        {"Meshes/escape.gltf", QuadJson(R"({"byteLength":140,"uri":"../../outside.bin"})", R"([{"mesh":0}])"), "inside the content directory"},
        {"Meshes/missing.gltf", QuadJson(R"({"byteLength":140,"uri":"nope.bin"})", R"([{"mesh":0}])"), "buffers[0]"},
        {"Meshes/base64.gltf", QuadJson(R"({"byteLength":140,"uri":"data:application/octet-stream;base64,@@@@"})", R"([{"mesh":0}])"),
         "invalid base64"},
        {"Meshes/glb.glb", Glb(good, buffer).substr(0, 30), "GLB"},
    };
    // An index past the vertex count (vertex 9 of 4).
    std::string badIndex = QuadBuffer();
    const u16 nine = 9;
    std::memcpy(&badIndex[128 + 2 * 2], &nine, 2);
    const std::string badIndexJson = QuadJson(R"({"byteLength":140,"uri":"data:application/octet-stream;base64,)" + Base64(badIndex) + R"("})",
                                              R"([{"mesh":0}])");
    for (const Case& c : cases) content.Write(c.file, std::string(c.file) == "Meshes/index.gltf" ? badIndexJson : c.data);

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.root.string());
    for (const Case& c : cases) {
        MeshHandle h;
        const Result r = resources.Load(c.file, h);
        const bool ok = r.Code() == ErrorCode::InvalidArgument && std::string(r.Message()).find(c.expect) != std::string::npos;
        if (!ok) std::printf("  %s -> %s\n", c.file, r.Message());
        WASP_CHECK(ok);
    }
}

WASP_TEST(GltfSurvivesCorruptedInput) {
    // Deterministic mutation pass: every corrupted file must load or fail cleanly.
    GltfContent content;
    const std::string glb = Glb(QuadJson(R"({"byteLength":140})", R"([{"mesh":0,"children":[]}])"), QuadBuffer());
    content.Write("Meshes/fuzz.glb", glb);
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.root.string());
    MeshHandle h;
    WASP_REQUIRE(resources.Load("Meshes/fuzz.glb", h).IsOk());

    u32 seed = 12345;
    auto next = [&] { return seed = seed * 1664525u + 1013904223u; };
    static constexpr char kInteresting[] = {'0', '9', '-', '"', '{', '}', '[', ']', ',', ':', '\0', '\xff', 'e', '.'};
    int loaded = 0, failed = 0;
    for (int i = 0; i < 400; ++i) {
        std::string mutated = glb;
        const int edits = 1 + int(next() % 4);
        for (int e = 0; e < edits; ++e) {
            const usize at = next() % mutated.size();
            switch (next() % 3) {
            case 0: mutated[at] = kInteresting[next() % sizeof(kInteresting)]; break;
            case 1: mutated[at] = char(next() & 0xff); break;
            default: mutated.resize(at); break;
            }
            if (mutated.empty()) mutated = "x";
        }
        content.Write("Meshes/fuzz.glb", mutated);
        const Result r = resources.Reload("Meshes/fuzz.glb");
        (r.IsOk() ? loaded : failed)++;
    }
    WASP_CHECK(loaded > 0 && failed > 0); // both paths exercised
}

// Two quads in one mesh (two primitives) with two materials: one with a color
// factor and a PNG embedded in the GLB binary chunk, one with an external PNG.
WASP_TEST(GltfMaterialsTexturesAndPrimitives) {
    GltfContent content;
    std::error_code ec;
    std::filesystem::create_directories(content.root / "Meshes" / "tex", ec);
    const std::string red = test::MakePng(2, 2, std::vector<u8>(16, 0)); // embedded: 2x2
    std::vector<u8> pixels(4 * 4 * 4, 255);
    content.Write("Meshes/tex/blue.png", test::MakePng(4, 4, pixels)); // external: 4x4

    std::string bin = QuadBuffer(); // 140 bytes
    while (bin.size() % 4) bin.push_back('\0');
    const usize imageOffset = bin.size();
    bin += red;
    const std::string json = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],
      "nodes":[{"name":"Sign","mesh":0},{"name":"Plain","mesh":1,"translation":[3,0,0]}],
      "meshes":[{"primitives":[
          {"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3,"material":0},
          {"attributes":{"POSITION":0},"mode":1},
          {"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"material":1}]},
        {"primitives":[{"attributes":{"POSITION":0,"NORMAL":1},"indices":3}]}],
      "materials":[
        {"name":"Paint","pbrMetallicRoughness":{"baseColorFactor":[0.5,0.25,1,1],"baseColorTexture":{"index":0}}},
        {"pbrMetallicRoughness":{"baseColorTexture":{"index":1}}},
        {"name":"NoPbr"}],
      "textures":[{"source":0},{"source":1}],
      "images":[{"bufferView":2,"mimeType":"image/png"},{"uri":"tex/blue%2Epng"}],
      "buffers":[{"byteLength":)" + std::to_string(bin.size()) + R"(}],
      "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":128},{"buffer":0,"byteOffset":128,"byteLength":12},
                     {"buffer":0,"byteOffset":)" + std::to_string(imageOffset) + R"(,"byteLength":)" + std::to_string(red.size()) + R"(}],
      "accessors":[
        {"bufferView":0,"byteOffset":0,"componentType":5126,"count":4,"type":"VEC3"},
        {"bufferView":0,"byteOffset":48,"componentType":5126,"count":4,"type":"VEC3"},
        {"bufferView":0,"byteOffset":96,"componentType":5126,"count":4,"type":"VEC2"},
        {"bufferView":1,"componentType":5123,"count":6,"type":"SCALAR"}]})";
    content.Write("Meshes/sign.glb", Glb(json, bin));

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.root.string());
    resources.SetAsyncLoading(false);

    // Materials.
    MaterialHandle m0, m1, m2;
    WASP_REQUIRE(resources.Load("Meshes/sign.glb#material=0", m0).IsOk());
    WASP_CHECK(resources.Get(m0)->baseColor == Color(0.5f, 0.25f, 1.f, 1.f));
    WASP_CHECK(resources.Get(m0)->baseTexture == "Meshes/sign.glb#image=0");
    WASP_REQUIRE(resources.Load("Meshes/sign.glb#material=1", m1).IsOk());
    WASP_CHECK(resources.Get(m1)->baseTexture == "Meshes/tex/blue.png");
    WASP_REQUIRE(resources.Load("Meshes/sign.glb#material=2", m2).IsOk());
    WASP_CHECK(resources.Get(m2)->baseTexture.empty() && resources.Get(m2)->baseColor == Color(1, 1, 1, 1));
    // Textures.
    TextureHandle t0, t1;
    WASP_REQUIRE(resources.Load("Meshes/sign.glb#image=0", t0).IsOk());
    WASP_CHECK(resources.Get(t0)->width == 2 && resources.Get(t0)->height == 2);
    WASP_REQUIRE(resources.Load(resources.Get(m1)->baseTexture, t1).IsOk());
    WASP_CHECK(resources.Get(t1)->width == 4);
    // Primitives: 0 and 2 are triangles (1 is lines); the whole mesh holds both quads.
    MeshHandle whole, p0, p2;
    WASP_REQUIRE(resources.Load("Meshes/sign.glb#mesh=0", whole).IsOk());
    WASP_REQUIRE(resources.Load("Meshes/sign.glb#mesh=0&primitive=0", p0).IsOk());
    WASP_REQUIRE(resources.Load("Meshes/sign.glb#mesh=0&primitive=2", p2).IsOk());
    // Primitive 2 has 4 vertices and no indices: one triangle.
    WASP_CHECK(resources.Get(p0)->indices.size() == 6 && resources.Get(p2)->indices.size() == 3);
    WASP_CHECK(resources.Get(whole)->indices.size() == 9);

    // As a prefab: the sign shows primitive 0 and gets a child for primitive 2,
    // each with its material; the plain mesh has one primitive and no material.
    Scene* scene = engine->CreateScene("Main");
    ObjectId root;
    WASP_REQUIRE(InstantiatePrefab(*scene, "Meshes/sign.glb", {}, root).IsOk());
    auto field = [&](ObjectId id, const char* name) {
        Value v;
        WASP_CHECK(scene->GetField(id, *scene->Record(id)->type->FindField(name), v).IsOk());
        return std::string(v.as.string.data, v.as.string.length);
    };
    const ObjectId sign = scene->Record(root)->firstChild;
    WASP_REQUIRE(sign.IsValid());
    const ObjectId plain = scene->Record(sign)->nextSibling;
    const ObjectId part = scene->Record(sign)->firstChild;
    WASP_REQUIRE(plain.IsValid() && part.IsValid());
    WASP_CHECK(field(sign, "mesh") == "Meshes/sign.glb#mesh=0&primitive=0" && field(sign, "material") == "Meshes/sign.glb#material=0");
    WASP_CHECK(field(part, "mesh") == "Meshes/sign.glb#mesh=0&primitive=2" && field(part, "material") == "Meshes/sign.glb#material=1");
    WASP_CHECK(scene->Record(part)->name == "Sign part 2");
    WASP_CHECK(field(plain, "mesh") == "Meshes/sign.glb#mesh=1" && field(plain, "material").empty());
    // Reloading the file reloads its materials and textures (dependencies).
    const u32 revision = resources.Revision(t0);
    WASP_REQUIRE(resources.Reload("Meshes/sign.glb").IsOk());
    WASP_CHECK(resources.Revision(t0) == revision + 1 && resources.Revision(m0) > 0);
    // Bad selections (after the reload: Reload reports parts that fail to load).
    MeshHandle badMesh;
    MaterialHandle badMaterial;
    TextureHandle badTexture;
    WASP_CHECK(!resources.Load("Meshes/sign.glb#mesh=0&primitive=1", badMesh).IsOk()); // lines only
    WASP_CHECK(!resources.Load("Meshes/sign.glb#mesh=0&primitive=9", badMesh).IsOk());
    WASP_CHECK(!resources.Load("Meshes/sign.glb#primitive=0", badMesh).IsOk());
    WASP_CHECK(!resources.Load("Meshes/sign.glb#mesh=0&mesh=1", badMesh).IsOk());
    WASP_CHECK(!resources.Load("Meshes/sign.glb#material=7", badMaterial).IsOk());
    WASP_CHECK(!resources.Load("Meshes/sign.glb#image=x", badTexture).IsOk());
    WASP_CHECK(!resources.Load("Meshes/sign.glb#mesh=0", badTexture).IsOk());
    WASP_CHECK(!resources.Load("Meshes/sign.glb", badMaterial).IsOk()); // which material?
}

// Every metallic-roughness material input: factors, five texture slots,
// sampler, alpha mode, double-sidedness, emissive strength, texture
// transforms and UV sets, and KHR_texture_basisu sources (preferred).
WASP_TEST(GltfPbrMaterials) {
    GltfContent content;
    const std::string json = QuadJson(R"({"byteLength":140,"uri":"quad.bin"})", R"([{"mesh":0}])", R"(
      "extensionsUsed":["KHR_materials_emissive_strength","KHR_texture_basisu","KHR_texture_transform"],
      "materials":[
        {"name":"Full",
         "pbrMetallicRoughness":{"baseColorFactor":[1,0.5,0.25,0.75],"baseColorTexture":{"index":0,
                                   "extensions":{"KHR_texture_transform":{"offset":[0.5,0.25],"scale":[2,3],"rotation":1.5}}},
                                 "metallicFactor":0.25,"roughnessFactor":0.75,"metallicRoughnessTexture":{"index":1}},
         "normalTexture":{"index":2,"scale":0.5},
         "occlusionTexture":{"index":0,"strength":0.3},
         "emissiveTexture":{"index":1},"emissiveFactor":[1,0.5,0],
         "extensions":{"KHR_materials_emissive_strength":{"emissiveStrength":4}},
         "alphaMode":"MASK","alphaCutoff":0.25,"doubleSided":true},
        {"name":"Defaults"},
        {"alphaMode":"BLEND","pbrMetallicRoughness":{"baseColorTexture":{"index":0,"texCoord":1}},
         "emissiveTexture":{"index":1,"texCoord":2},
         "normalTexture":{"index":1,"extensions":{"KHR_texture_transform":{"texCoord":1}}}}],
      "samplers":[{"magFilter":9728,"minFilter":9984,"wrapS":33071,"wrapT":33648}],
      "textures":[{"source":0,"sampler":0},{"source":1},
                  {"source":0,"extensions":{"KHR_texture_basisu":{"source":2}}}],
      "images":[{"uri":"a.png"},{"uri":"b.png"},{"uri":"c.ktx2"}],)");
    content.Write("Meshes/pbr.gltf", json);
    content.Write("Meshes/quad.bin", QuadBuffer());

    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    ResourceManager& resources = engine->Resources();
    resources.SetContentDirectory(content.root.string());
    resources.SetAsyncLoading(false);

    MaterialHandle full, defaults, blend;
    WASP_REQUIRE(resources.Load("Meshes/pbr.gltf#material=0", full).IsOk());
    const MaterialAsset* m = resources.Get(full);
    WASP_CHECK(m->baseColor == Color(1.f, 0.5f, 0.25f, 0.75f) && m->baseTexture == "Meshes/a.png");
    WASP_CHECK(Near(m->metallic, 0.25f) && Near(m->roughness, 0.75f) && m->metallicRoughnessTexture == "Meshes/b.png");
    WASP_CHECK(m->baseTransform.offset[0] == 0.5f && m->baseTransform.offset[1] == 0.25f && m->baseTransform.scale[0] == 2.f &&
               m->baseTransform.scale[1] == 3.f && m->baseTransform.rotation == 1.5f && m->baseTransform.uvSet == 0);
    WASP_CHECK(m->metallicRoughnessTransform == TextureTransform{});
    WASP_CHECK(m->normalTexture == "Meshes/c.ktx2" && Near(m->normalScale, 0.5f)); // the basisu source wins
    WASP_CHECK(m->occlusionTexture == "Meshes/a.png" && Near(m->occlusionStrength, 0.3f));
    WASP_CHECK(m->emissiveTexture == "Meshes/b.png" && Near(m->emissive.r, 4.f) && Near(m->emissive.g, 2.f) && Near(m->emissive.b, 0.f));
    WASP_CHECK(m->alphaMode == AlphaMode::Mask && Near(m->alphaCutoff, 0.25f) && m->doubleSided);
    WASP_CHECK(m->sampler.magFilter == TextureFilter::Nearest && m->sampler.minFilter == TextureFilter::Nearest &&
               m->sampler.mipFilter == TextureFilter::Nearest);
    WASP_CHECK(m->sampler.wrapU == TextureWrap::Clamp && m->sampler.wrapV == TextureWrap::Mirror);

    WASP_REQUIRE(resources.Load("Meshes/pbr.gltf#material=1", defaults).IsOk());
    m = resources.Get(defaults); // glTF defaults: fully metallic and rough, opaque, one-sided
    WASP_CHECK(Near(m->metallic, 1.f) && Near(m->roughness, 1.f) && m->alphaMode == AlphaMode::Opaque && !m->doubleSided);
    WASP_CHECK(m->baseTexture.empty() && m->normalTexture.empty() && m->emissive.r == 0.f);
    WASP_CHECK(m->sampler == SamplerSettings{});

    WASP_REQUIRE(resources.Load("Meshes/pbr.gltf#material=2", blend).IsOk());
    m = resources.Get(blend); // TEXCOORD_1 is read; sets past it are not, so that map is left out
    WASP_CHECK(m->alphaMode == AlphaMode::Blend && m->baseTexture == "Meshes/a.png" && m->baseTransform.uvSet == 1);
    WASP_CHECK(m->normalTexture == "Meshes/b.png" && m->normalTransform.uvSet == 1); // the transform's texCoord overrides
    WASP_CHECK(m->emissiveTexture.empty());

    // Imported meshes get tangents: the quad's UVs run along +X.
    MeshHandle quad;
    WASP_REQUIRE(resources.Load("Meshes/pbr.gltf", quad).IsOk());
    for (const MeshVertex& v : resources.Get(quad)->vertices)
        WASP_CHECK(Near(v.tangent[0], 1.f) && Near(v.tangent[1], 0.f) && Near(v.tangent[2], 0.f) && Near(std::fabs(v.tangent[3]), 1.f));
}
