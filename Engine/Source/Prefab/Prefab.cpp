// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Prefab/Prefab.h>

#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Resources/ResourceManager.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>
#include <Wasp3D/TBA/BehaviorRegistry.h>

#include "Platform/FileSystem.h"
#include "PrefabLive.h"
#include "Serialization/SceneTextInternal.h"
#include "Serialization/SerializationCommon.h"
#include "Serialization/TextValue.h"

#include <algorithm>

namespace wasp {
namespace {

using serialization::IsSerializable;

thread_local std::string t_error;

Result Error(ErrorCode code, std::string message) {
    t_error = std::move(message);
    return {code, t_error.c_str()};
}

bool EndsWithNoCase(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    for (usize i = 0; i < suffix.size(); ++i) {
        char c = s[s.size() - suffix.size() + i];
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (c != suffix[i]) return false;
    }
    return true;
}

PrefabHandle HandleOf(const PrefabInstanceInfo& info) { return {info.handleIndex, info.handleGeneration}; }

void Register(Scene& scene, ObjectId root, const std::string& path, PrefabHandle handle) {
    ResourceManager& resources = scene.GetEngine().Resources();
    scene.SetPrefabInstance(root, {path, handle.index, handle.generation, resources.GetShared(handle), resources.Revision(handle)});
}

// The instance an object belongs to and its node there.
struct Located {
    ObjectId root;
    const PrefabInstanceInfo* info = nullptr;
    const PrefabNode* node = nullptr;
};

Located Locate(const Scene& scene, ObjectId object) {
    Located at;
    const ObjectRecord* rec = scene.Record(object);
    if (!rec || !rec->prefabInstance.IsValid()) return at;
    const PrefabInstanceInfo* info = scene.PrefabInstance(rec->prefabInstance);
    if (!info || !info->synced) return at;
    const prefab::ObjectMap objects = prefab::LinkedObjects(scene, rec->prefabInstance);
    auto it = objects.find(rec->prefabNode);
    if (it == objects.end() || it->second != object) return at; // moved out of its instance
    const i32 index = info->synced->Find(rec->prefabNode);
    if (index < 0) return at;
    at.root = rec->prefabInstance;
    at.info = info;
    at.node = &info->synced->nodes[usize(index)];
    return at;
}

prefab::PathResolver Resolver(const prefab::ObjectMap& objects) {
    return [&objects](std::string_view p) {
        auto it = objects.find(std::string(p));
        return it == objects.end() ? ObjectId{} : it->second;
    };
}

bool FieldDiffers(const Scene& scene, ObjectId object, const PrefabNode& node, const FieldInfo& field, const prefab::ObjectMap& objects) {
    Value live, prefabValue;
    std::string storage;
    if (!scene.GetField(object, field, live).IsOk()) return false;
    if (!prefab::PrefabFieldValue(*scene.Record(object)->type, node, field, Resolver(objects), prefabValue, storage)) return true;
    return !text::SameValue(live, prefabValue);
}

// ---- sync: bring one instance from 'from' to 'to' in place ----------------

class Syncer {
public:
    Syncer(Scene& scene, ObjectId root, const PrefabAsset& from, const PrefabAsset& to)
        : m_scene(scene), m_root(root), m_from(from), m_to(to), m_ctx(scene) {
        m_ctx.strict = false;
        m_ctx.objects = prefab::LinkedObjects(scene, root);
        m_before = m_ctx.objects;
    }

    void Run() {
        // Objects whose node left the prefab, or changed type, go.
        for (const PrefabNode& old : m_from.nodes) {
            auto it = m_ctx.objects.find(old.path);
            if (it == m_ctx.objects.end()) continue;
            const i32 now = m_to.Find(old.path);
            if (now >= 0 && m_to.nodes[usize(now)].type == old.type) continue;
            if (it->second == m_root) continue; // the root stays; its type cannot change in place
            m_scene.Destroy(it->second);
            m_ctx.objects.erase(it);
            m_before.erase(old.path);
        }
        // New nodes appear (not ones this instance removed: those were in 'from').
        for (const PrefabNode& node : m_to.nodes) {
            if (m_ctx.objects.count(node.path)) continue;
            const i32 old = m_from.Find(node.path);
            if (old >= 0 && m_from.nodes[usize(old)].type == node.type) continue; // removed by an override
            if (node.parent < 0) continue;
            auto parent = m_ctx.objects.find(m_to.nodes[usize(node.parent)].path);
            if (parent == m_ctx.objects.end()) continue;
            ObjectId created;
            if (!prefab::CreateObject(m_ctx, node, parent->second, m_root, created)) {
                WASP_LOG_WARNING("prefab sync: %s", m_ctx.error.c_str());
                m_ctx.error.clear();
                if (created.IsValid()) m_scene.Destroy(created);
                m_ctx.objects.erase(node.path);
            }
        }
        prefab::ResolvePaths(m_ctx);
        // Existing objects: values nobody overrode follow the prefab; moved nodes follow too.
        for (const PrefabNode& node : m_to.nodes) {
            auto it = m_before.find(node.path);
            const i32 oldIndex = m_from.Find(node.path);
            if (it == m_before.end() || oldIndex < 0) continue;
            const PrefabNode& old = m_from.nodes[usize(oldIndex)];
            Fields(it->second, old, node);
            Behaviors(it->second, old, node);
            Parent(it->second, old, node);
        }
    }

private:
    prefab::PathResolver ResolveBefore() { return Resolver(m_before); }
    prefab::PathResolver ResolveNow() { return Resolver(m_ctx.objects); }

