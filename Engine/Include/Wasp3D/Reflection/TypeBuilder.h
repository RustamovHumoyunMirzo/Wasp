// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Compile-time helpers that turn member pointers and member functions into
// reflection entries with zero hand-written glue:
//
//   types.Register<CameraData>("Camera", "Object")
//       .Caps(Capability::Camera)
//       .Field<&CameraData::fovDegrees>("fov").Range(1.f, 179.f).Tooltip("Vertical field of view")
//       .Method<&Camera::SetPerspective>("setPerspective", {"fov", "near", "far"});
//
// Fields bind to the native data struct; methods bind to the typed wrapper class
// (Camera : ObjectRef). See Docs/Guides/AddingAnObjectType.md.
#include <Wasp3D/Reflection/TypeInfo.h>
#include <Wasp3D/Scene/ObjectRef.h>

#include <algorithm>
#include <initializer_list>
#include <tuple>
#include <utility>

namespace wasp {
namespace detail {

template <auto Member>
struct MemberPointerTraits;
template <class C, class M, M C::*P>
struct MemberPointerTraits<P> {
    using Class = C;
    using Type = M;
};

template <class Obj, auto Member>
Result GetMember(const FieldInfo&, const void* data, Value& out) {
    out = Value::Of(static_cast<const Obj*>(data)->*Member);
    return Result::Ok();
}

template <class Obj, auto Member>
Result SetMember(const FieldInfo& field, void* data, const Value& in) {
    using M = typename MemberPointerTraits<Member>::Type;
    M value{};
    if (!in.Get(value)) return {ErrorCode::TypeMismatch, "value type does not match field type"};
    if constexpr (std::is_arithmetic_v<M> && !std::is_same_v<M, bool>) {
        if (field.meta.min < field.meta.max)
            value = std::clamp(value, static_cast<M>(field.meta.min), static_cast<M>(field.meta.max));
    }
    static_cast<Obj*>(data)->*Member = std::move(value);
    return Result::Ok();
}

template <class R>
constexpr ValueType ValueTypeOf() {
    if constexpr (std::is_void_v<R>) return ValueType::None;
    else return ValueTraits<std::remove_cvref_t<R>>::kType;
}

template <class Class, class R, class... A>
struct MethodInvoker {
    template <class Fn>
    static Result Invoke(Fn fn, ObjectRef self, std::span<const Value> args, Value& ret) {
        if (args.size() != sizeof...(A)) return {ErrorCode::InvalidArgument, "wrong number of arguments"};
        return [&]<std::size_t... I>(std::index_sequence<I...>) -> Result {
            std::tuple<std::remove_cvref_t<A>...> values;
            const bool ok = (true && ... && args[I].Get(std::get<I>(values)));
            if (!ok) return {ErrorCode::TypeMismatch, "argument type mismatch"};
            Class object(self.GetScene(), self.Id());
            if constexpr (std::is_void_v<R>) {
                (object.*fn)(std::get<I>(values)...);
                ret = Value();
            } else {
                ret = Value::Of((object.*fn)(std::get<I>(values)...));
            }
            return Result::Ok();
        }(std::index_sequence_for<A...>{});
    }
    static std::vector<ParamInfo> Params(std::initializer_list<const char*> names) {
        std::vector<ParamInfo> params;
        const ValueType types[] = {ValueType::None, ValueTypeOf<A>()...};
        auto it = names.begin();
        for (std::size_t i = 0; i < sizeof...(A); ++i) {
            ParamInfo p;
            p.name = it != names.end() ? *it++ : "arg" + std::to_string(i);
            p.type = types[i + 1];
            params.push_back(std::move(p));
        }
        return params;
    }
};

template <auto Fn>
struct MethodTraits;
template <class C, class R, class... A, R (C::*F)(A...)>
struct MethodTraits<F> : MethodInvoker<C, R, A...> {
    using Class = C;
    using Ret = R;
};
template <class C, class R, class... A, R (C::*F)(A...) const>
struct MethodTraits<F> : MethodInvoker<C, R, A...> {
    using Class = C;
    using Ret = R;
};

template <auto Fn>
Result InvokeMethod(const MethodInfo&, ObjectRef self, std::span<const Value> args, Value& ret) {
    return MethodTraits<Fn>::Invoke(Fn, self, args, ret);
}

} // namespace detail

template <class Data>
class TypeBuilder {
public:
    explicit TypeBuilder(TypeInfo* type) : m_type(type) {}

    bool IsValid() const { return m_type != nullptr; }
    const TypeInfo* Get() const { return m_type; }

    TypeBuilder& Caps(Capabilities caps) {
        if (m_type) m_type->m_caps |= caps;
        return *this;
    }

    TypeBuilder& Abstract() {
        if (m_type) m_type->m_abstract = true;
        return *this;
    }

    // Fields of this type live in the ObjectRecord rather than a typed pool.
    // Used only by the root "Object" type.
    TypeBuilder& CommonStorage() {
        if (m_type) {
            m_type->m_storage = FieldStorage::Common;
            m_type->m_native = {};
        }
        return *this;
    }

    template <auto Member>
    TypeBuilder& Field(std::string_view name, FieldFlags flags = FieldFlags::None) {
        static_assert(!std::is_void_v<Data>, "type has no native data to reflect");
        using Traits = detail::MemberPointerTraits<Member>;
        static_assert(std::is_base_of_v<typename Traits::Class, Data>, "member does not belong to this type's data");
        if (!m_type) return *this;
        FieldInfo f;
        f.name = name;
        f.type = ValueTraits<std::remove_cvref_t<typename Traits::Type>>::kType;
        f.flags = flags;
        f.storage = m_type->m_storage;
        f.get = &detail::GetMember<Data, Member>;
        f.set = HasAny(flags, FieldFlags::ReadOnly) ? nullptr : &detail::SetMember<Data, Member>;
        f.owner = m_type;
        m_type->m_fields.push_back(std::move(f));
        m_last = Last::Field;
        return *this;
    }

    // Applies to the last added field.
    TypeBuilder& Range(f32 min, f32 max) {
        if (m_type && m_last == Last::Field) {
            m_type->m_fields.back().meta.min = min;
            m_type->m_fields.back().meta.max = max;
        }
        return *this;
    }

    // Applies to the last added field.
    TypeBuilder& Tooltip(std::string_view text) {
        if (m_type && m_last == Last::Field) m_type->m_fields.back().meta.tooltip = text;
        return *this;
    }

    // Applies to the last added field.
    TypeBuilder& Category(std::string_view text) {
        if (m_type && m_last == Last::Field) m_type->m_fields.back().meta.category = text;
        return *this;
    }

    // Binds a member function of the typed wrapper (e.g. &AudioEmitter::Play).
    template <auto Fn>
    TypeBuilder& Method(std::string_view name, std::initializer_list<const char*> paramNames = {},
                        FieldFlags flags = FieldFlags::None) {
        using Traits = detail::MethodTraits<Fn>;
        static_assert(std::is_base_of_v<ObjectRef, typename Traits::Class>, "methods bind to ObjectRef wrappers");
        if (!m_type) return *this;
        MethodInfo m;
        m.name = name;
        m.returnType = detail::ValueTypeOf<typename Traits::Ret>();
        m.params = Traits::Params(paramNames);
        m.invoke = &detail::InvokeMethod<Fn>;
        m.flags = flags;
        m.owner = m_type;
        m_type->m_methods.push_back(std::move(m));
        m_last = Last::Method;
        return *this;
    }

private:
    enum class Last { None, Field, Method };
    TypeInfo* m_type = nullptr;
    Last m_last = Last::None;
};

} // namespace wasp
