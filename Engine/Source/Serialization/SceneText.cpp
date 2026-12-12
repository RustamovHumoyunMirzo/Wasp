// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// Scene text format: see <Wasp3D/Serialization/SceneText.h>, ADR 0011 and, for
// prefab instances, ADR 0019. Everything goes through reflection (TypeInfo
// fields, BehaviorInfo properties); there is no per-type code.
#include <Wasp3D/Serialization/SceneText.h>

#include <Wasp3D/Serialization/SceneBinary.h>

#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Resources/ResourceManager.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>
#include <Wasp3D/TBA/BehaviorRegistry.h>

#include "Platform/FileSystem.h"
#include "Prefab/PrefabFlatten.h"
#include "Prefab/PrefabLive.h"
#include "SceneDocument.h"
#include "SceneTextInternal.h"
#include "SerializationCommon.h"
#include "TextValue.h"

#include <algorithm>
#include <cstdlib>
#include <unordered_map>
#include <unordered_set>

namespace wasp {
namespace {

using serialization::IsSerializable;

thread_local std::string t_loadError;

bool IsDigits(std::string_view s) { return !s.empty() && s.find_first_not_of("0123456789") == std::string_view::npos; }

// ---- loading --------------------------------------------------------------

class Builder {
public:
    Builder(Scene& scene, ObjectId parent) : m_scene(scene), m_parent(parent) {}

    Result Load(std::string_view text, std::vector<ObjectId>* outRoots) {
        SceneDocument doc;
        if (Result r = ParseSceneDocument(text, doc, t_loadError); !r.IsOk()) return r;
        bool ok = true;
        for (const DocObject& root : doc.roots)
            if (!(ok = Entry(root, m_parent, true))) break;
        if (ok) ok = ResolveFileReferences();
        if (!ok) {
            for (ObjectId root : m_roots) m_scene.Destroy(root); // all or nothing
            return {m_code, t_loadError.c_str()};
        }
        if (outRoots) *outRoots = m_roots;
        return Result::Ok();
    }

private:
    bool Fail(int line, ErrorCode code, const std::string& message) {
        t_loadError = (line > 0 ? "scene text line " + std::to_string(line) + ": " : std::string("scene text: ")) + message;
        m_code = code;
        return false;
    }

    bool DeclareId(u32 fileId, ObjectId object, int line) {
        if (!m_ids.emplace(fileId, object).second) return Fail(line, ErrorCode::AlreadyExists, "id " + std::to_string(fileId) + " is used twice");
        return true;
    }

    bool Entry(const DocObject& object, ObjectId parent, bool top) {
        return object.IsInstance() ? Instance(object, parent, top) : Plain(object, parent, top);
    }

    bool Apply(prefab::CreateContext& ctx, ObjectId object, i64 behavior, const DocValue& v) {
        ctx.error.clear();
        ctx.line = v.line;
        const PrefabValue value{v.name, v.text, v.text.size() > 1 && v.text[0] == '@'};
        if (!prefab::ApplyValue(ctx, object, behavior, value)) return Fail(v.line, ErrorCode::TypeMismatch, ctx.error);
        return true;
    }

    bool Plain(const DocObject& object, ObjectId parent, bool top) {
        const TypeInfo* type = m_scene.GetEngine().Types().Find(object.type);
        if (!type) return Fail(object.line, ErrorCode::NotFound, "unknown object type '" + object.type + "'");
        ObjectId id;
        if (Result r = m_scene.Create(*type, "", parent, id); !r.IsOk())
            return Fail(object.line, r.Code(), "cannot create '" + object.type + "': " + r.Message());
        if (top) m_roots.push_back(id);
        if (object.id != 0 && !DeclareId(object.id, id, object.line)) return false;
        prefab::CreateContext ctx(m_scene);
        ctx.fileRefs = &m_fileRefs;
        for (const DocValue& v : object.fields)
            if (!Apply(ctx, id, -1, v)) return false;
        for (const DocBehavior& b : object.behaviors) {
            const BehaviorInfo* info = m_scene.GetEngine().Behaviors().Find(b.name);
            if (!info) return Fail(b.line, ErrorCode::NotFound, "unknown behavior '" + b.name + "' (is its language plugin loaded?)");
            if (Result r = m_scene.AddBehavior(id, *info); !r.IsOk())
                return Fail(b.line, r.Code(), "cannot add behavior '" + b.name + "': " + r.Message());
            const i64 index = i64(m_scene.BehaviorCount(id)) - 1;
            for (const DocValue& v : b.values)
                if (!Apply(ctx, id, index, v)) return false;
        }
        for (const DocObject& child : object.children)
            if (!Entry(child, id, false)) return false;
        return true;
    }

