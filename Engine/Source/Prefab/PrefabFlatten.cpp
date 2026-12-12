// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "PrefabFlatten.h"

#include "Serialization/TextValue.h"

#include <Wasp3D/Core/Log.h>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace wasp {
namespace {

constexpr usize kMaxNesting = 32;

bool EndsWithNoCase(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    for (usize i = 0; i < suffix.size(); ++i) {
        char c = s[s.size() - suffix.size() + i];
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (c != suffix[i]) return false;
    }
    return true;
}

bool IsReference(const std::string& text) { return text.size() > 1 && text[0] == '@'; }

PrefabValue FromDoc(const DocValue& v) { return {v.name, v.text, IsReference(v.text)}; }

void SetValue(std::vector<PrefabValue>& list, PrefabValue value) {
    for (PrefabValue& existing : list)
        if (existing.name == value.name) {
            existing = std::move(value);
            return;
        }
    list.push_back(std::move(value));
}

std::string Join(const std::string& id, const std::string& rest) { return rest.empty() ? id : id + "/" + rest; }

// ---- prefab files -----------------------------------------------------------

class Flattener {
public:
    Flattener(PrefabSource& source, PrefabAsset& out) : m_source(source), m_out(out) {}
    std::string error;

    bool Run(const SceneDocument& doc) {
        if (doc.roots.size() != 1) return Fail(0, "a prefab has exactly one root object (found " + std::to_string(doc.roots.size()) + ")");
        if (!Object(doc.roots.front(), -1)) return false;
        // File references ("@<id>") become node paths.
        for (PrefabNode& node : m_out.nodes) {
            auto fix = [&](PrefabValue& v) {
                if (!v.fileReference) return true;
                v.fileReference = false;
                const auto it = m_ids.find(v.text.substr(1));
                if (it == m_ids.end()) return Fail(0, "'" + v.name + "' references id " + v.text.substr(1) + ", which no object has");
                v.text = "@" + it->second;
                return true;
            };
            for (PrefabValue& v : node.fields)
                if (!fix(v)) return false;
            for (PrefabBehavior& b : node.behaviors)
                for (PrefabValue& v : b.properties)
                    if (!fix(v)) return false;
        }
        return true;
    }

private:
    bool Fail(int line, std::string message) {
        if (error.empty()) error = (line > 0 ? "prefab line " + std::to_string(line) + ": " : std::string()) + message;
        return false;
    }

    bool DeclareId(u32 id, const std::string& path, int line) {
        if (!m_ids.emplace(std::to_string(id), path).second) return Fail(line, "id " + std::to_string(id) + " is used twice");
        return true;
    }

    bool Object(const DocObject& object, i32 parent) {
        if (object.id == 0) return Fail(object.line, "every object and instance in a prefab needs an 'id'");
        const std::string path = std::to_string(object.id);
        if (!DeclareId(object.id, path, object.line)) return false;
        if (object.IsInstance()) return Instance(object, parent, path);

        PrefabNode node;
        node.path = path;
        node.type = object.type;
        node.parent = parent;
        for (const DocValue& v : object.fields) SetValue(node.fields, FromDoc(v));
        for (const DocBehavior& b : object.behaviors) {
            PrefabBehavior behavior{b.name, {}};
            for (const DocValue& v : b.values) SetValue(behavior.properties, FromDoc(v));
            node.behaviors.push_back(std::move(behavior));
        }
        const i32 self = i32(m_out.nodes.size());
        m_out.nodes.push_back(std::move(node));
        for (const DocObject& child : object.children)
            if (!Object(child, self)) return false;
        return true;
    }

    bool Instance(const DocObject& block, i32 parent, const std::string& id) {
        PrefabAsset nested;
        std::string nestedPath;
        if (!LoadNested(block.prefab, block.line, nested, nestedPath)) return false;
        const std::string rootPath = nested.Root().path;
        InstanceResult result;
        ApplyInstance(block, nested, [&](const std::string& p) { return p == rootPath ? id : Join(id, p); }, result);
        // Overrides that no longer match the nested prefab (it changed) are skipped, not fatal.
        for (const std::string& w : result.warnings) WASP_LOG_WARNING("prefab line %d: %s", block.line, w.c_str());
        const i32 base = i32(m_out.nodes.size());
        for (usize i = 0; i < result.nodes.size(); ++i) {
            PrefabNode node = std::move(result.nodes[i]);
            node.parent = node.parent < 0 ? parent : node.parent + base;
            if (i == 0) node.nestedPrefab = nestedPath;
            m_out.nodes.push_back(std::move(node));
        }
        for (const auto& [fileId, path] : result.ids)
            if (fileId != block.id && !DeclareId(fileId, path, block.line)) return false; // the block's own id is declared already
        for (const auto& [target, child] : result.added) {
            const i32 at = m_out.Find(target);
            if (at < 0) return Fail(child->line, "added object's parent is not part of the prefab");
            if (!Object(*child, at)) return false;
        }
        return true;
    }

