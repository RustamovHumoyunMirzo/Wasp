// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "GltfLoader.h"

#include "Json.h"

#include <Wasp3D/Core/Math.h>

#include <cmath>
#include <cstring>
#include <limits>

namespace wasp {
namespace {

constexpr u32 kGlbMagic = 0x46546C67;     // "glTF"
constexpr u32 kChunkJson = 0x4E4F534A;    // "JSON"
constexpr u32 kChunkBin = 0x004E4942;     // "BIN\0"
constexpr usize kMaxVertices = usize(1) << 26;
constexpr usize kMaxIndices = usize(1) << 28;

// Component types.
constexpr int kByte = 5120, kUnsignedByte = 5121, kShort = 5122, kUnsignedShort = 5123, kUnsignedInt = 5125, kFloat = 5126;

u32 Le32(const char* p) {
    const auto* b = reinterpret_cast<const u8*>(p);
    return u32(b[0]) | (u32(b[1]) << 8) | (u32(b[2]) << 16) | (u32(b[3]) << 24);
}

struct Buffer {
    std::string data;
};

struct View {
    usize buffer = 0, offset = 0, length = 0, stride = 0;
};

class Importer {
public:
    Importer(const GltfFileReader& readFile, MeshAsset& out, i32 onlyMesh, GltfSceneInfo* sceneInfo, i32 onlyPrimitive = -1)
        : m_readFile(readFile), m_out(out), m_onlyMesh(onlyMesh), m_onlyPrimitive(onlyPrimitive), m_sceneInfo(sceneInfo) {}

    std::string error;

    // Parses the document and its buffers; enough for materials and images.
    bool Open(std::string_view data) {
        std::string_view json = data;
        std::string_view bin;
        bool haveBin = false;
        if (data.size() >= 4 && Le32(data.data()) == kGlbMagic) {
            if (!Glb(data, json, bin, haveBin)) return false;
        }
        std::string jsonError;
        if (!ParseJson(json, m_root, jsonError).IsOk()) return Fail(jsonError);
        if (!m_root.IsObject()) return Fail("the document is not a JSON object");
        if (!Asset()) return false;
        return Buffers(bin, haveBin) && Views();
    }

    bool Run(std::string_view data) {
        if (!Open(data)) return false;
        if (m_onlyMesh >= 0) {
            if (!Mesh(usize(m_onlyMesh), Mat4::Identity())) return false;
            if (m_out.vertices.empty())
                return Fail(m_onlyPrimitive >= 0 ? "mesh " + std::to_string(m_onlyMesh) + " primitive " + std::to_string(m_onlyPrimitive) + " has no triangle geometry"
                                                 : "mesh " + std::to_string(m_onlyMesh) + " has no triangle geometry");
        } else {
            if (!Scene()) return false;
            if (m_sceneInfo) return Meshes();
            if (m_out.vertices.empty()) return Fail("no triangle geometry in the scene");
        }
        m_out.ComputeBounds();
        return true;
    }

private:
    bool Fail(std::string message) {
        if (error.empty()) error = "glTF: " + std::move(message);
        return false;
    }

    // ---- JSON helpers --------------------------------------------------------
    const JsonValue* Array(const JsonValue& obj, const char* key) const {
        const JsonValue* v = obj.Find(key);
        return v && v->IsArray() ? v : nullptr;
    }
    // Reads a non-negative integer member (0 when absent and not required); false if invalid.
    bool Index(const JsonValue& obj, const char* key, usize& out, bool required) {
        const JsonValue* v = obj.Find(key);
        if (!v) {
            if (required) return Fail(std::string("missing '") + key + "'");
            out = 0;
            return true;
        }
        if (!v->IsNumber() || v->number < 0 || v->number > 9.0e15 || v->number != std::floor(v->number))
            return Fail(std::string("'") + key + "' must be a non-negative integer");
        out = usize(v->number);
        return true;
    }
    const JsonValue* Element(const char* arrayName, usize index) {
        const JsonValue* a = Array(m_root, arrayName);
        if (!a || index >= a->items.size()) {
            Fail(std::string(arrayName) + " index " + std::to_string(index) + " out of range");
            return nullptr;
        }
        if (!a->items[index].IsObject()) {
            Fail(std::string(arrayName) + "[" + std::to_string(index) + "] is not an object");
            return nullptr;
        }
        return &a->items[index];
    }

    // ---- container -----------------------------------------------------------
    bool Glb(std::string_view data, std::string_view& json, std::string_view& bin, bool& haveBin) {
        if (data.size() < 20) return Fail("GLB file too small");
        if (Le32(data.data() + 4) != 2) return Fail("GLB version is not 2");
        const usize length = Le32(data.data() + 8);
        if (length > data.size() || length < 20) return Fail("GLB length does not match the file");
        usize pos = 12;
        bool first = true;
        while (pos + 8 <= length) {
            const usize chunkLength = Le32(data.data() + pos);
            const u32 type = Le32(data.data() + pos + 4);
            pos += 8;
            if (chunkLength > length - pos) return Fail("GLB chunk runs past the end of the file");
            const std::string_view body = data.substr(pos, chunkLength);
            if (first && type != kChunkJson) return Fail("GLB does not start with a JSON chunk");
            if (first) json = body;
            else if (type == kChunkBin && !haveBin) bin = body, haveBin = true;
            first = false;
            pos += (chunkLength + 3) & ~usize(3);
        }
        if (first) return Fail("GLB has no JSON chunk");
        return true;
    }

