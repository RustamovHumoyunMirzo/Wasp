// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Core/Assert.h>
#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>

#include "Internal/CHandles.h"

#include <algorithm>
#include <new>

namespace wasp {

Scene::Scene(Engine& engine, std::string_view name) : m_engine(engine), m_name(name) {
    const TypeRegistry& types = engine.Types();
    m_pools.resize(types.Count());
    for (u32 i = 0; i < types.Count(); ++i) m_pools[i].type = types.At(i);
}

Scene::~Scene() {
    m_updating = false;
    m_pendingDestroy.clear();
    m_pendingBehaviorRemovals.clear();
    while (m_firstRoot.IsValid()) DestroyImmediate(m_firstRoot);
    for (Pool& pool : m_pools) {
        WASP_ASSERT(pool.count == 0, "pool not empty after destroying all objects");
        if (pool.data) ::operator delete(pool.data, std::align_val_t(pool.type->Native().align));
    }
}

// ---- lookup ---------------------------------------------------------------

ObjectRecord* Scene::Resolve(ObjectId id) {
    if (id.index >= m_records.size()) return nullptr;
    ObjectRecord& rec = m_records[id.index];
    return rec.alive && rec.generation == id.generation ? &rec : nullptr;
}

const ObjectRecord* Scene::Resolve(ObjectId id) const { return const_cast<Scene*>(this)->Resolve(id); }
const ObjectRecord* Scene::Record(ObjectId id) const { return Resolve(id); }
ObjectRecord* Scene::Record(ObjectId id) { return Resolve(id); }
bool Scene::IsAlive(ObjectId id) const { return Resolve(id) != nullptr; }

// ---- prefab instances -----------------------------------------------------

PrefabInstanceInfo* Scene::PrefabInstance(ObjectId root) {
    auto it = m_prefabInstances.find(root);
    return it != m_prefabInstances.end() && IsAlive(root) ? &it->second : nullptr;
}

const PrefabInstanceInfo* Scene::PrefabInstance(ObjectId root) const {
    auto it = m_prefabInstances.find(root);
    return it != m_prefabInstances.end() && IsAlive(root) ? &it->second : nullptr;
}

void Scene::SetPrefabInstance(ObjectId root, PrefabInstanceInfo info) {
    if (!IsAlive(root)) return;
    if (m_prefabInstances.insert_or_assign(root, std::move(info)).second) m_prefabInstanceOrder.push_back(root);
}

void Scene::ClearPrefabInstance(ObjectId root) {
    if (m_prefabInstances.erase(root)) m_prefabInstanceOrder.erase(std::find(m_prefabInstanceOrder.begin(), m_prefabInstanceOrder.end(), root));
}

std::vector<ObjectId> Scene::PrefabInstanceRoots() const {
    std::vector<ObjectId> roots;
    for (ObjectId root : m_prefabInstanceOrder)
        if (IsAlive(root)) roots.push_back(root);
    return roots;
}

void* Scene::NativeData(ObjectId id) {
    ObjectRecord* rec = Resolve(id);
    if (!rec || !rec->type->HasNativeData()) return nullptr;
    return m_pools[rec->type->Index()].At(rec->nativeIndex);
}

const void* Scene::NativeData(ObjectId id) const { return const_cast<Scene*>(this)->NativeData(id); }

// ---- typed pools ----------------------------------------------------------

u32 Scene::PoolAllocate(const TypeInfo& type, u32 owner) {
    Pool& pool = m_pools[type.Index()];
    const NativeOps& ops = type.Native();
    if (pool.count == pool.capacity) {
        const u32 newCapacity = std::max<u32>(16u, pool.capacity * 2u);
        auto* newData = static_cast<std::byte*>(::operator new(usize(newCapacity) * ops.size, std::align_val_t(ops.align)));
        for (u32 i = 0; i < pool.count; ++i) ops.relocate(newData + usize(i) * ops.size, pool.At(i));
        if (pool.data) ::operator delete(pool.data, std::align_val_t(ops.align));
        pool.data = newData;
        pool.capacity = newCapacity;
    }
    ops.construct(pool.At(pool.count));
    pool.owners.push_back(owner);
    return pool.count++;
}

void Scene::PoolRemove(const TypeInfo& type, u32 element) {
    Pool& pool = m_pools[type.Index()];
    const NativeOps& ops = type.Native();
    const u32 last = pool.count - 1;
    ops.destruct(pool.At(element));
    if (element != last) {
        ops.relocate(pool.At(element), pool.At(last));
        pool.owners[element] = pool.owners[last];
        m_records[pool.owners[element]].nativeIndex = element;
    }
    pool.owners.pop_back();
    --pool.count;
}

// ---- creation / destruction -----------------------------------------------

Result Scene::Create(std::string_view typeName, std::string_view name, ObjectId parent, ObjectId& out) {
    const TypeInfo* type = m_engine.Types().Find(typeName);
    if (!type) return {ErrorCode::NotFound, "unknown object type"};
    return Create(*type, name, parent, out);
}

Result Scene::Create(const TypeInfo& type, std::string_view name, ObjectId parent, ObjectId& out) {
    if (type.IsAbstract()) return {ErrorCode::InvalidArgument, "cannot instantiate an abstract type"};
    if (parent.IsValid() && !Resolve(parent)) return {ErrorCode::InvalidHandle, "parent object is not alive"};

    u32 index;
    if (!m_freeRecords.empty()) {
        index = m_freeRecords.back();
        m_freeRecords.pop_back();
    } else {
        index = static_cast<u32>(m_records.size());
        m_records.emplace_back();
    }

    ObjectRecord& rec = m_records[index];
    const u32 generation = rec.generation;
    rec = ObjectRecord{};
    rec.generation = generation;
    rec.name = name;
    rec.type = &type;
    rec.alive = true;
    if (type.HasNativeData()) rec.nativeIndex = PoolAllocate(type, index);

    const ObjectId id{index, generation};
    Link(id, parent);
    ++m_aliveCount;
    out = id;
    return Result::Ok();
}

void Scene::Destroy(ObjectId id) {
    ObjectRecord* rec = Resolve(id);
    if (!rec || rec->pendingDestroy) return;
    if (m_updating) {
        rec->pendingDestroy = true;
        m_pendingDestroy.push_back(id);
        return;
    }
    DestroyImmediate(id);
}

void Scene::DestroyImmediate(ObjectId id) {
    if (!Resolve(id)) return;
    Resolve(id)->pendingDestroy = true;

    // Children first. Behavior callbacks may create objects (m_records may
    // reallocate), so the record is re-resolved after every callback.
    while (true) {
        const ObjectId child = Resolve(id)->firstChild;
        if (!child.IsValid()) break;
        DestroyImmediate(child);
    }

    std::vector<u32> slots = std::move(Resolve(id)->behaviors);
    for (auto it = slots.rbegin(); it != slots.rend(); ++it) DestroyBehaviorSlot(*it);

    Unlink(id);
    ClearPrefabInstance(id);
    ObjectRecord* rec = Resolve(id);
    if (rec->type->HasNativeData()) PoolRemove(*rec->type, rec->nativeIndex);
    rec->alive = false;
    rec->name.clear();
    rec->name.shrink_to_fit();
    rec->generation = rec->generation + 1 == 0 ? 1 : rec->generation + 1;
    m_freeRecords.push_back(id.index);
    --m_aliveCount;
}

// ---- hierarchy ------------------------------------------------------------

void Scene::Link(ObjectId child, ObjectId parent) {
    ObjectRecord& rec = *Resolve(child);
    ObjectRecord* parentRec = parent.IsValid() ? Resolve(parent) : nullptr;
    ObjectId& first = parentRec ? parentRec->firstChild : m_firstRoot;
    ObjectId& last = parentRec ? parentRec->lastChild : m_lastRoot;

    rec.parent = parent;
    rec.prevSibling = last;
    rec.nextSibling = {};
    if (last.IsValid()) Resolve(last)->nextSibling = child;
    else first = child;
    last = child;
}

void Scene::Unlink(ObjectId child) {
    ObjectRecord& rec = *Resolve(child);
    ObjectRecord* parentRec = rec.parent.IsValid() ? Resolve(rec.parent) : nullptr;
    ObjectId& first = parentRec ? parentRec->firstChild : m_firstRoot;
    ObjectId& last = parentRec ? parentRec->lastChild : m_lastRoot;

    if (rec.prevSibling.IsValid()) Resolve(rec.prevSibling)->nextSibling = rec.nextSibling;
    else first = rec.nextSibling;
    if (rec.nextSibling.IsValid()) Resolve(rec.nextSibling)->prevSibling = rec.prevSibling;
    else last = rec.prevSibling;
    rec.parent = rec.prevSibling = rec.nextSibling = {};
}

Result Scene::SetParent(ObjectId child, ObjectId parent) {
    if (!Resolve(child)) return {ErrorCode::InvalidHandle, "object is not alive"};
    if (parent.IsValid()) {
        if (!Resolve(parent)) return {ErrorCode::InvalidHandle, "parent object is not alive"};
        for (ObjectId p = parent; p.IsValid(); p = Resolve(p)->parent)
            if (p == child) return {ErrorCode::InvalidArgument, "parenting would create a cycle"};
    }
    Unlink(child);
    Link(child, parent);
    return Result::Ok();
}

// ---- reflection -----------------------------------------------------------

void* Scene::FieldData(ObjectId id, const FieldInfo& field) const {
    auto* self = const_cast<Scene*>(this);
    ObjectRecord* rec = self->Resolve(id);
    switch (field.storage) {
    case FieldStorage::Common: return rec;
    case FieldStorage::Native: return self->m_pools[rec->type->Index()].At(rec->nativeIndex);
    case FieldStorage::Behavior: return nullptr;
    }
    return nullptr;
}

Result Scene::GetField(ObjectId id, const FieldInfo& field, Value& out) const {
    const ObjectRecord* rec = Resolve(id);
    if (!rec) return {ErrorCode::InvalidHandle, "object is not alive"};
    if (!field.owner || !rec->type->IsA(field.owner)) return {ErrorCode::TypeMismatch, "field does not belong to the object's type"};
    return field.get(field, FieldData(id, field), out);
}

Result Scene::SetField(ObjectId id, const FieldInfo& field, const Value& value) {
    const ObjectRecord* rec = Resolve(id);
    if (!rec) return {ErrorCode::InvalidHandle, "object is not alive"};
    if (!field.owner || !rec->type->IsA(field.owner)) return {ErrorCode::TypeMismatch, "field does not belong to the object's type"};
    if (field.IsReadOnly()) return {ErrorCode::ReadOnly, "field is read-only"};
    return field.set(field, FieldData(id, field), value);
}

Result Scene::CallMethod(ObjectId id, const MethodInfo& method, std::span<const Value> args, Value& ret) {
    const ObjectRecord* rec = Resolve(id);
    if (!rec) return {ErrorCode::InvalidHandle, "object is not alive"};
    if (!method.owner || !rec->type->IsA(method.owner)) return {ErrorCode::TypeMismatch, "method does not belong to the object's type"};
    return method.invoke(method, ObjectRef(this, id), args, ret);
}

// ---- behaviors ------------------------------------------------------------

Result Scene::AddBehavior(ObjectId id, const BehaviorInfo& behavior) {
    const ObjectRecord* rec = Resolve(id);
    if (!rec) return {ErrorCode::InvalidHandle, "object is not alive"};
    if (!CanAttach(behavior, *rec->type)) {
        WASP_LOG_WARNING("Behavior '%s' cannot attach to '%s' (type %s): missing capabilities or type not allowed",
                         behavior.name.c_str(), rec->name.c_str(), rec->type->Name().c_str());
        return {ErrorCode::IncompatibleBehavior, "behavior is not compatible with the object's type"};
    }

    void* instance = behavior.create(behavior.userData, ToC(this), id.Pack());
    if (!instance) return {ErrorCode::Internal, "behavior create callback failed"};
    if (!Resolve(id)) { // the create callback destroyed the owner
        behavior.destroy(behavior.userData, instance);
        return {ErrorCode::InvalidHandle, "object destroyed during behavior creation"};
    }

    u32 slot;
    if (!m_freeBehaviors.empty()) {
        slot = m_freeBehaviors.back();
        m_freeBehaviors.pop_back();
    } else {
        slot = static_cast<u32>(m_behaviors.size());
        m_behaviors.emplace_back();
    }
    m_behaviors[slot] = BehaviorSlot{&behavior, instance, id, true, false, false};
    Resolve(id)->behaviors.push_back(slot);
    return Result::Ok();
}

void Scene::DestroyBehaviorSlot(u32 slot) {
    const BehaviorSlot s = m_behaviors[slot];
    if (!s.alive) return;
    m_behaviors[slot].alive = false;
    if (s.info->onDestroy) s.info->onDestroy(s.info->userData, s.instance, ToC(this), s.owner.Pack());
    s.info->destroy(s.info->userData, s.instance);
    m_behaviors[slot] = BehaviorSlot{};
    m_freeBehaviors.push_back(slot);
}

Result Scene::RemoveBehavior(ObjectId id, u32 behaviorIndex) {
    ObjectRecord* rec = Resolve(id);
    if (!rec) return {ErrorCode::InvalidHandle, "object is not alive"};
    if (behaviorIndex >= rec->behaviors.size()) return {ErrorCode::NotFound, "behavior index out of range"};
    const u32 slot = rec->behaviors[behaviorIndex];
    rec->behaviors.erase(rec->behaviors.begin() + behaviorIndex);
    if (m_updating) {
        m_behaviors[slot].pendingRemove = true;
        m_pendingBehaviorRemovals.push_back(slot);
    } else {
        DestroyBehaviorSlot(slot);
    }
    return Result::Ok();
}

u32 Scene::BehaviorCount(ObjectId id) const {
    const ObjectRecord* rec = Resolve(id);
    return rec ? static_cast<u32>(rec->behaviors.size()) : 0;
}

const BehaviorInfo* Scene::BehaviorAt(ObjectId id, u32 behaviorIndex) const {
    const ObjectRecord* rec = Resolve(id);
    if (!rec || behaviorIndex >= rec->behaviors.size()) return nullptr;
    return m_behaviors[rec->behaviors[behaviorIndex]].info;
}

void* Scene::BehaviorInstance(ObjectId id, u32 behaviorIndex) const {
    const ObjectRecord* rec = Resolve(id);
    if (!rec || behaviorIndex >= rec->behaviors.size()) return nullptr;
    return m_behaviors[rec->behaviors[behaviorIndex]].instance;
}

Result Scene::GetBehaviorProperty(ObjectId id, u32 behaviorIndex, std::string_view property, Value& out) const {
    const BehaviorInfo* info = BehaviorAt(id, behaviorIndex);
    if (!info) return {ErrorCode::NotFound, "behavior not found"};
    const FieldInfo* field = info->FindProperty(property);
    if (!field) return {ErrorCode::NotFound, "behavior property not found"};
    return field->get(*field, BehaviorInstance(id, behaviorIndex), out);
}

Result Scene::SetBehaviorProperty(ObjectId id, u32 behaviorIndex, std::string_view property, const Value& value) {
    const BehaviorInfo* info = BehaviorAt(id, behaviorIndex);
    if (!info) return {ErrorCode::NotFound, "behavior not found"};
    const FieldInfo* field = info->FindProperty(property);
    if (!field) return {ErrorCode::NotFound, "behavior property not found"};
    if (field->IsReadOnly()) return {ErrorCode::ReadOnly, "behavior property is read-only"};
    return field->set(*field, BehaviorInstance(id, behaviorIndex), value);
}

// ---- frame ----------------------------------------------------------------

void Scene::Update(float deltaSeconds) {
    m_updating = true;
    // Behaviors added during this loop start next frame.
    const usize count = m_behaviors.size();
    for (usize i = 0; i < count; ++i) {
        const BehaviorSlot s = m_behaviors[i];
        if (!s.alive || s.pendingRemove) continue;
        const ObjectRecord* rec = Resolve(s.owner);
        if (!rec || rec->pendingDestroy || !rec->active) continue;

        if (!s.started) {
            m_behaviors[i].started = true;
            if (s.info->onStart) s.info->onStart(s.info->userData, s.instance, ToC(this), s.owner.Pack());
            if (!m_behaviors[i].alive || m_behaviors[i].pendingRemove) continue;
        }
        if (s.info->onUpdate) s.info->onUpdate(s.info->userData, s.instance, ToC(this), s.owner.Pack(), deltaSeconds);
    }
    m_updating = false;
    FlushDeferred();
    UpdateTransforms();
}

void Scene::FlushDeferred() {
    std::vector<u32> removals;
    removals.swap(m_pendingBehaviorRemovals);
    for (u32 slot : removals) DestroyBehaviorSlot(slot);

    std::vector<ObjectId> destroys;
    destroys.swap(m_pendingDestroy);
    for (ObjectId id : destroys) DestroyImmediate(id);
}

void Scene::UpdateTransforms() {
    // Iterative depth-first walk: world = parentWorld * local.
    // TODO(perf): dirty flags + breadth-first SoA layout once profiling asks for it.
    m_transformStack.clear();
    for (ObjectId root = m_firstRoot; root.IsValid(); root = m_records[root.index].nextSibling)
        m_transformStack.emplace_back(root.index, nullptr);

    while (!m_transformStack.empty()) {
        const auto [index, parentWorld] = m_transformStack.back();
        m_transformStack.pop_back();
        ObjectRecord& rec = m_records[index];
        const Mat4 local = Mat4::FromTRS(rec.position, rec.rotation, rec.scale);
        rec.world = parentWorld ? *parentWorld * local : local;
        for (ObjectId child = rec.firstChild; child.IsValid(); child = m_records[child.index].nextSibling)
            m_transformStack.emplace_back(child.index, &rec.world);
    }
}

} // namespace wasp