    bool LoadNested(const std::string& path, int line, PrefabAsset& nested, std::string& normalized) {
        if (m_source.stack.size() >= kMaxNesting) return Fail(line, "prefabs nested too deeply (limit " + std::to_string(kMaxNesting) + ")");
        std::string bytes;
        if (Result r = m_source.read(path, bytes, normalized); !r.IsOk())
            return Fail(line, "nested prefab '" + path + "': " + r.Message());
        if (std::find(m_source.stack.begin(), m_source.stack.end(), normalized) != m_source.stack.end())
            return Fail(line, "prefab '" + normalized + "' contains itself");
        std::string nestedError;
        if (!BuildPrefabAsset(normalized, bytes, m_source, nested, nestedError).IsOk())
            return Fail(line, "nested prefab '" + normalized + "': " + nestedError);
        return true;
    }

    PrefabSource& m_source;
    PrefabAsset& m_out;
    std::unordered_map<std::string, std::string> m_ids; // file id -> node path
};

// ---- glTF files -------------------------------------------------------------

std::string Number(f32 v) {
    std::string s;
    text::AppendNumber(s, v);
    return s;
}

Result BuildGltfPrefab(std::string_view path, std::string_view bytes, PrefabSource& source, PrefabAsset& out, std::string& error) {
    GltfSceneInfo scene;
    WASP_TRY(ParseGltfScene(bytes, source.gltfReader(path), scene, error));
    // Root: an EmptyObject named after the file; glTF node i becomes path i + 2.
    std::string_view stem = path.substr(path.rfind('/') == std::string_view::npos ? 0 : path.rfind('/') + 1);
    stem = stem.substr(0, stem.rfind('.'));
    PrefabNode root;
    root.path = "1";
    root.type = "EmptyObject";
    std::string name;
    text::AppendString(name, stem);
    root.fields.push_back({"name", name, false});
    out.nodes.push_back(std::move(root));
    auto quoted = [](const std::string& value) {
        std::string text;
        text::AppendString(text, value);
        return text;
    };
    const std::string file(path);
    // A mesh node with several triangle primitives: the node shows the first one
    // and a child MeshObject each of the others, so every part has its material.
    // Their paths follow the node paths.
    usize nextPath = scene.nodes.size() + 2;
    std::vector<PrefabNode> extra;
    for (usize i = 0; i < scene.nodes.size(); ++i) {
        const GltfNodeInfo& n = scene.nodes[i];
        const std::vector<GltfPrimitiveInfo>* primitives =
            n.mesh >= 0 && usize(n.mesh) < scene.meshes.size() ? &scene.meshes[usize(n.mesh)].primitives : nullptr;
        const bool hasGeometry = primitives && !primitives->empty();
        PrefabNode node;
        node.path = std::to_string(i + 2);
        node.type = hasGeometry ? "MeshObject" : "EmptyObject";
        node.parent = n.parent < 0 ? 0 : n.parent + 1;
        node.fields.push_back({"name", quoted(n.name), false});
        node.fields.push_back({"position", Number(n.translation.x) + " " + Number(n.translation.y) + " " + Number(n.translation.z), false});
        node.fields.push_back({"rotation", Number(n.rotation.x) + " " + Number(n.rotation.y) + " " + Number(n.rotation.z) + " " + Number(n.rotation.w), false});
        node.fields.push_back({"scale", Number(n.scale.x) + " " + Number(n.scale.y) + " " + Number(n.scale.z), false});
        if (hasGeometry) {
            const std::string mesh = file + "#mesh=" + std::to_string(n.mesh);
            auto material = [&](PrefabNode& target, const GltfPrimitiveInfo& p) {
                if (p.material >= 0) target.fields.push_back({"material", quoted(file + "#material=" + std::to_string(p.material)), false});
            };
            if (primitives->size() == 1) {
                node.fields.push_back({"mesh", quoted(mesh), false});
                material(node, primitives->front());
            } else {
                node.fields.push_back({"mesh", quoted(mesh + "&primitive=" + std::to_string(primitives->front().index)), false});
                material(node, primitives->front());
                for (usize k = 1; k < primitives->size(); ++k) {
                    const GltfPrimitiveInfo& p = (*primitives)[k];
                    PrefabNode part;
                    part.path = std::to_string(nextPath++);
                    part.type = "MeshObject";
                    part.parent = i32(i + 1);
                    part.fields.push_back({"name", quoted(n.name + " part " + std::to_string(p.index)), false});
                    part.fields.push_back({"mesh", quoted(mesh + "&primitive=" + std::to_string(p.index)), false});
                    material(part, p);
                    extra.push_back(std::move(part));
                }
            }
        }
        out.nodes.push_back(std::move(node));
    }
    for (PrefabNode& part : extra) out.nodes.push_back(std::move(part));
    return Result::Ok();
}

} // namespace