    bool Asset() {
        const JsonValue* asset = m_root.Find("asset");
        const JsonValue* version = asset ? asset->Find("version") : nullptr;
        if (!version || !version->IsString()) return Fail("missing asset.version");
        if (!version->string.starts_with("2.")) return Fail("unsupported version '" + version->string + "' (supported: 2.x)");
        if (const JsonValue* minVersion = asset->Find("minVersion"); minVersion && minVersion->IsString() && minVersion->string != "2.0")
            return Fail("requires glTF " + minVersion->string);
        if (const JsonValue* required = Array(m_root, "extensionsRequired"); required && !required->items.empty()) {
            const JsonValue& e = required->items.front();
            return Fail("required extension '" + (e.IsString() ? e.string : std::string("?")) + "' is not supported");
        }
        return true;
    }

    static bool Base64(std::string_view in, std::string& out) {
        auto value = [](char c) -> int {
            if (c >= 'A' && c <= 'Z') return c - 'A';
            if (c >= 'a' && c <= 'z') return c - 'a' + 26;
            if (c >= '0' && c <= '9') return c - '0' + 52;
            if (c == '+' || c == '-') return 62;
            if (c == '/' || c == '_') return 63;
            return -1;
        };
        while (!in.empty() && in.back() == '=') in.remove_suffix(1);
        if (in.size() % 4 == 1) return false;
        out.clear();
        out.reserve(in.size() / 4 * 3 + 2);
        u32 acc = 0;
        int bits = 0;
        for (char c : in) {
            const int v = value(c);
            if (v < 0) return false;
            acc = (acc << 6) | u32(v);
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                out.push_back(char((acc >> bits) & 0xFF));
            }
        }
        return true;
    }

    static bool PercentDecode(std::string_view in, std::string& out) {
        out.clear();
        for (usize i = 0; i < in.size(); ++i) {
            if (in[i] != '%') {
                out.push_back(in[i]);
                continue;
            }
            if (i + 2 >= in.size()) return false;
            int v = 0;
            for (int k = 1; k <= 2; ++k) {
                const char c = in[i + usize(k)];
                const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
                if (d < 0) return false;
                v = v * 16 + d;
            }
            if (v == 0) return false;
            out.push_back(char(v));
            i += 2;
        }
        return true;
    }

    bool Buffers(std::string_view bin, bool haveBin) {
        const JsonValue* buffers = Array(m_root, "buffers");
        if (!buffers) return true;
        m_buffers.resize(buffers->items.size());
        for (usize i = 0; i < buffers->items.size(); ++i) {
            const JsonValue& b = buffers->items[i];
            const std::string name = "buffers[" + std::to_string(i) + "]";
            if (!b.IsObject()) return Fail(name + " is not an object");
            usize length = 0;
            if (!Index(b, "byteLength", length, true)) return false;
            std::string& data = m_buffers[i].data;
            const JsonValue* uri = b.Find("uri");
            if (!uri) {
                if (i != 0 || !haveBin) return Fail(name + " has no uri and there is no GLB binary chunk");
                data.assign(bin);
            } else if (!uri->IsString()) {
                return Fail(name + ".uri is not a string");
            } else if (uri->string.starts_with("data:")) {
                const usize comma = uri->string.find(',');
                if (comma == std::string::npos || std::string_view(uri->string).substr(0, comma).find(";base64") == std::string_view::npos)
                    return Fail(name + ": only base64 data URIs are supported");
                if (!Base64(std::string_view(uri->string).substr(comma + 1), data)) return Fail(name + ": invalid base64");
            } else {
                std::string path;
                if (!PercentDecode(uri->string, path)) return Fail(name + ": invalid URI");
                std::string fileData;
                if (Result r = m_readFile(path, fileData); !r.IsOk()) return Fail(name + ": " + r.Message());
                data = std::move(fileData);
            }
            if (data.size() < length) return Fail(name + " is shorter than its byteLength");
            data.resize(length);
        }
        return true;
    }

    bool Views() {
        const JsonValue* views = Array(m_root, "bufferViews");
        if (!views) return true;
        m_views.resize(views->items.size());
        for (usize i = 0; i < views->items.size(); ++i) {
            const JsonValue& v = views->items[i];
            const std::string name = "bufferViews[" + std::to_string(i) + "]";
            if (!v.IsObject()) return Fail(name + " is not an object");
            View& view = m_views[i];
            if (!Index(v, "buffer", view.buffer, true) || !Index(v, "byteOffset", view.offset, false) ||
                !Index(v, "byteLength", view.length, true) || !Index(v, "byteStride", view.stride, false))
                return false;
            if (view.buffer >= m_buffers.size()) return Fail(name + ".buffer out of range");
            const usize size = m_buffers[view.buffer].data.size();
            if (view.offset > size || view.length > size - view.offset) return Fail(name + " runs past the end of its buffer");
            if (view.stride != 0 && (view.stride < 4 || view.stride > 252)) return Fail(name + ".byteStride must be 4..252");
        }
        return true;
    }

