// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Value: the one dynamic value type shared by reflection, the editor and every
// scripting language. It IS a WaspValue (same layout), so it crosses the C ABI
// by pointer without conversion.
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Handle.h>
#include <Wasp3D/Core/Math.h>
#include <wasp/wasp.h>

#include <string>
#include <string_view>
#include <type_traits>

namespace wasp {

enum class ValueType : int {
    None = WASP_VALUE_NONE,
    Bool = WASP_VALUE_BOOL,
    Int = WASP_VALUE_INT,
    Float = WASP_VALUE_FLOAT,
    Vec2 = WASP_VALUE_VEC2,
    Vec3 = WASP_VALUE_VEC3,
    Vec4 = WASP_VALUE_VEC4,
    Quat = WASP_VALUE_QUAT,
    Color = WASP_VALUE_COLOR,
    String = WASP_VALUE_STRING,
    Object = WASP_VALUE_OBJECT,
};

WASP_API const char* ValueTypeName(ValueType type);

template <class T>
struct ValueTraits; // specialized below for every reflectable native type

struct Value : WaspValue {
    Value() {
        type = WASP_VALUE_NONE;
        as.integer = 0;
    }

    template <class T>
    static Value Of(const T& v) {
        return ValueTraits<std::remove_cvref_t<T>>::To(v);
    }

    // Converts into a native type. Int -> Float is allowed (scripts often pass
    // integer literals); everything else must match exactly.
    template <class T>
    bool Get(T& out) const {
        return ValueTraits<T>::From(*this, out);
    }

    ValueType Type() const { return static_cast<ValueType>(type); }
    bool IsNone() const { return type == WASP_VALUE_NONE; }

    static Value Make(ValueType t) {
        Value v;
        v.type = static_cast<WaspValueType>(t);
        return v;
    }
};
static_assert(sizeof(Value) == sizeof(WaspValue), "Value must stay layout-compatible with WaspValue");

inline Value* AsValue(WaspValue* v) { return static_cast<Value*>(v); }
inline const Value* AsValue(const WaspValue* v) { return static_cast<const Value*>(v); }

// ---- traits --------------------------------------------------------------

template <>
struct ValueTraits<bool> {
    static constexpr ValueType kType = ValueType::Bool;
    static Value To(bool v) { Value r = Value::Make(kType); r.as.boolean = v ? 1 : 0; return r; }
    static bool From(const Value& v, bool& out) {
        if (v.Type() != kType) return false;
        out = v.as.boolean != 0;
        return true;
    }
};

template <class I>
    requires(std::is_integral_v<I> && !std::is_same_v<I, bool>)
struct ValueTraits<I> {
    static constexpr ValueType kType = ValueType::Int;
    static Value To(I v) { Value r = Value::Make(kType); r.as.integer = static_cast<int64_t>(v); return r; }
    static bool From(const Value& v, I& out) {
        if (v.Type() != kType) return false;
        out = static_cast<I>(v.as.integer);
        return true;
    }
};

template <class F>
    requires std::is_floating_point_v<F>
struct ValueTraits<F> {
    static constexpr ValueType kType = ValueType::Float;
    static Value To(F v) { Value r = Value::Make(kType); r.as.number = static_cast<double>(v); return r; }
    static bool From(const Value& v, F& out) {
        if (v.Type() == ValueType::Float) { out = static_cast<F>(v.as.number); return true; }
        if (v.Type() == ValueType::Int) { out = static_cast<F>(v.as.integer); return true; }
        return false;
    }
};

namespace detail {
template <class T, ValueType VT, int N>
struct VectorTraits {
    static constexpr ValueType kType = VT;
    static_assert(sizeof(T) == sizeof(float) * N);
    static Value To(const T& v) {
        Value r = Value::Make(kType);
        const float* src = reinterpret_cast<const float*>(&v);
        for (int i = 0; i < 4; ++i) r.as.vec[i] = i < N ? src[i] : 0.f;
        return r;
    }
    static bool From(const Value& v, T& out) {
        if (v.Type() != kType) return false;
        float* dst = reinterpret_cast<float*>(&out);
        for (int i = 0; i < N; ++i) dst[i] = v.as.vec[i];
        return true;
    }
};
} // namespace detail

template <> struct ValueTraits<Vec2> : detail::VectorTraits<Vec2, ValueType::Vec2, 2> {};
template <> struct ValueTraits<Vec3> : detail::VectorTraits<Vec3, ValueType::Vec3, 3> {};
template <> struct ValueTraits<Vec4> : detail::VectorTraits<Vec4, ValueType::Vec4, 4> {};
template <> struct ValueTraits<Quat> : detail::VectorTraits<Quat, ValueType::Quat, 4> {};
template <> struct ValueTraits<Color> : detail::VectorTraits<Color, ValueType::Color, 4> {};

// Strings are returned as a view into the native std::string: valid until the
// owning object is modified or destroyed.
template <>
struct ValueTraits<std::string> {
    static constexpr ValueType kType = ValueType::String;
    static Value To(const std::string& v) {
        Value r = Value::Make(kType);
        r.as.string = {v.data(), v.size()};
        return r;
    }
    static bool From(const Value& v, std::string& out) {
        if (v.Type() != kType) return false;
        out.assign(v.as.string.data ? v.as.string.data : "", v.as.string.length);
        return true;
    }
};

template <>
struct ValueTraits<std::string_view> {
    static constexpr ValueType kType = ValueType::String;
    static Value To(std::string_view v) {
        Value r = Value::Make(kType);
        r.as.string = {v.data(), v.size()};
        return r;
    }
    static bool From(const Value& v, std::string_view& out) {
        if (v.Type() != kType) return false;
        out = {v.as.string.data ? v.as.string.data : "", v.as.string.length};
        return true;
    }
};

template <>
struct ValueTraits<ObjectId> {
    static constexpr ValueType kType = ValueType::Object;
    static Value To(ObjectId v) { Value r = Value::Make(kType); r.as.object = v.Pack(); return r; }
    static bool From(const Value& v, ObjectId& out) {
        if (v.Type() != kType) return false;
        out = ObjectId::Unpack(v.as.object);
        return true;
    }
};

template <>
struct ValueTraits<void> {
    static constexpr ValueType kType = ValueType::None;
};

} // namespace wasp