void ApplyInstance(const DocObject& block, const PrefabAsset& base, const std::function<std::string(const std::string&)>& map,
                   InstanceResult& out) {
    out = {};
    std::vector<PrefabNode> nodes = base.nodes;
    // Paths and references inside the base are mapped.
    for (PrefabNode& node : nodes) {
        node.path = map(node.path);
        auto mapRef = [&](PrefabValue& v) {
            if (IsReference(v.text)) v.text = "@" + map(v.text.substr(1));
        };
        for (PrefabValue& v : node.fields) mapRef(v);
        for (PrefabBehavior& b : node.behaviors)
            for (PrefabValue& v : b.properties) mapRef(v);
    }
    std::vector<bool> removed(nodes.size(), false);

    for (const DocOverride& o : block.overrides) {
        const i32 index = o.path.empty() ? 0 : base.Find(o.path);
        if (index < 0) {
            out.warnings.push_back("override " + o.path + ": the prefab has no such object (it was removed); skipped");
            continue;
        }
        PrefabNode& node = nodes[usize(index)];
        if (o.id != 0) out.ids.emplace_back(o.id, node.path);
        for (const DocValue& v : o.fields) SetValue(node.fields, FromDoc(v));
        for (const DocBehaviorOverride& b : o.behaviorOverrides) {
            if (b.index >= node.behaviors.size()) {
                out.warnings.push_back("behavior-override " + std::to_string(b.index) + " on '" + node.path + "': no such behavior; skipped");
                continue;
            }
            for (const DocValue& v : b.values) SetValue(node.behaviors[b.index].properties, FromDoc(v));
        }
        std::vector<u32> drop = o.removedBehaviors;
        std::sort(drop.rbegin(), drop.rend());
        drop.erase(std::unique(drop.begin(), drop.end()), drop.end());
        for (u32 i : drop)
            if (i < node.behaviors.size()) node.behaviors.erase(node.behaviors.begin() + i);
        for (const DocBehavior& b : o.addedBehaviors) {
            PrefabBehavior behavior{b.name, {}};
            for (const DocValue& v : b.values) SetValue(behavior.properties, FromDoc(v));
            node.behaviors.push_back(std::move(behavior));
        }
        for (const DocObject& child : o.children) out.added.emplace_back(node.path, &child);
    }
    if (block.id != 0) out.ids.emplace_back(block.id, nodes.front().path);
    for (const DocRemoved& r : block.removed) {
        const i32 index = base.Find(r.path);
        if (index < 0) continue; // already gone from the prefab
        if (index == 0) {
            out.warnings.push_back("remove: the root of an instance cannot be removed; skipped");
            continue;
        }
        removed[usize(index)] = true;
    }
    // A removed node takes its descendants (parents come first).
    for (usize i = 1; i < nodes.size(); ++i)
        if (nodes[i].parent >= 0 && removed[usize(nodes[i].parent)]) removed[i] = true;
    std::vector<i32> remap(nodes.size(), -1);
    for (usize i = 0; i < nodes.size(); ++i) {
        if (removed[i]) continue;
        remap[i] = i32(out.nodes.size());
        PrefabNode node = std::move(nodes[i]);
        if (node.parent >= 0) node.parent = remap[usize(node.parent)];
        out.nodes.push_back(std::move(node));
        out.basePaths.push_back(base.nodes[i].path);
    }
    // Objects added under removed nodes go with them.
    std::unordered_set<std::string> alive;
    for (const PrefabNode& n : out.nodes) alive.insert(n.path);
    std::erase_if(out.added, [&](const auto& a) { return !alive.count(a.first); });
    std::erase_if(out.ids, [&](const auto& id) { return !alive.count(id.second); });
}

Result BuildPrefabAsset(std::string_view path, std::string_view bytes, PrefabSource& source, PrefabAsset& out, std::string& error) {
    out = {};
    if (EndsWithNoCase(path, ".gltf") || EndsWithNoCase(path, ".glb")) return BuildGltfPrefab(path, bytes, source, out, error);
    if (!EndsWithNoCase(path, ".wprefab")) {
        error = "'" + std::string(path) + "' is not a prefab (.wprefab, .gltf, .glb)";
        return {ErrorCode::NotSupported, error.c_str()};
    }
    SceneDocument doc;
    if (Result r = ParseSceneDocument(bytes, doc, error); !r.IsOk()) return r;
    source.stack.emplace_back(path);
    Flattener flattener(source, out);
    const bool ok = flattener.Run(doc);
    source.stack.pop_back();
    if (!ok) {
        out = {};
        error = std::move(flattener.error);
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    return Result::Ok();
}

} // namespace wasp
