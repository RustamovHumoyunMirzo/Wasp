// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Core/Types.h>
#include <functional>

namespace wasp {

// Generational handle to a scene object. Packs to the 64-bit WaspObjectId of the
// C ABI: low 32 bits = slot index, high 32 bits = generation (never 0 when valid).
struct ObjectId {
    u32 index = 0;
    u32 generation = 0;

    constexpr bool IsValid() const { return generation != 0; }
    constexpr u64 Pack() const { return (u64(generation) << 32) | u64(index); }
    static constexpr ObjectId Unpack(u64 packed) { return {u32(packed & 0xffffffffu), u32(packed >> 32)}; }
    static constexpr ObjectId Invalid() { return {}; }

    friend constexpr bool operator==(ObjectId, ObjectId) = default;
};

} // namespace wasp

template <>
struct std::hash<wasp::ObjectId> {
    std::size_t operator()(wasp::ObjectId id) const noexcept { return std::hash<wasp::u64>{}(id.Pack()); }
};