    // ---- accessors -----------------------------------------------------------
    // Reads accessor 'index' as 'components' floats per element (integer
    // types converted: normalized to [0,1] / [-1,1], otherwise as-is).
    bool ReadFloats(usize index, usize components, std::vector<f32>& out, usize& count) {
        int componentType = 0;
        const char* bytes = nullptr;
        usize stride = 0;
        if (!Access(index, components, false, componentType, bytes, stride, count)) return false;
        const JsonValue* acc = Element("accessors", index);
        const JsonValue* norm = acc->Find("normalized");
        const bool normalized = norm && norm->type == JsonValue::Type::Bool && norm->boolean;
        out.resize(count * components);
        const usize size = ComponentSize(componentType);
        for (usize e = 0; e < count; ++e)
            for (usize c = 0; c < components; ++c) {
                const char* p = bytes ? bytes + e * stride + c * size : nullptr;
                f32 v = 0.f;
                if (p) {
                    switch (componentType) {
                    case kFloat: std::memcpy(&v, p, 4); break;
                    case kByte: { i8 x; std::memcpy(&x, p, 1); v = normalized ? std::fmax(f32(x) / 127.f, -1.f) : f32(x); break; }
                    case kUnsignedByte: { u8 x; std::memcpy(&x, p, 1); v = normalized ? f32(x) / 255.f : f32(x); break; }
                    case kShort: { i16 x; std::memcpy(&x, p, 2); v = normalized ? std::fmax(f32(x) / 32767.f, -1.f) : f32(x); break; }
                    case kUnsignedShort: { u16 x; std::memcpy(&x, p, 2); v = normalized ? f32(x) / 65535.f : f32(x); break; }
                    default: { u32 x; std::memcpy(&x, p, 4); v = f32(x); break; }
                    }
                }
                if (!std::isfinite(v)) return Fail("accessors[" + std::to_string(index) + "] contains a non-finite value");
                out[e * components + c] = v;
            }
        return true;
    }

    bool ReadIndices(usize index, std::vector<u32>& out) {
        int componentType = 0;
        const char* bytes = nullptr;
        usize stride = 0, count = 0;
        if (!Access(index, 1, true, componentType, bytes, stride, count)) return false;
        if (!bytes) return Fail("index accessor has no bufferView");
        out.resize(count);
        for (usize e = 0; e < count; ++e) {
            const char* p = bytes + e * stride;
            if (componentType == kUnsignedByte) out[e] = u8(*p);
            else if (componentType == kUnsignedShort) { u16 x; std::memcpy(&x, p, 2); out[e] = x; }
            else std::memcpy(&out[e], p, 4);
        }
        return true;
    }

    static usize ComponentSize(int type) {
        switch (type) {
        case kByte: case kUnsignedByte: return 1;
        case kShort: case kUnsignedShort: return 2;
        case kUnsignedInt: case kFloat: return 4;
        default: return 0;
        }
    }

    bool Access(usize index, usize components, bool indices, int& componentType, const char*& bytes, usize& stride, usize& count) {
        const JsonValue* acc = Element("accessors", index);
        if (!acc) return false;
        const std::string name = "accessors[" + std::to_string(index) + "]";
        usize type = 0;
        if (!Index(*acc, "componentType", type, true) || !Index(*acc, "count", count, true)) return false;
        componentType = int(type);
        const usize size = ComponentSize(componentType);
        if (size == 0) return Fail(name + ": invalid componentType");
        if (indices && componentType != kUnsignedByte && componentType != kUnsignedShort && componentType != kUnsignedInt)
            return Fail(name + ": indices must be unsigned integers");
        const JsonValue* t = acc->Find("type");
        static constexpr const char* kTypes[] = {"", "SCALAR", "VEC2", "VEC3", "VEC4"};
        if (!t || !t->IsString() || components > 4 || t->string != kTypes[components])
            return Fail(name + ": expected type " + kTypes[components < 5 ? components : 0]);
        if (acc->Find("sparse")) return Fail(name + ": sparse accessors are not supported");
        if (count > kMaxIndices) return Fail(name + ": too many elements");
        const usize elementSize = size * components;
        bytes = nullptr;
        stride = elementSize;
        if (!acc->Find("bufferView")) return true; // all zeros
        usize viewIndex = 0, offset = 0;
        if (!Index(*acc, "bufferView", viewIndex, true) || !Index(*acc, "byteOffset", offset, false)) return false;
        if (viewIndex >= m_views.size()) return Fail(name + ".bufferView out of range");
        const View& view = m_views[viewIndex];
        if (view.stride) stride = view.stride;
        if (stride < elementSize) return Fail(name + ": byteStride is smaller than an element");
        if (offset % size != 0) return Fail(name + ": byteOffset is not aligned to the component size");
        if (count > 0) {
            if (offset > view.length) return Fail(name + " runs past the end of its bufferView");
            const usize available = view.length - offset;
            if (elementSize > available || (count - 1) > (available - elementSize) / stride)
                return Fail(name + " runs past the end of its bufferView");
        }
        bytes = m_buffers[view.buffer].data.data() + view.offset + offset;
        return true;
    }

    // ---- scene graph ---------------------------------------------------------
    bool Scene() {
        const JsonValue* scenes = Array(m_root, "scenes");
        const JsonValue* nodes = Array(m_root, "nodes");
        m_nodeState.assign(nodes ? nodes->items.size() : 0, 0);
        std::vector<usize> roots;
        if (scenes && !scenes->items.empty()) {
            usize sceneIndex = 0;
            if (!Index(m_root, "scene", sceneIndex, false)) return false;
            const JsonValue* scene = Element("scenes", sceneIndex);
            if (!scene) return false;
            if (const JsonValue* list = Array(*scene, "nodes"))
                for (const JsonValue& n : list->items) {
                    if (!n.IsNumber() || n.number < 0 || n.number != std::floor(n.number)) return Fail("scene node index invalid");
                    roots.push_back(usize(n.number));
                }
        } else if (nodes) {
            // No scenes: every node that is nobody's child is a root.
            std::vector<bool> child(nodes->items.size(), false);
            for (const JsonValue& n : nodes->items)
                if (const JsonValue* children = n.IsObject() ? Array(n, "children") : nullptr)
                    for (const JsonValue& c : children->items)
                        if (c.IsNumber() && c.number >= 0 && usize(c.number) < child.size()) child[usize(c.number)] = true;
            for (usize i = 0; i < child.size(); ++i)
                if (!child[i]) roots.push_back(i);
        } else if (const JsonValue* meshes = Array(m_root, "meshes")) {
            for (usize i = 0; i < meshes->items.size(); ++i) {
                if (m_sceneInfo) {
                    GltfNodeInfo info;
                    info.name = "Mesh " + std::to_string(i);
                    info.mesh = i32(i);
                    m_sceneInfo->nodes.push_back(std::move(info));
                } else if (!Mesh(i, Mat4::Identity())) {
                    return false;
                }
            }
            return true;
        }
        for (usize r : roots)
            if (!Node(r, Mat4::Identity(), -1)) return false;
        return true;
    }