    void Fields(ObjectId object, const PrefabNode& old, const PrefabNode& node) {
        const TypeInfo& type = *m_scene.Record(object)->type;
        for (const FieldInfo* field : type.Fields()) {
            if (!IsSerializable(*field)) continue;
            Value live, before, after;
            std::string s1, s2;
            if (!m_scene.GetField(object, *field, live).IsOk()) continue;
            if (!prefab::PrefabFieldValue(type, old, *field, ResolveBefore(), before, s1)) continue;
            if (!text::SameValue(live, before)) continue; // overridden: keep
            if (!prefab::PrefabFieldValue(type, node, *field, ResolveNow(), after, s2)) continue;
            if (!text::SameValue(live, after)) (void)m_scene.SetField(object, *field, after);
        }
    }

    void Behaviors(ObjectId object, const PrefabNode& old, const PrefabNode& node) {
        const prefab::BehaviorMatch match = prefab::MatchBehaviors(m_scene, object, old);
        std::vector<u32> remove;
        for (usize i = 0; i < old.behaviors.size(); ++i) {
            const i32 j = match.liveForNode[i];
            if (j < 0) continue; // removed by an override
            if (i >= node.behaviors.size() || node.behaviors[i].name != old.behaviors[i].name) {
                remove.push_back(u32(j));
                continue;
            }
            const BehaviorInfo* info = m_scene.BehaviorAt(object, u32(j));
            for (const FieldInfo& prop : info->properties) {
                if (!IsSerializable(prop)) continue;
                const PrefabValue* was = nullptr;
                const PrefabValue* now = nullptr;
                for (const PrefabValue& v : old.behaviors[i].properties)
                    if (v.name == prop.name) was = &v;
                for (const PrefabValue& v : node.behaviors[i].properties)
                    if (v.name == prop.name) now = &v;
                if (!was || !now) continue;
                Value live, before, after;
                std::string s1, s2, e;
                if (!m_scene.GetBehaviorProperty(object, u32(j), prop.name, live).IsOk()) continue;
                if (!prefab::TextToValue(prop, was->text, ResolveBefore(), before, s1, e) || !text::SameValue(live, before)) continue;
                if (prefab::TextToValue(prop, now->text, ResolveNow(), after, s2, e) && !text::SameValue(live, after))
                    (void)m_scene.SetBehaviorProperty(object, u32(j), prop.name, after);
            }
        }
        std::sort(remove.rbegin(), remove.rend());
        for (u32 j : remove) (void)m_scene.RemoveBehavior(object, j);
        // Behaviors the prefab gained (or whose slot now holds another behavior).
        for (usize i = 0; i < node.behaviors.size(); ++i) {
            if (i < old.behaviors.size() && old.behaviors[i].name == node.behaviors[i].name) continue;
            const BehaviorInfo* info = m_scene.GetEngine().Behaviors().Find(node.behaviors[i].name);
            if (!info || !m_scene.AddBehavior(object, *info).IsOk()) {
                WASP_LOG_WARNING("prefab sync: cannot add behavior '%s'", node.behaviors[i].name.c_str());
                continue;
            }
            const i64 index = i64(m_scene.BehaviorCount(object)) - 1;
            for (const PrefabValue& v : node.behaviors[i].properties) prefab::ApplyValue(m_ctx, object, index, v);
        }
        prefab::ResolvePaths(m_ctx);
    }

    void Parent(ObjectId object, const PrefabNode& old, const PrefabNode& node) {
        if (old.parent < 0 || node.parent < 0) return;
        const std::string& oldParent = m_from.nodes[usize(old.parent)].path;
        const std::string& newParent = m_to.nodes[usize(node.parent)].path;
        if (oldParent == newParent) return;
        auto was = m_ctx.objects.find(oldParent);
        auto now = m_ctx.objects.find(newParent);
        if (was == m_ctx.objects.end() || now == m_ctx.objects.end()) return;
        if (m_scene.Record(object)->parent == was->second) (void)m_scene.SetParent(object, now->second);
    }