    bool Instance(const DocObject& block, ObjectId parent, bool top) {
        ResourceManager& resources = m_scene.GetEngine().Resources();
        PrefabHandle handle;
        if (Result r = resources.Load(block.prefab, handle); !r.IsOk())
            return Fail(block.line, r.Code(), "prefab '" + block.prefab + "': " + r.Message());
        std::shared_ptr<const PrefabAsset> asset = resources.GetShared(handle);
        InstanceResult result;
        ApplyInstance(block, *asset, [](const std::string& p) { return p; }, result);
        for (const std::string& w : result.warnings) WASP_LOG_WARNING("scene text line %d: %s", block.line, w.c_str());
        // Values of the block that are not references, or reference other objects of the file.
        prefab::CreateContext ctx(m_scene);
        ctx.fileRefs = &m_fileRefs;
        ctx.line = block.line;
        ObjectId root;
        if (!prefab::CreateNodes(ctx, result.nodes, parent, root))
            return Fail(block.line, ErrorCode::TypeMismatch, "instance of '" + block.prefab + "': " + ctx.error);
        if (top) m_roots.push_back(root);
        std::string normalized;
        ResourceManager::NormalizePath(block.prefab, normalized);
        m_scene.SetPrefabInstance(root, {normalized, handle.index, handle.generation, asset, resources.Revision(handle)});
        for (const auto& [fileId, path] : result.ids)
            if (!DeclareId(fileId, ctx.objects[path], block.line)) return false;
        for (const auto& [path, child] : result.added)
            if (!Entry(*child, ctx.objects[path], false)) return false;
        return true;
    }

    bool ResolveFileReferences() {
        for (const prefab::FileReference& ref : m_fileRefs) {
            auto it = m_ids.find(ref.fileId);
            if (it == m_ids.end()) return Fail(ref.line, ErrorCode::NotFound, "no object has id " + std::to_string(ref.fileId));
            const Value value = Value::Of(it->second);
            const Result r = ref.behavior >= 0 ? m_scene.SetBehaviorProperty(ref.object, u32(ref.behavior), ref.field->name, value)
                                               : m_scene.SetField(ref.object, *ref.field, value);
            if (!r.IsOk()) return Fail(ref.line, r.Code(), "cannot set " + ref.field->name + ": " + r.Message());
        }
        return true;
    }

    Scene& m_scene;
    ObjectId m_parent;
    std::vector<ObjectId> m_roots;
    std::unordered_map<u32, ObjectId> m_ids;
    std::vector<prefab::FileReference> m_fileRefs;
    ErrorCode m_code = ErrorCode::InvalidArgument;
};

// ---- saving ---------------------------------------------------------------

class Writer {
public:
    Writer(const Scene& scene, const TextWriteOptions& options, TextWriteReport* report)
        : m_scene(scene), m_options(options), m_report(report) {}

    Result Write(std::string& out) {
        m_collect = true;
        std::string scratch;
        m_out = &scratch;
        Emit();
        if (!m_error.empty()) return {ErrorCode::NotFound, m_error.c_str()};
        AssignIds();
        m_collect = false;
        if (m_report) *m_report = {};
        std::string body;
        m_out = &body;
        Emit();
        out = Prefab() ? "# Wasp prefab, scene text format (Docs/Architecture/Prefabs.md)\n"
                       : "# Wasp scene, text format (Docs/Decisions/0011-scene-text-format.md)\n";
        out += "wasp-scene " + std::to_string(Prefab() || m_hasInstances ? 2 : 1) + "\n";
        out += body;
        return Result::Ok();
    }

private:
    bool Prefab() const { return m_options.prefabRoot.IsValid(); }
    const ObjectRecord* Rec(ObjectId id) const { return m_scene.Record(id); }

    void Emit() {
        m_hasInstances = false;
        if (Prefab()) {
            Entry(m_options.prefabRoot, 0);
            return;
        }
        for (ObjectId root = m_scene.FirstRoot(); root.IsValid(); root = Rec(root)->nextSibling) Entry(root, 0);
    }

    // ---- ids and references ----

    void NeedId(ObjectId id) {
        if (Prefab() && m_needSet.insert(id).second) m_need.push_back(id);
    }