    // Splits a column-major affine matrix into translation, rotation and scale
    // (shear is dropped). A mirroring matrix gets a negative X scale.
    static void Decompose(const Mat4& m, GltfNodeInfo& out) {
        out.translation = {m.m[12], m.m[13], m.m[14]};
        f32 s[3];
        for (int c = 0; c < 3; ++c) s[c] = std::sqrt(m.m[c * 4] * m.m[c * 4] + m.m[c * 4 + 1] * m.m[c * 4 + 1] + m.m[c * 4 + 2] * m.m[c * 4 + 2]);
        const f32 det = m.m[0] * (m.m[5] * m.m[10] - m.m[9] * m.m[6]) - m.m[4] * (m.m[1] * m.m[10] - m.m[9] * m.m[2]) +
                        m.m[8] * (m.m[1] * m.m[6] - m.m[5] * m.m[2]);
        if (det < 0.f) s[0] = -s[0];
        out.scale = {s[0], s[1], s[2]};
        f32 r[3][3]; // r[row][col]
        for (int c = 0; c < 3; ++c)
            for (int row = 0; row < 3; ++row) r[row][c] = s[c] != 0.f ? m.m[c * 4 + row] / s[c] : (row == c ? 1.f : 0.f);
        Quat q;
        const f32 trace = r[0][0] + r[1][1] + r[2][2];
        if (trace > 0.f) {
            const f32 k = std::sqrt(trace + 1.f) * 2.f;
            q = {(r[2][1] - r[1][2]) / k, (r[0][2] - r[2][0]) / k, (r[1][0] - r[0][1]) / k, 0.25f * k};
        } else if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
            const f32 k = std::sqrt(1.f + r[0][0] - r[1][1] - r[2][2]) * 2.f;
            q = {0.25f * k, (r[0][1] + r[1][0]) / k, (r[0][2] + r[2][0]) / k, (r[2][1] - r[1][2]) / k};
        } else if (r[1][1] > r[2][2]) {
            const f32 k = std::sqrt(1.f + r[1][1] - r[0][0] - r[2][2]) * 2.f;
            q = {(r[0][1] + r[1][0]) / k, 0.25f * k, (r[1][2] + r[2][1]) / k, (r[0][2] - r[2][0]) / k};
        } else {
            const f32 k = std::sqrt(1.f + r[2][2] - r[0][0] - r[1][1]) * 2.f;
            q = {(r[0][2] + r[2][0]) / k, (r[1][2] + r[2][1]) / k, 0.25f * k, (r[1][0] - r[0][1]) / k};
        }
        out.rotation = q.Normalized();
    }

