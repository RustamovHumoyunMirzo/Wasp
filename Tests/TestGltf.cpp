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
