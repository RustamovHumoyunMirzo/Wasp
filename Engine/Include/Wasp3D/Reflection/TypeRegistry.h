// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Reflection/TypeBuilder.h>

#include <memory>
#include <new>
#include <unordered_map>

namespace wasp {

struct StringHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
};

// Owns every object TypeInfo. Types are registered at engine start-up (built-ins
// first, then native game modules), then Finalize() locks the registry and builds
// the flattened field/method tables. Parents must be registered before children.
class WASP_API TypeRegistry : NonCopyable {
public:
    TypeRegistry();
    ~TypeRegistry();

    // Data: the native data struct (void = none / inherit the parent's).
    // ParentData: the parent's data struct, which Data must derive from (single,
    // non-virtual inheritance) so inherited field accessors stay valid.
    template <class Data = void, class ParentData = void>
    TypeBuilder<Data> Register(std::string_view name, std::string_view parent = {}) {
        TypeInfo* type = CreateType(name, parent);
        if (!type) return TypeBuilder<Data>(nullptr);
        if constexpr (!std::is_void_v<Data>) {
            static_assert(!std::is_polymorphic_v<Data>, "native data must be plain data: no virtual functions");
            static_assert(std::is_default_constructible_v<Data> && std::is_move_constructible_v<Data>);
            if constexpr (!std::is_void_v<ParentData>) {
                static_assert(std::is_base_of_v<ParentData, Data>, "Data must derive from ParentData");
                if (!CheckParentLayout(type, sizeof(ParentData), BaseOffsetIsZero<Data, ParentData>())) return TypeBuilder<Data>(nullptr);
            } else if (!CheckParentLayout(type, 0, true)) {
                return TypeBuilder<Data>(nullptr);
            }
            type->m_native = NativeOps{
                static_cast<u32>(sizeof(Data)), static_cast<u32>(alignof(Data)),
                [](void* at) { ::new (at) Data(); },
                [](void* at) { static_cast<Data*>(at)->~Data(); },
                [](void* dst, void* src) {
                    ::new (dst) Data(std::move(*static_cast<Data*>(src)));
                    static_cast<Data*>(src)->~Data();
                }};
        } else if (type->m_parent) {
            type->m_native = type->m_parent->m_native; // adds caps/methods only
        }
        return TypeBuilder<Data>(type);
    }

    const TypeInfo* Find(std::string_view name) const;
    const TypeInfo* At(u32 index) const { return index < m_types.size() ? m_types[index].get() : nullptr; }
    u32 Count() const { return static_cast<u32>(m_types.size()); }

    Result Finalize();
    bool IsFinalized() const { return m_finalized; }

private:
    template <class D, class B>
    static bool BaseOffsetIsZero() {
        alignas(D) unsigned char storage[sizeof(D)];
        D* derived = reinterpret_cast<D*>(storage);
        return static_cast<void*>(static_cast<B*>(derived)) == static_cast<void*>(derived);
    }

    TypeInfo* CreateType(std::string_view name, std::string_view parent);
    bool CheckParentLayout(TypeInfo* type, usize parentDataSize, bool baseAtOffsetZero);

    std::vector<std::unique_ptr<TypeInfo>> m_types;
    std::unordered_map<std::string, u32, StringHash, std::equal_to<>> m_byName;
    bool m_finalized = false;
    bool m_failed = false;
};

} // namespace wasp