    void Reference(ObjectId target) {
        if (target.IsValid() && m_referencedSet.insert(target).second) m_referenced.push_back(target);
    }

    u32 IdOf(ObjectId id) const {
        auto it = m_ids.find(id);
        return it == m_ids.end() ? 0 : it->second;
    }

    void AssignIds() {
        u32 next = 1;
        if (Prefab() && m_options.applying) {
            // Objects of the prefab keep their ids.
            for (ObjectId id : m_need) {
                const ObjectRecord* rec = Rec(id);
                if (rec->prefabInstance != m_options.prefabRoot || !IsDigits(rec->prefabNode) || rec->prefabNode.size() > 9) continue;
                const u32 value = u32(std::strtoul(rec->prefabNode.c_str(), nullptr, 10));
                if (value == 0 || std::any_of(m_ids.begin(), m_ids.end(), [&](const auto& p) { return p.second == value; })) continue;
                m_ids.emplace(id, value);
                next = std::max(next, value + 1);
            }
        }
        for (ObjectId id : m_need)
            if (!m_ids.count(id)) m_ids.emplace(id, next++);
        for (ObjectId id : m_referenced)
            if (m_addressable.count(id) && !m_ids.count(id)) m_ids.emplace(id, next++);
    }

    // ---- output ----

    void Indent(int depth) { m_out->append(usize(depth) * 4, ' '); }
    void Line(int depth, const std::string& text) {
        Indent(depth);
        *m_out += text;
        *m_out += '\n';
    }

    void ValueLine(int depth, const FieldInfo& field, const Value& value) {
        Indent(depth);
        *m_out += field.name;
        *m_out += ' ';
        if (value.Type() == ValueType::Object) {
            ObjectId target;
            value.Get(target);
            if (m_collect) Reference(target);
            if (const u32 id = target.IsValid() ? IdOf(target) : 0) {
                *m_out += '@' + std::to_string(id);
            } else {
                if (target.IsValid() && !m_collect)
                    WASP_LOG_WARNING("scene save: field '%s' references an object that is not saved with it; saved as none", field.name.c_str());
                *m_out += "none";
            }
        } else {
            text::AppendValue(*m_out, value);
        }
        *m_out += '\n';
    }

    void AllFields(ObjectId id, int depth) {
        const ObjectRecord* rec = Rec(id);
        for (const FieldInfo* field : rec->type->Fields()) {
            Value value;
            if (!IsSerializable(*field)) continue;
            if (!m_scene.GetField(id, *field, value).IsOk()) {
                WASP_LOG_WARNING("scene save: cannot read %s.%s; skipped", rec->type->Name().c_str(), field->name.c_str());
                continue;
            }
            ValueLine(depth, *field, value);
        }
    }

    void BehaviorBlock(ObjectId id, u32 index, int depth) {
        const BehaviorInfo* info = m_scene.BehaviorAt(id, index);
        Line(depth, "behavior " + info->name);
        for (const FieldInfo& prop : info->properties) {
            Value value;
            if (IsSerializable(prop) && m_scene.GetBehaviorProperty(id, index, prop.name, value).IsOk()) ValueLine(depth + 1, prop, value);
        }
        Line(depth, "end");
    }

    // ---- objects ----

    void Entry(ObjectId id, int depth) {
        if (!serialization::IsSaved(m_scene, id)) return;
        if (Prefab() && m_options.applying && id == m_options.prefabRoot) {
            AppliedObject(id, depth);
            return;
        }
        if (const PrefabInstanceInfo* info = m_scene.PrefabInstance(id); info && info->synced) {
            InstanceBlock(id, info->prefab, *info->synced, [](const std::string& p) { return p; }, id, depth, true);
            return;
        }
        Plain(id, depth, false);
    }

    void Plain(ObjectId id, int depth, bool appliedChildren) {
        const ObjectRecord* rec = Rec(id);
        m_addressable.insert(id);
        NeedId(id);
        if (!m_collect && Prefab() && m_report) m_report->plainIds.emplace_back(id, IdOf(id));
        Line(depth, "object " + rec->type->Name());
        if (const u32 fileId = IdOf(id)) Line(depth + 1, "id " + std::to_string(fileId));
        AllFields(id, depth + 1);
        for (u32 b = 0; b < m_scene.BehaviorCount(id); ++b) BehaviorBlock(id, b, depth + 1);
        for (ObjectId child = rec->firstChild; child.IsValid(); child = Rec(child)->nextSibling) {
            if (appliedChildren && Rec(child)->prefabInstance == m_options.prefabRoot && serialization::IsSaved(m_scene, child)) AppliedObject(child, depth + 1);
            else Entry(child, depth + 1);
        }
        Line(depth, "end");
    }

