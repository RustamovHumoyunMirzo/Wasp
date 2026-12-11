// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Reflection/TypeRegistry.h>

namespace wasp {

bool TypeInfo::IsA(const TypeInfo* base) const {
    for (const TypeInfo* t = this; t; t = t->m_parent)
        if (t == base) return true;
    return false;
}

const FieldInfo* TypeInfo::FindField(std::string_view name) const {
    for (const FieldInfo* f : m_allFields)
        if (f->name == name) return f;
    return nullptr;
}

const MethodInfo* TypeInfo::FindMethod(std::string_view name) const {
    for (const MethodInfo* m : m_allMethods)
        if (m->name == name) return m;
    return nullptr;
}

TypeRegistry::TypeRegistry() = default;
TypeRegistry::~TypeRegistry() = default;

const TypeInfo* TypeRegistry::Find(std::string_view name) const {
    const auto it = m_byName.find(name);
    return it != m_byName.end() ? m_types[it->second].get() : nullptr;
}

TypeInfo* TypeRegistry::CreateType(std::string_view name, std::string_view parent) {
    const std::string nameStr(name);
    if (m_finalized) {
        WASP_LOG_ERROR("Type '%s' registered after the type registry was finalized", nameStr.c_str());
        m_failed = true;
        return nullptr;
    }
    if (name.empty() || m_byName.contains(name)) {
        WASP_LOG_ERROR("Type name '%s' is empty or already registered", nameStr.c_str());
        m_failed = true;
        return nullptr;
    }
    const TypeInfo* parentType = nullptr;
    if (!parent.empty()) {
        parentType = Find(parent);
        if (!parentType) {
            WASP_LOG_ERROR("Type '%s': parent '%.*s' is not registered (register parents first)", nameStr.c_str(),
                           static_cast<int>(parent.size()), parent.data());
            m_failed = true;
            return nullptr;
        }
    }

    auto type = std::make_unique<TypeInfo>();
    type->m_name = nameStr;
    type->m_index = static_cast<u32>(m_types.size());
    type->m_parent = parentType;
    type->m_caps = parentType ? parentType->m_caps : Capability::None;
    TypeInfo* raw = type.get();
    m_byName.emplace(nameStr, raw->m_index);
    m_types.push_back(std::move(type));
    return raw;
}

bool TypeRegistry::CheckParentLayout(TypeInfo* type, usize parentDataSize, bool baseAtOffsetZero) {
    const TypeInfo* parent = type->m_parent;
    const usize expected = parent ? parent->m_native.size : 0;
    if (expected != parentDataSize || !baseAtOffsetZero) {
        WASP_LOG_ERROR("Type '%s': native data must derive (single, non-virtual) from the parent type's data struct",
                       type->m_name.c_str());
        m_failed = true;
        return false;
    }
    return true;
}

Result TypeRegistry::Finalize() {
    if (m_failed) return {ErrorCode::InvalidArgument, "type registration failed; see log"};
    // Parents are always registered before children, so one forward pass suffices.
    for (auto& type : m_types) {
        if (const TypeInfo* parent = type->m_parent) {
            type->m_allFields = parent->m_allFields;
            type->m_allMethods = parent->m_allMethods;
        }
        for (const FieldInfo& f : type->m_fields) {
            if (type->FindField(f.name)) {
                WASP_LOG_ERROR("Type '%s': field '%s' hides an inherited field", type->m_name.c_str(), f.name.c_str());
                return {ErrorCode::AlreadyExists, "duplicate field name in type hierarchy"};
            }
            type->m_allFields.push_back(&f);
        }
        for (const MethodInfo& m : type->m_methods) {
            if (type->FindMethod(m.name)) {
                WASP_LOG_ERROR("Type '%s': method '%s' hides an inherited method", type->m_name.c_str(), m.name.c_str());
                return {ErrorCode::AlreadyExists, "duplicate method name in type hierarchy"};
            }
            type->m_allMethods.push_back(&m);
        }
    }
    m_finalized = true;
    return Result::Ok();
}

} // namespace wasp
