// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "PrefabLive.h"

#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/TBA/BehaviorRegistry.h>

#include "Serialization/SerializationCommon.h"
#include "Serialization/TextValue.h"

#include <new>

namespace wasp::prefab {

ObjectMap LinkedObjects(const Scene& scene, ObjectId root) {
    ObjectMap objects;
    const ObjectRecord* rootRec = scene.Record(root);
    if (!rootRec || rootRec->prefabInstance != root) return objects;
    std::vector<ObjectId> stack{root};
    while (!stack.empty()) {
        const ObjectId id = stack.back();
        stack.pop_back();
        const ObjectRecord* rec = scene.Record(id);
        if (!rec || rec->pendingDestroy) continue;
        objects.emplace(rec->prefabNode, id);
        for (ObjectId child = rec->firstChild; child.IsValid(); child = scene.Record(child)->nextSibling) {
            const ObjectRecord* c = scene.Record(child);
            if (c->prefabInstance == root && c->prefabInstance != child) stack.push_back(child);
        }
    }
    return objects;
}

bool DefaultFieldValue(const TypeInfo& type, const FieldInfo& field, Value& out, std::string& storage) {
    Result r;
    if (field.storage == FieldStorage::Common) {
        const ObjectRecord record;
        r = field.get(field, &record, out);
    } else if (field.storage == FieldStorage::Native && type.HasNativeData()) {
        const NativeOps& native = type.Native();
        void* data = ::operator new(native.size, std::align_val_t(native.align));
        native.construct(data);
        r = field.get(field, data, out);
        if (r.IsOk() && out.Type() == ValueType::String) {
            storage.assign(out.as.string.data ? out.as.string.data : "", out.as.string.length);
            out.as.string = {storage.data(), storage.size()};
        }
        native.destruct(data);
        ::operator delete(data, std::align_val_t(native.align));
        return r.IsOk();
    } else {
        return false;
    }
    if (r.IsOk() && out.Type() == ValueType::String) {
        storage.assign(out.as.string.data ? out.as.string.data : "", out.as.string.length);
        out.as.string = {storage.data(), storage.size()};
    }
    return r.IsOk();
}

bool TextToValue(const FieldInfo& field, std::string_view textValue, const PathResolver& resolve, Value& out, std::string& storage,
                 std::string& error) {
    if (field.type == ValueType::Object) {
        std::string_view target;
        if (!text::ParseReference(textValue, target)) return error = "@<id> or none", false;
        out = Value::Of(target.empty() ? ObjectId{} : resolve(target));
        return true;
    }
    return text::ParseValue(field.type, textValue, out, storage, error);
}

bool PrefabFieldValue(const TypeInfo& type, const PrefabNode& node, const FieldInfo& field, const PathResolver& resolve, Value& out,
                      std::string& storage) {
    if (const PrefabValue* v = node.FindField(field.name)) {
        std::string error;
        if (TextToValue(field, v->text, resolve, out, storage, error)) return true;
    }
    return DefaultFieldValue(type, field, out, storage);
}

BehaviorMatch MatchBehaviors(const Scene& scene, ObjectId object, const PrefabNode& node) {
    BehaviorMatch match;
    const u32 count = scene.BehaviorCount(object);
    match.liveMatched.assign(count, false);
    match.liveForNode.assign(node.behaviors.size(), -1);
    u32 next = 0;
    for (usize i = 0; i < node.behaviors.size(); ++i) {
        for (u32 j = next; j < count; ++j) {
            if (scene.BehaviorAt(object, j)->name == node.behaviors[i].name) {
                match.liveForNode[i] = i32(j);
                match.liveMatched[j] = true;
                next = j + 1;
                break;
            }
        }
    }
    return match;
}

namespace {

bool Problem(CreateContext& ctx, std::string message) {
    if (ctx.strict) {
        if (ctx.error.empty()) ctx.error = std::move(message);
        return false;
    }
    WASP_LOG_WARNING("prefab: %s", message.c_str());
    return true;
}

} // namespace

bool ApplyValue(CreateContext& ctx, ObjectId object, i64 behavior, const PrefabValue& value) {
    Scene& scene = ctx.scene;
    const BehaviorInfo* info = behavior >= 0 ? scene.BehaviorAt(object, u32(behavior)) : nullptr;
    const TypeInfo* type = scene.Record(object)->type;
    const FieldInfo* field = info ? info->FindProperty(value.name) : type->FindField(value.name);
    const std::string owner = info ? info->name : type->Name();
    if (!field) {
        WASP_LOG_WARNING("%s has no field '%s'; skipped", owner.c_str(), value.name.c_str());
        return true;
    }
    if (!serialization::IsSerializable(*field)) {
        WASP_LOG_WARNING("%s.%s is not serializable (read-only or transient); skipped", owner.c_str(), field->name.c_str());
        return true;
    }
    if (field->type == ValueType::Object) {
        std::string_view target;
        if (!text::ParseReference(value.text, target)) return Problem(ctx, owner + "." + field->name + " expects @<id> or none");
        if (!target.empty()) {
            if (value.fileReference) {
                char* end = nullptr;
                const std::string digits(target);
                const unsigned long long id = std::strtoull(digits.c_str(), &end, 10);
                if (!ctx.fileRefs || id == 0 || id > UINT32_MAX || !end || *end != '\0')
                    return Problem(ctx, owner + "." + field->name + " expects @<id> or none");
                ctx.fileRefs->push_back({object, behavior, field, u32(id), ctx.line});
            } else {
                ctx.pathRefs.push_back({object, behavior, field, std::string(target)});
            }
            return true;
        }
    }
    Value v;
    std::string storage, expected;
    if (!TextToValue(*field, value.text, [](std::string_view) { return ObjectId{}; }, v, storage, expected))
        return Problem(ctx, owner + "." + field->name + " expects " + expected);
    const Result r = info ? scene.SetBehaviorProperty(object, u32(behavior), field->name, v) : scene.SetField(object, *field, v);
    if (!r.IsOk()) return Problem(ctx, "cannot set " + owner + "." + field->name + ": " + r.Message());
    return true;
}

bool CreateObject(CreateContext& ctx, const PrefabNode& node, ObjectId parent, ObjectId root, ObjectId& out) {
    Scene& scene = ctx.scene;
    const TypeInfo* type = scene.GetEngine().Types().Find(node.type);
    if (!type) {
        if (ctx.error.empty()) ctx.error = "unknown object type '" + node.type + "'";
        return false;
    }
    if (Result r = scene.Create(*type, "", parent, out); !r.IsOk()) {
        if (ctx.error.empty()) ctx.error = "cannot create '" + node.type + "': " + r.Message();
        return false;
    }
    ObjectRecord* rec = scene.Record(out);
    rec->prefabInstance = root.IsValid() ? root : out;
    rec->prefabNode = node.path;
    ctx.objects[node.path] = out;
    for (const PrefabValue& v : node.fields)
        if (!ApplyValue(ctx, out, -1, v)) return false;
    for (const PrefabBehavior& b : node.behaviors) {
        const BehaviorInfo* info = scene.GetEngine().Behaviors().Find(b.name);
        if (!info) {
            if (!Problem(ctx, "unknown behavior '" + b.name + "' (is its language plugin loaded?)")) return false;
            continue;
        }
        if (Result r = scene.AddBehavior(out, *info); !r.IsOk()) {
            if (!Problem(ctx, "cannot add behavior '" + b.name + "': " + r.Message())) return false;
            continue;
        }
        const i64 index = i64(scene.BehaviorCount(out)) - 1;
        for (const PrefabValue& v : b.properties)
            if (!ApplyValue(ctx, out, index, v)) return false;
    }
    return true;
}

bool ResolvePaths(CreateContext& ctx) {
    for (const CreateContext::PathReference& ref : ctx.pathRefs) {
        if (!ctx.scene.IsAlive(ref.object)) continue;
        ObjectId target;
        if (auto it = ctx.objects.find(ref.path); it != ctx.objects.end()) target = it->second;
        else WASP_LOG_WARNING("prefab reference to '%s', which this instance does not have; set to none", ref.path.c_str());
        const Value value = Value::Of(target);
        const Result r = ref.behavior >= 0 ? ctx.scene.SetBehaviorProperty(ref.object, u32(ref.behavior), ref.field->name, value)
                                           : ctx.scene.SetField(ref.object, *ref.field, value);
        if (!r.IsOk() && !Problem(ctx, "cannot set " + ref.field->name + ": " + r.Message())) return false;
    }
    ctx.pathRefs.clear();
    return true;
}

bool CreateNodes(CreateContext& ctx, const std::vector<PrefabNode>& nodes, ObjectId parent, ObjectId& root) {
    root = {};
    std::vector<ObjectId> created(nodes.size());
    for (usize i = 0; i < nodes.size(); ++i) {
        const PrefabNode& node = nodes[i];
        const ObjectId at = node.parent < 0 ? parent : created[usize(node.parent)];
        if (!CreateObject(ctx, node, at, root, created[i])) {
            if (root.IsValid()) ctx.scene.Destroy(root);
            else if (created[i].IsValid()) ctx.scene.Destroy(created[i]);
            root = {};
            return false;
        }
        if (i == 0) root = created[0];
    }
    if (!ResolvePaths(ctx)) {
        ctx.scene.Destroy(root);
        root = {};
        return false;
    }
    return true;
}

} // namespace wasp::prefab