    // Writing a prefab from its own instance: objects of the prefab keep their
    // place; nested prefabs are written as instance blocks.
    void AppliedObject(ObjectId id, int depth) {
        const PrefabInstanceInfo* info = m_scene.PrefabInstance(m_options.prefabRoot);
        const ObjectRecord* rec = Rec(id);
        const i32 index = info && info->synced ? info->synced->Find(rec->prefabNode) : -1;
        if (index >= 0 && !info->synced->nodes[usize(index)].nestedPrefab.empty()) {
            const PrefabNode& node = info->synced->nodes[usize(index)];
            const PrefabAsset* nested = Nested(node.nestedPrefab);
            if (!nested) return;
            const std::string region = node.path;
            const std::string nestedRoot = nested->Root().path;
            InstanceBlock(id, node.nestedPrefab, *nested,
                          [region, nestedRoot](const std::string& p) { return p == nestedRoot ? region : region + "/" + p; },
                          m_options.prefabRoot, depth, false);
            return;
        }
        Plain(id, depth, index >= 0 && IsDigits(rec->prefabNode));
    }

    const PrefabAsset* Nested(const std::string& path) {
        if (auto it = m_nested.find(path); it != m_nested.end()) return it->second.get();
        PrefabHandle handle;
        if (!m_options.resources || !m_options.resources->Load(path, handle).IsOk()) {
            if (m_error.empty()) m_error = "nested prefab '" + path + "' cannot be loaded";
            return nullptr;
        }
        auto asset = m_options.resources->GetShared(handle);
        return (m_nested[path] = std::move(asset)).get();
    }

    const prefab::ObjectMap& Linked(ObjectId root) {
        auto it = m_linked.find(root);
        if (it == m_linked.end()) it = m_linked.emplace(root, prefab::LinkedObjects(m_scene, root)).first;
        return it->second;
    }

    // 'id' as an instance of 'asset': only what differs from it.
    void InstanceBlock(ObjectId id, const std::string& prefabPath, const PrefabAsset& asset, const std::function<std::string(const std::string&)>& map,
                       ObjectId owner, int depth, bool sceneInstance) {
        m_hasInstances = true;
        m_addressable.insert(id);
        NeedId(id);
        if (!m_collect && Prefab() && sceneInstance && m_report) m_report->instanceIds.emplace_back(id, IdOf(id));
        const prefab::ObjectMap& objects = Linked(owner);
        std::unordered_set<std::string> members;
        std::vector<ObjectId> live(asset.nodes.size());
        for (usize i = 0; i < asset.nodes.size(); ++i) {
            const std::string mapped = map(asset.nodes[i].path);
            members.insert(mapped);
            if (auto it = objects.find(mapped); it != objects.end()) live[i] = it->second;
        }
        if (!live[0].IsValid()) live[0] = id;
        const prefab::PathResolver resolve = [&](std::string_view p) {
            auto it = objects.find(map(std::string(p)));
            return it == objects.end() ? ObjectId{} : it->second;
        };
        auto belongs = [&](ObjectId child) {
            const ObjectRecord* c = Rec(child);
            return c->prefabInstance == owner && members.count(c->prefabNode) != 0;
        };

        std::string quoted;
        text::AppendString(quoted, prefabPath);
        Line(depth, "instance " + quoted);
        if (const u32 fileId = IdOf(id)) Line(depth + 1, "id " + std::to_string(fileId));
        Body(id, asset.nodes[0], resolve, belongs, depth + 1);
        for (usize i = 1; i < asset.nodes.size(); ++i) {
            const PrefabNode& node = asset.nodes[i];
            if (!live[i].IsValid()) {
                if (live[usize(node.parent)].IsValid()) Line(depth + 1, "remove " + node.path);
                continue;
            }
            m_addressable.insert(live[i]);
            std::string body;
            std::string* outer = m_out;
            m_out = &body;
            Body(live[i], node, resolve, belongs, depth + 2);
            m_out = outer;
            const u32 fileId = IdOf(live[i]);
            if (body.empty() && !fileId) continue;
            Line(depth + 1, "override " + node.path);
            if (fileId) Line(depth + 2, "id " + std::to_string(fileId));
            *m_out += body;
            Line(depth + 1, "end");
        }
        Line(depth, "end");
    }