    Scene& m_scene;
    ObjectId m_root;
    const PrefabAsset& m_from;
    const PrefabAsset& m_to;
    prefab::CreateContext m_ctx;
    prefab::ObjectMap m_before;
};

// Writes 'root' as a prefab file and makes it an instance of it.
Result WritePrefab(Scene& scene, ObjectId root, const std::string& path, bool applying) {
    ResourceManager& resources = scene.GetEngine().Resources();
    TextWriteOptions options;
    options.prefabRoot = root;
    options.applying = applying;
    options.resources = &resources;
    TextWriteReport report;
    std::string text;
    if (Result r = WriteSceneText(scene, options, text, &report); !r.IsOk()) return Error(r.Code(), r.Message());
    const std::string file = resources.ContentDirectory() + path;
    if (Result r = WriteFileAtomic(file.c_str(), text); !r.IsOk()) return Error(r.Code(), "cannot write '" + file + "': " + r.Message());

    // Link what was written: plain objects by their ids, scene instances inside as nested prefabs.
    std::vector<std::pair<ObjectId, std::string>> links;
    for (const auto& [object, id] : report.plainIds) links.emplace_back(object, std::to_string(id));
    for (const auto& [nestedRoot, id] : report.instanceIds) {
        const PrefabInstanceInfo* info = scene.PrefabInstance(nestedRoot);
        if (!info || !info->synced) continue;
        const std::string region = std::to_string(id);
        const std::string nestedRootPath = info->synced->Root().path;
        for (const auto& [p, object] : prefab::LinkedObjects(scene, nestedRoot))
            links.emplace_back(object, p == nestedRootPath ? region : region + "/" + p);
        if (nestedRoot != root) scene.ClearPrefabInstance(nestedRoot);
    }
    for (const auto& [object, p] : links) {
        ObjectRecord* rec = scene.Record(object);
        rec->prefabInstance = root;
        rec->prefabNode = p;
    }

    PrefabHandle handle;
    Result r = resources.Load(path, handle);
    if (r.IsOk() && applying) r = resources.Reload(path); // the file changed under a loaded prefab
    if (!r.IsOk()) return Error(r.Code(), std::string("the prefab was written but does not load: ") + r.Message());
    Register(scene, root, path, handle); // this instance is the prefab now: nothing to sync
    // Every other instance, of this prefab or of prefabs nesting it, follows.
    for (Scene* s : scene.GetEngine().Scenes()) SyncPrefabInstances(*s);
    return Result::Ok();
}

} // namespace

Result InstantiatePrefab(Scene& scene, std::string_view path, ObjectId parent, ObjectId& outRoot) {
    outRoot = {};
    if (parent.IsValid() && !scene.IsAlive(parent)) return Error(ErrorCode::InvalidHandle, "parent object is not alive");
    ResourceManager& resources = scene.GetEngine().Resources();
    PrefabHandle handle;
    if (Result r = resources.Load(path, handle); !r.IsOk()) return r;
    const std::shared_ptr<const PrefabAsset> asset = resources.GetShared(handle);
    prefab::CreateContext ctx(scene);
    if (!prefab::CreateNodes(ctx, asset->nodes, parent, outRoot))
        return Error(ErrorCode::InvalidArgument, "prefab '" + std::string(path) + "': " + ctx.error);
    std::string normalized;
    ResourceManager::NormalizePath(path, normalized);
    Register(scene, outRoot, normalized, handle);
    return Result::Ok();
}

Result CreatePrefab(Scene& scene, ObjectId root, std::string_view path) {
    if (!scene.IsAlive(root)) return Error(ErrorCode::InvalidHandle, "object is not alive");
    std::string normalized;
    if (!ResourceManager::NormalizePath(path, normalized) || normalized.starts_with("builtin:"))
        return Error(ErrorCode::InvalidArgument, "prefab path must be relative to the content directory");
    if (!EndsWithNoCase(normalized, ".wprefab")) return Error(ErrorCode::InvalidArgument, "prefab files end in .wprefab");
    // Part of another instance: it leaves that instance and starts a new one.
    if (const ObjectRecord* rec = scene.Record(root); rec->prefabInstance.IsValid() && rec->prefabInstance != root) {
        ObjectRecord* r = scene.Record(root);
        r->prefabInstance = {};
        r->prefabNode.clear();
    }
    return WritePrefab(scene, root, normalized, false);
}

Result ApplyPrefabInstance(Scene& scene, ObjectId instanceRoot) {
    const PrefabInstanceInfo* info = scene.PrefabInstance(instanceRoot);
    if (!info) return Error(ErrorCode::InvalidArgument, "object is not the root of a prefab instance");
    if (!EndsWithNoCase(info->prefab, ".wprefab"))
        return Error(ErrorCode::NotSupported, "'" + info->prefab + "' is not a .wprefab file; use CreatePrefab to save a prefab from it");
    const std::string path = info->prefab;
    return WritePrefab(scene, instanceRoot, path, true);
}

Result RevertPrefabOverride(Scene& scene, ObjectId object, std::string_view fieldName) {
    const Located at = Locate(scene, object);
    if (!at.node) return Error(ErrorCode::InvalidArgument, "object is not part of a prefab instance");
    const prefab::ObjectMap objects = prefab::LinkedObjects(scene, at.root);
    const TypeInfo& type = *scene.Record(object)->type;
    bool found = false;
    for (const FieldInfo* field : type.Fields()) {
        if (!IsSerializable(*field) || (!fieldName.empty() && field->name != fieldName)) continue;
        found = true;
        Value value;
        std::string storage;
        if (prefab::PrefabFieldValue(type, *at.node, *field, Resolver(objects), value, storage)) (void)scene.SetField(object, *field, value);
    }
    if (fieldName.empty()) {
        const prefab::BehaviorMatch match = prefab::MatchBehaviors(scene, object, *at.node);
        for (usize i = 0; i < at.node->behaviors.size(); ++i) {
            if (match.liveForNode[i] < 0) continue;
            for (const PrefabValue& v : at.node->behaviors[i].properties) {
                const BehaviorInfo* info = scene.BehaviorAt(object, u32(match.liveForNode[i]));
                const FieldInfo* prop = info->FindProperty(v.name);
                Value value;
                std::string storage, error;
                if (prop && IsSerializable(*prop) && prefab::TextToValue(*prop, v.text, Resolver(objects), value, storage, error))
                    (void)scene.SetBehaviorProperty(object, u32(match.liveForNode[i]), prop->name, value);
            }
        }
        return Result::Ok();
    }
    if (!found) return Error(ErrorCode::NotFound, std::string(type.Name()) + " has no saved field '" + std::string(fieldName) + "'");
    return Result::Ok();
}

Result UnpackPrefabInstance(Scene& scene, ObjectId instanceRoot) {
    if (!scene.PrefabInstance(instanceRoot)) return Error(ErrorCode::InvalidArgument, "object is not the root of a prefab instance");
    for (const auto& [path, object] : prefab::LinkedObjects(scene, instanceRoot)) {
        ObjectRecord* rec = scene.Record(object);
        rec->prefabInstance = {};
        rec->prefabNode.clear();
    }
    scene.ClearPrefabInstance(instanceRoot);
    return Result::Ok();
}

ObjectId PrefabInstanceRootOf(const Scene& scene, ObjectId object) { return Locate(scene, object).root; }

std::string PrefabPathOf(const Scene& scene, ObjectId object) {
    const Located at = Locate(scene, object);
    return at.info ? at.info->prefab : std::string();
}

bool IsPrefabOverride(const Scene& scene, ObjectId object, std::string_view fieldName) {
    const Located at = Locate(scene, object);
    if (!at.node) return false;
    const FieldInfo* field = scene.Record(object)->type->FindField(fieldName);
    if (!field || !IsSerializable(*field)) return false;
    return FieldDiffers(scene, object, *at.node, *field, prefab::LinkedObjects(scene, at.root));
}

std::vector<std::string> PrefabOverrides(const Scene& scene, ObjectId object) {
    std::vector<std::string> names;
    const Located at = Locate(scene, object);
    if (!at.node) return names;
    const prefab::ObjectMap objects = prefab::LinkedObjects(scene, at.root);
    for (const FieldInfo* field : scene.Record(object)->type->Fields())
        if (IsSerializable(*field) && FieldDiffers(scene, object, *at.node, *field, objects)) names.push_back(field->name);
    return names;
}

void SyncPrefabInstances(Scene& scene) {
    ResourceManager& resources = scene.GetEngine().Resources();
    for (ObjectId root : scene.PrefabInstanceRoots()) {
        PrefabInstanceInfo* info = scene.PrefabInstance(root);
        if (!info) continue;
        const PrefabHandle handle = HandleOf(*info);
        const u32 revision = resources.Revision(handle);
        if (revision == info->revision) continue;
        std::shared_ptr<const PrefabAsset> next = resources.GetShared(handle);
        if (!next) continue;
        const std::shared_ptr<const PrefabAsset> previous = info->synced;
        if (previous && previous != next) Syncer(scene, root, *previous, *next).Run();
        if (PrefabInstanceInfo* again = scene.PrefabInstance(root)) { // the sync may have reallocated the table
            again->synced = std::move(next);
            again->revision = revision;
        }
    }
}

} // namespace wasp
