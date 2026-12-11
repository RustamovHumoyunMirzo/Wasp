// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Reflection/TypeRegistry.h>
#include <Wasp3D/TBA/Behavior.h>

#include <memory>
#include <unordered_map>

namespace wasp {

class TypeRegistry;
class Scene;

// A registered behavior, whatever language implements it.
struct BehaviorInfo {
    std::string name;
    std::string language;
    Capabilities required = Capability::None;
    std::vector<const TypeInfo*> allowedTypes; // empty: any type with the required caps
    std::vector<FieldInfo> properties;
    u32 index = 0;

    void* userData = nullptr;
    WaspBehaviorCreateFn create = nullptr;
    WaspBehaviorDestroyFn destroy = nullptr;
    WaspBehaviorStartFn onStart = nullptr;
    WaspBehaviorUpdateFn onUpdate = nullptr;
    WaspBehaviorStartFn onDestroy = nullptr;

    const FieldInfo* FindProperty(std::string_view name) const;
};

// TBA rule: a behavior attaches to a type only if the type has every capability
// the behavior requires and, when the behavior lists allowed types, the type is
// (a subtype of) one of them. Checked at design time (editor) and at runtime.
WASP_API bool CanAttach(const BehaviorInfo& behavior, const TypeInfo& type);

template <class T>
class NativeBehaviorBuilder;

class WASP_API BehaviorRegistry : NonCopyable {
public:
    explicit BehaviorRegistry(const TypeRegistry& types);
    ~BehaviorRegistry();

    // C ABI path (scripting languages). Copies everything it needs from desc.
    Result Register(const WaspBehaviorDesc& desc, const BehaviorInfo** out = nullptr);

    // C++ path.
    template <class T>
    NativeBehaviorBuilder<T> RegisterNative(std::string_view name);

    const BehaviorInfo* Find(std::string_view name) const;
    const BehaviorInfo* At(u32 index) const { return index < m_behaviors.size() ? m_behaviors[index].get() : nullptr; }
    u32 Count() const { return static_cast<u32>(m_behaviors.size()); }

    // Behaviors that may attach to 'type': what the editor's "Add Behavior" menu lists.
    std::vector<const BehaviorInfo*> CompatibleWith(const TypeInfo& type) const;

    // Internal: adds a fully described behavior (used by both paths).
    Result Add(std::unique_ptr<BehaviorInfo> info, const BehaviorInfo** out);
    Result ResolveAllowedTypes(const char* const* names, u32 count, std::vector<const TypeInfo*>& out) const;

private:
    const TypeRegistry& m_types;
    std::vector<std::unique_ptr<BehaviorInfo>> m_behaviors;
    std::unordered_map<std::string, u32, StringHash, std::equal_to<>> m_byName;
};

// Builder for C++ behaviors. Generates the WaspBehaviorDesc-style callbacks.
template <class T>
class NativeBehaviorBuilder {
    static_assert(std::is_base_of_v<Behavior, T>, "native behaviors derive from wasp::Behavior");

public:
    NativeBehaviorBuilder(BehaviorRegistry& registry, std::string_view name) : m_registry(registry) {
        m_info = std::make_unique<BehaviorInfo>();
        m_info->name = name;
        m_info->language = "native";
        m_info->create = [](void*, WaspScene* scene, WaspObjectId owner) -> void* {
            T* behavior = new T();
            static_cast<Behavior*>(behavior)->m_owner = ObjectRef(reinterpret_cast<Scene*>(scene), ObjectId::Unpack(owner));
            return behavior;
        };
        m_info->destroy = [](void*, void* instance) { delete static_cast<T*>(instance); };
        m_info->onStart = [](void*, void* instance, WaspScene*, WaspObjectId) { static_cast<T*>(instance)->OnStart(); };
        m_info->onUpdate = [](void*, void* instance, WaspScene*, WaspObjectId, float dt) { static_cast<T*>(instance)->OnUpdate(dt); };
        m_info->onDestroy = [](void*, void* instance, WaspScene*, WaspObjectId) { static_cast<T*>(instance)->OnDestroy(); };
    }

    NativeBehaviorBuilder& Requires(Capabilities caps) {
        m_info->required |= caps;
        return *this;
    }

    NativeBehaviorBuilder& AllowOn(const char* typeName) {
        m_allowed.push_back(typeName);
        return *this;
    }

    template <auto Member>
    NativeBehaviorBuilder& Property(std::string_view name, std::string_view tooltip = {}, FieldFlags flags = FieldFlags::None) {
        using Traits = detail::MemberPointerTraits<Member>;
        static_assert(std::is_base_of_v<typename Traits::Class, T>, "property must be a member of the behavior");
        FieldInfo f;
        f.name = name;
        f.type = ValueTraits<std::remove_cvref_t<typename Traits::Type>>::kType;
        f.flags = flags;
        f.storage = FieldStorage::Behavior;
        f.get = &detail::GetMember<T, Member>;
        f.set = HasAny(flags, FieldFlags::ReadOnly) ? nullptr : &detail::SetMember<T, Member>;
        f.meta.tooltip = tooltip;
        m_info->properties.push_back(std::move(f));
        return *this;
    }

    Result Commit(const BehaviorInfo** out = nullptr) {
        WASP_TRY(m_registry.ResolveAllowedTypes(m_allowed.data(), static_cast<u32>(m_allowed.size()), m_info->allowedTypes));
        return m_registry.Add(std::move(m_info), out);
    }

private:
    BehaviorRegistry& m_registry;
    std::unique_ptr<BehaviorInfo> m_info;
    std::vector<const char*> m_allowed;
};

template <class T>
NativeBehaviorBuilder<T> BehaviorRegistry::RegisterNative(std::string_view name) {
    return NativeBehaviorBuilder<T>(*this, name);
}

} // namespace wasp