    bool Node(usize index, const Mat4& parent, i32 parentInfo) {
        const JsonValue* node = Element("nodes", index);
        if (!node) return false;
        if (m_nodeState[index] == 1) return Fail("node hierarchy has a cycle (node " + std::to_string(index) + ")");
        if (m_nodeState[index] == 2) return Fail("node " + std::to_string(index) + " has more than one parent");
        m_nodeState[index] = 1;
        Mat4 local;
        GltfNodeInfo info;
        if (const JsonValue* matrix = Array(*node, "matrix")) {
            if (matrix->items.size() != 16) return Fail("node matrix must have 16 numbers");
            for (usize i = 0; i < 16; ++i) {
                if (!matrix->items[i].IsNumber()) return Fail("node matrix must have 16 numbers");
                local.m[i] = f32(matrix->items[i].number);
            }
            Decompose(local, info);
        } else {
            f32 t[3] = {0, 0, 0}, r[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
            if (!Floats(*node, "translation", t, 3) || !Floats(*node, "rotation", r, 4) || !Floats(*node, "scale", s, 3)) return false;
            info.translation = {t[0], t[1], t[2]};
            info.rotation = Quat{r[0], r[1], r[2], r[3]}.Normalized();
            info.scale = {s[0], s[1], s[2]};
            local = Mat4::FromTRS(info.translation, info.rotation, info.scale);
        }
        const Mat4 world = parent * local;
        i32 self = -1;
        if (m_sceneInfo) {
            if (const JsonValue* name = node->Find("name"); name && name->IsString()) info.name = name->string;
            if (info.name.empty()) info.name = "Node " + std::to_string(index);
            info.parent = parentInfo;
            if (node->Find("mesh")) {
                usize mesh = 0;
                if (!Index(*node, "mesh", mesh, true)) return false;
                if (!Element("meshes", mesh)) return false;
                info.mesh = i32(mesh);
            }
            self = i32(m_sceneInfo->nodes.size());
            m_sceneInfo->nodes.push_back(std::move(info));
        } else if (node->Find("mesh")) {
            usize mesh = 0;
            if (!Index(*node, "mesh", mesh, true) || !Mesh(mesh, world)) return false;
        }
        if (const JsonValue* children = Array(*node, "children"))
            for (const JsonValue& c : children->items) {
                if (!c.IsNumber() || c.number < 0 || c.number != std::floor(c.number)) return Fail("node child index invalid");
                if (!Node(usize(c.number), world, self)) return false;
            }
        m_nodeState[index] = 2;
        return true;
    }

    bool Floats(const JsonValue& obj, const char* key, f32* out, usize n) {
        const JsonValue* a = obj.Find(key);
        if (!a) return true;
        if (!a->IsArray() || a->items.size() != n) return Fail(std::string("node ") + key + " must have " + std::to_string(n) + " numbers");
        for (usize i = 0; i < n; ++i) {
            if (!a->items[i].IsNumber()) return Fail(std::string("node ") + key + " must be numbers");
            out[i] = f32(a->items[i].number);
        }
        return true;
    }

    bool Mesh(usize index, const Mat4& world) {
        const JsonValue* mesh = Element("meshes", index);
        if (!mesh) return false;
        const JsonValue* primitives = Array(*mesh, "primitives");
        if (!primitives) return Fail("meshes[" + std::to_string(index) + "] has no primitives");
        if (m_onlyPrimitive >= 0 && usize(m_onlyPrimitive) >= primitives->items.size())
            return Fail("meshes[" + std::to_string(index) + "] has no primitive " + std::to_string(m_onlyPrimitive));
        for (usize i = 0; i < primitives->items.size(); ++i) {
            const JsonValue& p = primitives->items[i];
            if (m_onlyPrimitive >= 0 && i != usize(m_onlyPrimitive)) continue;
            if (!p.IsObject()) return Fail("meshes[" + std::to_string(index) + "]: a primitive is not an object");
            if (!Primitive(p, world)) return false;
        }
        return true;
    }

    // Scene mode: which primitives of every mesh are triangles, and their materials.
    bool Meshes() {
        const JsonValue* materials = Array(m_root, "materials");
        const JsonValue* images = Array(m_root, "images");
        m_sceneInfo->materialCount = materials ? materials->items.size() : 0;
        m_sceneInfo->imageCount = images ? images->items.size() : 0;
        const JsonValue* meshes = Array(m_root, "meshes");
        if (!meshes) return true;
        m_sceneInfo->meshes.resize(meshes->items.size());
        for (usize m = 0; m < meshes->items.size(); ++m) {
            const JsonValue* mesh = Element("meshes", m);
            if (!mesh) return false;
            const JsonValue* primitives = Array(*mesh, "primitives");
            if (!primitives) return Fail("meshes[" + std::to_string(m) + "] has no primitives");
            for (usize i = 0; i < primitives->items.size(); ++i) {
                const JsonValue& p = primitives->items[i];
                if (!p.IsObject()) return Fail("meshes[" + std::to_string(m) + "]: a primitive is not an object");
                usize mode = 4, material = 0;
                if (p.Find("mode") && !Index(p, "mode", mode, true)) return false;
                if (mode < 4 || mode > 6) continue;
                GltfPrimitiveInfo info;
                info.index = i32(i);
                if (p.Find("material")) {
                    if (!Index(p, "material", material, true)) return false;
                    if (!materials || material >= materials->items.size()) return Fail("primitive material index out of range");
                    info.material = i32(material);
                }
                m_sceneInfo->meshes[m].primitives.push_back(info);
            }
        }
        return true;
    }

  public:
    bool Material(usize index, GltfMaterialInfo& out) {
        const JsonValue* material = Element("materials", index);
        if (!material) return false;
        m_name = "materials[" + std::to_string(index) + "]";
        m_haveSampler = false;
        if (const JsonValue* pbr = material->Find("pbrMetallicRoughness")) {
            if (!pbr->IsObject()) return Fail(m_name + ".pbrMetallicRoughness is not an object");
            f32 c[4] = {1, 1, 1, 1};
            if (!Factor(*pbr, "baseColorFactor", c, 4, 0.f, 1.f)) return false;
            out.baseColor = {c[0], c[1], c[2], c[3]};
            if (!Factor(*pbr, "metallicFactor", &out.metallic, 1, 0.f, 1.f) || !Factor(*pbr, "roughnessFactor", &out.roughness, 1, 0.f, 1.f))
                return false;
            if (!Texture(*pbr, "baseColorTexture", out.baseTexture, out) ||
                !Texture(*pbr, "metallicRoughnessTexture", out.metallicRoughnessTexture, out))
                return false;
        }
        if (!Texture(*material, "normalTexture", out.normalTexture, out) || !Texture(*material, "occlusionTexture", out.occlusionTexture, out) ||
            !Texture(*material, "emissiveTexture", out.emissiveTexture, out))
            return false;
        if (const JsonValue* t = material->Find("normalTexture"); t && t->IsObject() && !Factor(*t, "scale", &out.normalScale, 1, -1e6f, 1e6f))
            return false;
        if (const JsonValue* t = material->Find("occlusionTexture"); t && t->IsObject() && !Factor(*t, "strength", &out.occlusionStrength, 1, 0.f, 1.f))
            return false;
        f32 e[3] = {0, 0, 0}, strength = 1.f;
        if (!Factor(*material, "emissiveFactor", e, 3, 0.f, 1.f)) return false;
        if (const JsonValue* ext = material->Find("extensions"); ext && ext->IsObject())
            if (const JsonValue* s = ext->Find("KHR_materials_emissive_strength"); s && s->IsObject() && !Factor(*s, "emissiveStrength", &strength, 1, 0.f, 1e6f))
                return false;
        out.emissive = {e[0] * strength, e[1] * strength, e[2] * strength, 1.f};
        if (const JsonValue* mode = material->Find("alphaMode")) {
            if (!mode->IsString()) return Fail(m_name + ".alphaMode is not a string");
            if (mode->string == "OPAQUE") out.alphaMode = AlphaMode::Opaque;
            else if (mode->string == "MASK") out.alphaMode = AlphaMode::Mask;
            else if (mode->string == "BLEND") out.alphaMode = AlphaMode::Blend;
            else return Fail(m_name + ": unknown alphaMode '" + mode->string + "'");
        }
        if (!Factor(*material, "alphaCutoff", &out.alphaCutoff, 1, 0.f, 1e6f)) return false;
        if (const JsonValue* two = material->Find("doubleSided")) {
            if (two->type != JsonValue::Type::Bool) return Fail(m_name + ".doubleSided is not a boolean");
            out.doubleSided = two->boolean;
        }
        return true;
    }

  private:
    // Reads n numbers (one: a plain number; more: an array), each clamped to lo..hi.
    bool Factor(const JsonValue& obj, const char* key, f32* out, usize n, f32 lo, f32 hi) {
        const JsonValue* v = obj.Find(key);
        if (!v) return true;
        auto read = [&](const JsonValue& x, f32& o) {
            if (!x.IsNumber() || !std::isfinite(x.number)) return false;
            o = f32(std::fmin(std::fmax(x.number, f64(lo)), f64(hi)));
            return true;
        };
        if (n == 1) return read(*v, out[0]) || Fail(m_name + "." + key + " must be a number");
        if (!v->IsArray() || v->items.size() != n) return Fail(m_name + "." + key + " must have " + std::to_string(n) + " numbers");
        for (usize i = 0; i < n; ++i)
            if (!read(v->items[i], out[i])) return Fail(m_name + "." + key + " must be numbers");
        return true;
    }

    // A textureInfo: the texture's image (or the KHR_texture_basisu image) and its sampler.
    bool Texture(const JsonValue& obj, const char* key, GltfTextureRef& ref, GltfMaterialInfo& out) {
        const JsonValue* info = obj.Find(key);
        if (!info) return true;
        if (!info->IsObject()) return Fail(m_name + "." + key + " is not an object");
        usize textureIndex = 0, texCoord = 0, source = 0;
        if (!Index(*info, "index", textureIndex, true) || !Index(*info, "texCoord", texCoord, false)) return false;
        // KHR_texture_transform: offset, rotation, scale, and an optional texCoord override.
        if (const JsonValue* ext = info->Find("extensions"); ext && ext->IsObject())
            if (const JsonValue* t = ext->Find("KHR_texture_transform"); t) {
                if (!t->IsObject()) return Fail(m_name + "." + key + ": KHR_texture_transform is not an object");
                const std::string saved = m_name;
                m_name += std::string(".") + key + ".KHR_texture_transform";
                const bool ok = Factor(*t, "offset", ref.transform.offset, 2, -1e6f, 1e6f) &&
                                Factor(*t, "scale", ref.transform.scale, 2, -1e6f, 1e6f) &&
                                Factor(*t, "rotation", &ref.transform.rotation, 1, -1e6f, 1e6f) &&
                                (!t->Find("texCoord") || Index(*t, "texCoord", texCoord, true));
                m_name = saved;
                if (!ok) return false;
            }
        if (texCoord > 1) return true; // TEXCOORD_0 and TEXCOORD_1 only
        ref.transform.uvSet = u8(texCoord);
        const JsonValue* texture = Element("textures", textureIndex);
        if (!texture) return false;
        const JsonValue* holder = texture; // Basis images when the file has them (we transcode them)
        if (const JsonValue* ext = texture->Find("extensions"); ext && ext->IsObject())
            if (const JsonValue* basis = ext->Find("KHR_texture_basisu"); basis && basis->IsObject() && basis->Find("source")) holder = basis;
        if (!holder->Find("source")) return true; // an image format we cannot read
        if (!Index(*holder, "source", source, true)) return false;
        const JsonValue* image = Element("images", source);
        if (!image) return false;
        if (const JsonValue* uri = image->Find("uri"); uri && uri->IsString() && !uri->string.starts_with("data:")) {
            if (!PercentDecode(uri->string, ref.uri)) return Fail("images[" + std::to_string(source) + "]: invalid URI");
        } else {
            ref.image = i32(source);
        }
        if (!m_haveSampler && texture->Find("sampler")) {
            usize samplerIndex = 0;
            if (!Index(*texture, "sampler", samplerIndex, true)) return false;
            const JsonValue* sampler = Element("samplers", samplerIndex);
            if (!sampler) return false;
            usize mag = 9729, min = 9987, wrapS = 10497, wrapT = 10497;
            if (!Index(*sampler, "magFilter", mag, false) || !Index(*sampler, "minFilter", min, false) ||
                !Index(*sampler, "wrapS", wrapS, false) || !Index(*sampler, "wrapT", wrapT, false))
                return false;
            if (!sampler->Find("magFilter")) mag = 9729;
            if (!sampler->Find("minFilter")) min = 9987;
            if (!sampler->Find("wrapS")) wrapS = 10497;
            if (!sampler->Find("wrapT")) wrapT = 10497;
            auto wrap = [](usize w) { return w == 33071 ? TextureWrap::Clamp : w == 33648 ? TextureWrap::Mirror : TextureWrap::Repeat; };
            out.sampler.magFilter = mag == 9728 ? TextureFilter::Nearest : TextureFilter::Linear;
            // 9728 NEAREST, 9729 LINEAR, 9984..9987 {NEAREST,LINEAR}_MIPMAP_{NEAREST,LINEAR}
            out.sampler.minFilter = (min == 9728 || min == 9984 || min == 9986) ? TextureFilter::Nearest : TextureFilter::Linear;
            out.sampler.mipFilter = (min == 9984 || min == 9985) ? TextureFilter::Nearest : TextureFilter::Linear;
            out.sampler.wrapU = wrap(wrapS);
            out.sampler.wrapV = wrap(wrapT);
            m_haveSampler = true;
        }
        return true;
    }

  public:
    bool Image(usize index, std::string& out) {
        const JsonValue* image = Element("images", index);
        if (!image) return false;
        const std::string name = "images[" + std::to_string(index) + "]";
        if (const JsonValue* uri = image->Find("uri")) {
            if (!uri->IsString()) return Fail(name + ".uri is not a string");
            if (uri->string.starts_with("data:")) {
                const usize comma = uri->string.find(',');
                if (comma == std::string::npos || std::string_view(uri->string).substr(0, comma).find(";base64") == std::string_view::npos)
                    return Fail(name + ": only base64 data URIs are supported");
                if (!Base64(std::string_view(uri->string).substr(comma + 1), out)) return Fail(name + ": invalid base64");
                return true;
            }
            std::string path;
            if (!PercentDecode(uri->string, path)) return Fail(name + ": invalid URI");
            if (Result r = m_readFile(path, out); !r.IsOk()) return Fail(name + ": " + r.Message());
            return true;
        }
        usize viewIndex = 0;
        if (!Index(*image, "bufferView", viewIndex, true)) return false;
        if (viewIndex >= m_views.size()) return Fail(name + ".bufferView out of range");
        const View& view = m_views[viewIndex];
        out.assign(m_buffers[view.buffer].data, view.offset, view.length);
        return true;
    }

  private:

    bool Primitive(const JsonValue& prim, const Mat4& world) {
        usize mode = 4; // triangles when absent
        if (prim.Find("mode") && !Index(prim, "mode", mode, true)) return false;
        if (mode < 4) return true; // points and lines: nothing to render as triangles
        if (mode > 6) return Fail("invalid primitive mode");
        const JsonValue* attributes = prim.Find("attributes");
        if (!attributes || !attributes->IsObject()) return Fail("primitive has no attributes");
        if (!attributes->Find("POSITION")) return Fail("primitive has no POSITION");
        usize positionAccessor = 0, count = 0;
        if (!Index(*attributes, "POSITION", positionAccessor, true)) return false;
        std::vector<f32> positions, normals, uvs, uvs1, tangents;
        if (!ReadFloats(positionAccessor, 3, positions, count)) return false;
        const usize vertexCount = count;
        const bool hasNormals = attributes->Find("NORMAL") != nullptr;
        if (hasNormals) {
            usize a = 0;
            if (!Index(*attributes, "NORMAL", a, true) || !ReadFloats(a, 3, normals, count)) return false;
            if (count != vertexCount) return Fail("NORMAL count differs from POSITION");
        }
        if (attributes->Find("TEXCOORD_0")) {
            usize a = 0;
            if (!Index(*attributes, "TEXCOORD_0", a, true) || !ReadFloats(a, 2, uvs, count)) return false;
            if (count != vertexCount) return Fail("TEXCOORD_0 count differs from POSITION");
        }
        if (attributes->Find("TEXCOORD_1")) {
            usize a = 0;
            if (!Index(*attributes, "TEXCOORD_1", a, true) || !ReadFloats(a, 2, uvs1, count)) return false;
            if (count != vertexCount) return Fail("TEXCOORD_1 count differs from POSITION");
        }
        // Without a second set, TEXCOORD_1 is a copy of TEXCOORD_0.
        const std::vector<f32>& second = uvs1.empty() ? uvs : uvs1;
        if (attributes->Find("TANGENT") && hasNormals) {
            usize a = 0;
            if (!Index(*attributes, "TANGENT", a, true) || !ReadFloats(a, 4, tangents, count)) return false;
            if (count != vertexCount) return Fail("TANGENT count differs from POSITION");
        }
        std::vector<u32> indices;
        if (prim.Find("indices")) {
            usize a = 0;
            if (!Index(prim, "indices", a, true) || !ReadIndices(a, indices)) return false;
            for (u32 i : indices)
                if (i >= vertexCount) return Fail("index out of range");
        } else {
            indices.resize(vertexCount);
            for (usize i = 0; i < vertexCount; ++i) indices[i] = u32(i);
        }
        // Triangle list, counter-clockwise.
        std::vector<u32> tris;
        if (mode == 4) {
            tris = std::move(indices);
            tris.resize(tris.size() / 3 * 3);
        } else if (indices.size() >= 3) {
            for (usize i = 2; i < indices.size(); ++i) {
                if (mode == 5) { // strip: every other triangle is flipped
                    if (i % 2 == 0) tris.insert(tris.end(), {indices[i - 2], indices[i - 1], indices[i]});
                    else tris.insert(tris.end(), {indices[i - 1], indices[i - 2], indices[i]});
                } else { // fan
                    tris.insert(tris.end(), {indices[0], indices[i - 1], indices[i]});
                }
            }
        }

        // Positions to world space; normals by the cofactor matrix (inverse transpose up to scale).
        const f32* m = world.m;
        const f32 a00 = m[0], a10 = m[1], a20 = m[2], a01 = m[4], a11 = m[5], a21 = m[6], a02 = m[8], a12 = m[9], a22 = m[10];
        const f32 c[9] = {a11 * a22 - a12 * a21, a12 * a20 - a10 * a22, a10 * a21 - a11 * a20,
                          a02 * a21 - a01 * a22, a00 * a22 - a02 * a20, a01 * a20 - a00 * a21,
                          a01 * a12 - a02 * a11, a02 * a10 - a00 * a12, a00 * a11 - a01 * a10};
        const f32 det = a00 * c[0] + a01 * c[1] + a02 * c[2];
        const bool mirrored = det < 0.f;
        auto transformPoint = [&](const f32* p, f32* o) {
            for (int r = 0; r < 3; ++r) o[r] = m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r];
        };
        auto normalize = [](f32* n) {
            const f32 len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (len > 1e-20f) for (int k = 0; k < 3; ++k) n[k] /= len;
            else n[0] = 0, n[1] = 1, n[2] = 0;
        };
        auto transformNormal = [&](const f32* n, f32* o) {
            // Row r of the cofactor matrix: c[r*3 + k] is the cofactor of a_rk.
            for (int r = 0; r < 3; ++r) o[r] = c[r * 3 + 0] * n[0] + c[r * 3 + 1] * n[1] + c[r * 3 + 2] * n[2];
            if (mirrored) for (int k = 0; k < 3; ++k) o[k] = -o[k];
            normalize(o);
        };
        if (mirrored)
            for (usize i = 0; i + 2 < tris.size(); i += 3) std::swap(tris[i + 1], tris[i + 2]);

        const usize base = m_out.vertices.size();
        const usize firstIndex = m_out.indices.size();
        // Tangents from the file (when the transform does not mirror), else computed.
        const bool fileTangents = !tangents.empty() && !mirrored;
        if (hasNormals) {
            if (base + vertexCount > kMaxVertices || m_out.indices.size() + tris.size() > kMaxIndices) return Fail("mesh too large");
            for (usize v = 0; v < vertexCount; ++v) {
                MeshVertex out{};
                transformPoint(&positions[v * 3], out.position);
                transformNormal(&normals[v * 3], out.normal);
                if (!uvs.empty()) out.uv[0] = uvs[v * 2], out.uv[1] = uvs[v * 2 + 1];
                if (!second.empty()) out.uv1[0] = second[v * 2], out.uv1[1] = second[v * 2 + 1];
                if (fileTangents) {
                    const f32* t = &tangents[v * 4];
                    for (int r = 0; r < 3; ++r) out.tangent[r] = m[r] * t[0] + m[4 + r] * t[1] + m[8 + r] * t[2];
                    normalize(out.tangent);
                    out.tangent[3] = t[3] < 0.f ? -1.f : 1.f;
                }
                m_out.vertices.push_back(out);
            }
            for (u32 i : tris) m_out.indices.push_back(u32(base + i));
        } else {
            // Flat normals: each triangle gets its own three vertices.
            if (base + tris.size() > kMaxVertices || m_out.indices.size() + tris.size() > kMaxIndices) return Fail("mesh too large");
            for (usize t = 0; t + 2 < tris.size(); t += 3) {
                MeshVertex corner[3]{};
                for (int k = 0; k < 3; ++k) {
                    const u32 v = tris[t + usize(k)];
                    transformPoint(&positions[usize(v) * 3], corner[k].position);
                    if (!uvs.empty()) corner[k].uv[0] = uvs[usize(v) * 2], corner[k].uv[1] = uvs[usize(v) * 2 + 1];
                    if (!second.empty()) corner[k].uv1[0] = second[usize(v) * 2], corner[k].uv1[1] = second[usize(v) * 2 + 1];
                }
                const f32* p0 = corner[0].position;
                const f32* p1 = corner[1].position;
                const f32* p2 = corner[2].position;
                const f32 e1[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
                const f32 e2[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
                f32 n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
                normalize(n);
                for (int k = 0; k < 3; ++k) {
                    std::memcpy(corner[k].normal, n, sizeof(n));
                    m_out.indices.push_back(u32(m_out.vertices.size()));
                    m_out.vertices.push_back(corner[k]);
                }
            }
        }
        if (!fileTangents || !hasNormals) m_out.ComputeTangents(firstIndex);
        return true;
    }

    const GltfFileReader& m_readFile;
    MeshAsset& m_out;
    i32 m_onlyMesh = -1;
    i32 m_onlyPrimitive = -1;
    GltfSceneInfo* m_sceneInfo = nullptr;
    std::string m_name;         // the material being read, for messages
    bool m_haveSampler = false; // the material's sampler is set
    JsonValue m_root;
    std::vector<Buffer> m_buffers;
    std::vector<View> m_views;
    std::vector<u8> m_nodeState; // 0 unvisited, 1 on the current path, 2 done
};

} // namespace

Result ParseGltfScene(std::string_view data, const GltfFileReader& readFile, GltfSceneInfo& out, std::string& error) {
    out = {};
    MeshAsset unused;
    Importer importer(readFile, unused, -1, &out);
    if (!importer.Run(data)) {
        out = {};
        error = std::move(importer.error);
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    return Result::Ok();
}

Result ParseGltfMaterial(std::string_view data, const GltfFileReader& readFile, i32 material, GltfMaterialInfo& out, std::string& error) {
    out = {};
    MeshAsset unused;
    Importer importer(readFile, unused, -1, nullptr);
    if (material < 0 || !importer.Open(data) || !importer.Material(usize(material), out)) {
        out = {};
        error = importer.error.empty() ? std::string("glTF: invalid material index") : std::move(importer.error);
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    return Result::Ok();
}

Result ParseGltfImage(std::string_view data, const GltfFileReader& readFile, i32 image, std::string& out, std::string& error) {
    out.clear();
    MeshAsset unused;
    Importer importer(readFile, unused, -1, nullptr);
    if (image < 0 || !importer.Open(data) || !importer.Image(usize(image), out)) {
        out.clear();
        error = importer.error.empty() ? std::string("glTF: invalid image index") : std::move(importer.error);
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    return Result::Ok();
}

Result ParseGltf(std::string_view data, const GltfFileReader& readFile, MeshAsset& out, std::string& error, i32 mesh, i32 primitive) {
    out = {};
    Importer importer(readFile, out, mesh, nullptr, mesh >= 0 ? primitive : -1);
    if (!importer.Run(data)) {
        out = {};
        error = std::move(importer.error);
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    return Result::Ok();
}

} // namespace wasp
