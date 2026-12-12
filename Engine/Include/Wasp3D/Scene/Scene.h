// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Scene: owns objects, their hierarchy, their typed native data and their
// behavior instances.
//
// Storage layout (TBA "the engine knows exactly what data belongs to what type"):
//   - m_records:  one ObjectRecord per object slot (common data + hierarchy);
//   - m_pools:    one dense pool per concrete type holding that type's native
//                 data struct contiguously (all CameraData together, ...), so
//                 systems iterate a type without touching unrelated objects;
//   - m_behaviors: behavior instance slots, updated in slot order.
// Handles are generational: a stale ObjectId never aliases a new object.
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Reflection/TypeInfo.h>
#include <Wasp3D/Scene/ObjectRecord.h>
#include <Wasp3D/Scene/ObjectRef.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <string_view>
#include <utility>
#include <vector>

namespace wasp {

class Engine;
struct BehaviorInfo;
struct PrefabAsset;

// Bookkeeping of one prefab instance, keyed by its root object.
struct PrefabInstanceInfo {
    std::string prefab;                        // normalized prefab path
    u32 handleIndex = 0, handleGeneration = 0; // ResourceHandle<PrefabAsset>
    std::shared_ptr<const PrefabAsset> synced; // the prefab data the instance was last built or synced from
    u32 revision = 0;                          // resource revision of 'synced'
};

class WASP_API Scene : NonCopyable {
public:
    Scene(Engine& engine, std::string_view name);
    ~Scene();

    Engine& GetEngine() const { return m_engine; }
    const std::string& Name() const { return m_name; }
    u32 ObjectCount() const { return m_aliveCount; }

    // ---- objects --------------------------------------------------------
    Result Create(const TypeInfo& type, std::string_view name, ObjectId parent, ObjectId& out);
    Result Create(std::string_view typeName, std::string_view name, ObjectId parent, ObjectId& out);

    template <class T>
    T Create(std::string_view name, ObjectRef parent = {}) {
        ObjectId id;
        if (!Create(T::kTypeName, name, parent.Id(), id).IsOk()) return T();
        return T(this, id);
    }

    ObjectRef Ref(ObjectId id) { return ObjectRef(this, id); }

    // Destroys the object and its children. Deferred to the end of the update
    // when called from a behavior.
    void Destroy(ObjectId id);
    bool IsAlive(ObjectId id) const;

    const ObjectRecord* Record(ObjectId id) const;
    ObjectRecord* Record(ObjectId id);
    void* NativeData(ObjectId id);
    const void* NativeData(ObjectId id) const;

    // ---- hierarchy (any object may parent any other; cycles are rejected) ----
    Result SetParent(ObjectId child, ObjectId parent);
    ObjectId FirstRoot() const { return m_firstRoot; }

    // ---- reflection -----------------------------------------------------
    Result GetField(ObjectId id, const FieldInfo& field, Value& out) const;
    Result SetField(ObjectId id, const FieldInfo& field, const Value& value);
    Result CallMethod(ObjectId id, const MethodInfo& method, std::span<const Value> args, Value& ret);

    // ---- behaviors ------------------------------------------------------
    Result AddBehavior(ObjectId id, const BehaviorInfo& behavior);
    Result RemoveBehavior(ObjectId id, u32 behaviorIndex);
    u32 BehaviorCount(ObjectId id) const;
    const BehaviorInfo* BehaviorAt(ObjectId id, u32 behaviorIndex) const;
    void* BehaviorInstance(ObjectId id, u32 behaviorIndex) const;
    Result GetBehaviorProperty(ObjectId id, u32 behaviorIndex, std::string_view property, Value& out) const;
    Result SetBehaviorProperty(ObjectId id, u32 behaviorIndex, std::string_view property, const Value& value);

    // ---- typed iteration ------------------------------------------------
    // Visits every object whose concrete type is exactly 'type', walking the
    // type's pool contiguously. fn(ObjectId, void* nativeData).
    template <class Fn>
    void ForEachOfType(const TypeInfo& type, Fn&& fn) {
        if (type.Index() >= m_pools.size()) return;
        Pool& pool = m_pools[type.Index()];
        for (u32 i = 0; i < pool.count; ++i) {
            const u32 owner = pool.owners[i];
            fn(ObjectId{owner, m_records[owner].generation}, pool.At(i));
        }
    }

    // ---- frame ----------------------------------------------------------
    // Starts new behaviors, updates behaviors, flushes deferred destruction,
    // then resolves world matrices.
    void Update(float deltaSeconds);
    void UpdateTransforms();

    // Prefab instances (<Wasp3D/Prefab/Prefab.h> has the operations).
    PrefabInstanceInfo* PrefabInstance(ObjectId root);
    const PrefabInstanceInfo* PrefabInstance(ObjectId root) const;
    void SetPrefabInstance(ObjectId root, PrefabInstanceInfo info);
    void ClearPrefabInstance(ObjectId root);
    // Roots of live instances, in creation order.
    std::vector<ObjectId> PrefabInstanceRoots() const;

private:
    struct Pool {
        const TypeInfo* type = nullptr;
        std::byte* data = nullptr;
        u32 count = 0;
        u32 capacity = 0;
        std::vector<u32> owners; // record index for each element

        void* At(u32 i) const { return data + usize(i) * type->Native().size; }
    };

    struct BehaviorSlot {
        const BehaviorInfo* info = nullptr;
        void* instance = nullptr;
        ObjectId owner;
        bool alive = false;
        bool started = false;
        bool pendingRemove = false;
    };

    ObjectRecord* Resolve(ObjectId id);
    const ObjectRecord* Resolve(ObjectId id) const;
    void* FieldData(ObjectId id, const FieldInfo& field) const;
    u32 PoolAllocate(const TypeInfo& type, u32 owner);
    void PoolRemove(const TypeInfo& type, u32 element);
    void Link(ObjectId child, ObjectId parent);
    void Unlink(ObjectId child);
    void DestroyImmediate(ObjectId id);
    void DestroyBehaviorSlot(u32 slot);
    void FlushDeferred();

    Engine& m_engine;
    std::string m_name;
    std::vector<ObjectRecord> m_records;
    std::vector<u32> m_freeRecords;
    std::vector<Pool> m_pools; // indexed by TypeInfo::Index()
    std::vector<BehaviorSlot> m_behaviors;
    std::vector<u32> m_freeBehaviors;
    std::vector<ObjectId> m_pendingDestroy;
    std::vector<u32> m_pendingBehaviorRemovals;
    std::vector<std::pair<u32, const Mat4*>> m_transformStack;
    std::unordered_map<ObjectId, PrefabInstanceInfo> m_prefabInstances;
    std::vector<ObjectId> m_prefabInstanceOrder;
    ObjectId m_firstRoot;
    ObjectId m_lastRoot;
    u32 m_aliveCount = 0;
    bool m_updating = false;
};

} // namespace wasp
