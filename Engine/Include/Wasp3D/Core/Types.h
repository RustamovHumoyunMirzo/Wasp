// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <wasp/wasp_platform.h>

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace wasp {

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i8 = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;
using f32 = float;
using f64 = double;
using usize = std::size_t;

// Non-copyable, non-movable base for engine systems that own resources.
class NonCopyable {
protected:
    NonCopyable() = default;
    ~NonCopyable() = default;

public:
    NonCopyable(const NonCopyable&) = delete;
    NonCopyable& operator=(const NonCopyable&) = delete;
    NonCopyable(NonCopyable&&) = delete;
    NonCopyable& operator=(NonCopyable&&) = delete;
};

// Type-safe bit flags for enum classes: opt in with WASP_ENUM_FLAGS(MyEnum).
#define WASP_ENUM_FLAGS(E)                                                                       \
    constexpr E operator|(E a, E b) { return E(std::underlying_type_t<E>(a) | std::underlying_type_t<E>(b)); } \
    constexpr E operator&(E a, E b) { return E(std::underlying_type_t<E>(a) & std::underlying_type_t<E>(b)); } \
    constexpr E operator~(E a) { return E(~std::underlying_type_t<E>(a)); }                     \
    constexpr E& operator|=(E& a, E b) { return a = a | b; }                                     \
    constexpr E& operator&=(E& a, E b) { return a = a & b; }                                     \
    constexpr bool HasAny(E a, E b) { return std::underlying_type_t<E>(a & b) != 0; }            \
    constexpr bool HasAll(E a, E b) { return (a & b) == b; }

} // namespace wasp