    // The differences between object 'id' and prefab node 'node'.
    void Body(ObjectId id, const PrefabNode& node, const prefab::PathResolver& resolve, const std::function<bool(ObjectId)>& belongs, int depth) {
        const ObjectRecord* rec = Rec(id);
        for (const FieldInfo* field : rec->type->Fields()) {
            if (!IsSerializable(*field)) continue;
            Value live, prefabValue;
            std::string storage;
            if (!m_scene.GetField(id, *field, live).IsOk()) continue;
            if (prefab::PrefabFieldValue(*rec->type, node, *field, resolve, prefabValue, storage) && text::SameValue(live, prefabValue)) continue;
            ValueLine(depth, *field, live);
        }
        const prefab::BehaviorMatch match = prefab::MatchBehaviors(m_scene, id, node);
        for (usize i = 0; i < node.behaviors.size(); ++i) {
            const i32 j = match.liveForNode[i];
            if (j < 0) {
                Line(depth, "remove-behavior " + std::to_string(i));
                continue;
            }
            const BehaviorInfo* info = m_scene.BehaviorAt(id, u32(j));
            std::string props;
            std::string* outer = m_out;
            m_out = &props;
            for (const FieldInfo& prop : info->properties) {
                Value live, prefabValue;
                std::string storage, error;
                if (!IsSerializable(prop) || !m_scene.GetBehaviorProperty(id, u32(j), prop.name, live).IsOk()) continue;
                const PrefabValue* text = nullptr;
                for (const PrefabValue& v : node.behaviors[i].properties)
                    if (v.name == prop.name) text = &v;
                if (text && prefab::TextToValue(prop, text->text, resolve, prefabValue, storage, error) && text::SameValue(live, prefabValue)) continue;
                ValueLine(depth + 1, prop, live);
            }
            m_out = outer;
            if (props.empty()) continue;
            Line(depth, "behavior-override " + std::to_string(i));
            *m_out += props;
            Line(depth, "end");
        }
        for (u32 j = 0; j < match.liveMatched.size(); ++j)
            if (!match.liveMatched[j]) BehaviorBlock(id, j, depth);
        for (ObjectId child = rec->firstChild; child.IsValid(); child = Rec(child)->nextSibling) {
            if (!serialization::IsSaved(m_scene, child) || belongs(child)) continue;
            if (Prefab() && m_options.applying && Rec(child)->prefabInstance == m_options.prefabRoot) AppliedObject(child, depth);
            else Entry(child, depth);
        }
    }

    const Scene& m_scene;
    const TextWriteOptions& m_options;
    TextWriteReport* m_report;
    std::string* m_out = nullptr;
    bool m_collect = true;
    bool m_hasInstances = false;
    std::string m_error;
    std::vector<ObjectId> m_need, m_referenced;
    std::unordered_set<ObjectId> m_needSet, m_referencedSet, m_addressable;
    std::unordered_map<ObjectId, u32> m_ids;
    std::unordered_map<ObjectId, prefab::ObjectMap> m_linked;
    std::unordered_map<std::string, std::shared_ptr<const PrefabAsset>> m_nested;
};

} // namespace

Result WriteSceneText(const Scene& scene, const TextWriteOptions& options, std::string& out, TextWriteReport* report) {
    return Writer(scene, options, report).Write(out);
}

Result SaveSceneText(const Scene& scene, std::string& out) { return WriteSceneText(scene, {}, out); }

Result LoadSceneText(Scene& scene, std::string_view text, ObjectId parent, std::vector<ObjectId>* outRoots) {
    if (parent.IsValid() && !scene.IsAlive(parent)) return {ErrorCode::InvalidHandle, "parent object is not alive"};
    return Builder(scene, parent).Load(text, outRoots);
}

Result SaveSceneFile(const Scene& scene, const char* utf8Path) {
    std::string text;
    WASP_TRY(SaveSceneText(scene, text));
    return WriteFileAtomic(utf8Path, text);
}

Result LoadSceneFile(Scene& scene, const char* utf8Path, ObjectId parent, std::vector<ObjectId>* outRoots) {
    std::string bytes;
    WASP_TRY(ReadFile(utf8Path, bytes));
    const std::span<const u8> data(reinterpret_cast<const u8*>(bytes.data()), bytes.size());
    if (IsSceneBinary(data)) return LoadSceneBinary(scene, data, parent, outRoots);
    return LoadSceneText(scene, bytes, parent, outRoots);
}

} // namespace wasp
