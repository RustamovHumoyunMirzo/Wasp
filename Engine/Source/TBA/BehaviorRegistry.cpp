// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Core/Log.h>
#include <Wasp3D/TBA/BehaviorRegistry.h>

namespace wasp {
namespace {

// Adapters that let C-ABI property callbacks sit in a FieldInfo.
Result CPropertyGet(const FieldInfo& f, const void* instance, Value& out) {
    return Result(static_cast<ErrorCode>(f.cGet(f.userData, instance, &out)), "property getter failed");
}

Result CPropertySet(const FieldInfo& f, void* instance, const Value& in) {
    return Result(static_cast<ErrorCode>(f.cSet(f.userData, instance, &in)), "property setter failed");
}

} // namespace

const FieldInfo* BehaviorInfo::FindProperty(std::string_view propertyName) const {
    for (const FieldInfo& f : properties)
        if (f.name == propertyName) return &f;
    return nullptr;
}

bool CanAttach(const BehaviorInfo& behavior, const TypeInfo& type) {
    if (type.IsAbstract()) return false;
    if (!HasCapabilities(type.Caps(), behavior.required)) return false;
    if (behavior.allowedTypes.empty()) return true;
    for (const TypeInfo* allowed : behavior.allowedTypes)
        if (type.IsA(allowed)) return true;
    return false;
}

BehaviorRegistry::BehaviorRegistry(const TypeRegistry& types) : m_types(types) {}
BehaviorRegistry::~BehaviorRegistry() = default;

const BehaviorInfo* BehaviorRegistry::Find(std::string_view name) const {
    const auto it = m_byName.find(name);
    return it != m_byName.end() ? m_behaviors[it->second].get() : nullptr;
}

std::vector<const BehaviorInfo*> BehaviorRegistry::CompatibleWith(const TypeInfo& type) const {
    std::vector<const BehaviorInfo*> result;
    for (const auto& b : m_behaviors)
        if (CanAttach(*b, type)) result.push_back(b.get());
    return result;
}

Result BehaviorRegistry::ResolveAllowedTypes(const char* const* names, u32 count, std::vector<const TypeInfo*>& out) const {
    out.clear();
    for (u32 i = 0; i < count; ++i) {
        const TypeInfo* type = names[i] ? m_types.Find(names[i]) : nullptr;
        if (!type) {
            WASP_LOG_ERROR("Behavior allows unknown type '%s'", names[i] ? names[i] : "(null)");
            return {ErrorCode::NotFound, "behavior allows an unknown type"};
        }
        out.push_back(type);
    }
    return Result::Ok();
}

Result BehaviorRegistry::Add(std::unique_ptr<BehaviorInfo> info, const BehaviorInfo** out) {
    if (!info || info->name.empty()) return {ErrorCode::InvalidArgument, "behavior needs a name"};
    if (!info->create || !info->destroy) return {ErrorCode::InvalidArgument, "behavior needs create and destroy callbacks"};
    if (m_byName.contains(info->name)) {
        WASP_LOG_ERROR("Behavior '%s' is already registered", info->name.c_str());
        return {ErrorCode::AlreadyExists, "behavior already registered"};
    }
    info->index = static_cast<u32>(m_behaviors.size());
    m_byName.emplace(info->name, info->index);
    if (out) *out = info.get();
    m_behaviors.push_back(std::move(info));
    return Result::Ok();
}

Result BehaviorRegistry::Register(const WaspBehaviorDesc& desc, const BehaviorInfo** out) {
    if (!desc.name) return {ErrorCode::InvalidArgument, "behavior needs a name"};
    auto info = std::make_unique<BehaviorInfo>();
    info->name = desc.name;
    info->language = desc.language ? desc.language : "unknown";
    info->required = desc.requiredCaps;
    info->userData = desc.userData;
    info->create = desc.create;
    info->destroy = desc.destroy;
    info->onStart = desc.onStart;
    info->onUpdate = desc.onUpdate;
    info->onDestroy = desc.onDestroy;
    WASP_TRY(ResolveAllowedTypes(desc.allowedTypes, desc.allowedTypeCount, info->allowedTypes));

    for (u32 i = 0; i < desc.propertyCount; ++i) {
        const WaspPropertyDesc& p = desc.properties[i];
        if (!p.name || !p.get) return {ErrorCode::InvalidArgument, "behavior property needs a name and a getter"};
        FieldInfo f;
        f.name = p.name;
        f.type = static_cast<ValueType>(p.type);
        f.flags = static_cast<FieldFlags>(p.flags);
        f.storage = FieldStorage::Behavior;
        f.meta.tooltip = p.tooltip ? p.tooltip : "";
        f.userData = p.userData;
        f.cGet = p.get;
        f.cSet = p.set;
        f.get = &CPropertyGet;
        f.set = p.set ? &CPropertySet : nullptr;
        info->properties.push_back(std::move(f));
    }
    return Add(std::move(info), out);
}

} // namespace wasp
