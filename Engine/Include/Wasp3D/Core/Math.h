// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Minimal POD math used by the object model and the C ABI. These types are
// storage/interchange types; the TheForge backend converts to its vectormath
// types at the render boundary. Column-major matrices, right-handed, radians.
#include <Wasp3D/Core/Types.h>
#include <cmath>

namespace wasp {

struct Vec2 {
    f32 x = 0, y = 0;
    friend constexpr bool operator==(const Vec2&, const Vec2&) = default;
};

struct Vec3 {
    f32 x = 0, y = 0, z = 0;
    friend constexpr bool operator==(const Vec3&, const Vec3&) = default;
    constexpr Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator*(f32 s) const { return {x * s, y * s, z * s}; }
};

struct Vec4 {
    f32 x = 0, y = 0, z = 0, w = 0;
    friend constexpr bool operator==(const Vec4&, const Vec4&) = default;
};

struct Color {
    f32 r = 1, g = 1, b = 1, a = 1;
    friend constexpr bool operator==(const Color&, const Color&) = default;
};

struct Quat {
    f32 x = 0, y = 0, z = 0, w = 1;
    friend constexpr bool operator==(const Quat&, const Quat&) = default;

    static Quat FromAxisAngle(Vec3 axis, f32 radians) {
        const f32 len = std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
        if (len <= 0.f) return {};
        const f32 s = std::sin(radians * 0.5f) / len;
        return {axis.x * s, axis.y * s, axis.z * s, std::cos(radians * 0.5f)};
    }

    constexpr Quat operator*(const Quat& q) const {
        return {w * q.x + x * q.w + y * q.z - z * q.y,
                w * q.y - x * q.z + y * q.w + z * q.x,
                w * q.z + x * q.y - y * q.x + z * q.w,
                w * q.w - x * q.x - y * q.y - z * q.z};
    }

    Quat Normalized() const {
        const f32 len = std::sqrt(x * x + y * y + z * z + w * w);
        return len > 0.f ? Quat{x / len, y / len, z / len, w / len} : Quat{};
    }
};

struct Mat4 {
    f32 m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; // column-major

    static Mat4 Identity() { return {}; }

    static Mat4 FromTRS(const Vec3& t, const Quat& r, const Vec3& s) {
        const f32 xx = r.x * r.x, yy = r.y * r.y, zz = r.z * r.z;
        const f32 xy = r.x * r.y, xz = r.x * r.z, yz = r.y * r.z;
        const f32 wx = r.w * r.x, wy = r.w * r.y, wz = r.w * r.z;
        Mat4 out;
        out.m[0] = (1 - 2 * (yy + zz)) * s.x;
        out.m[1] = (2 * (xy + wz)) * s.x;
        out.m[2] = (2 * (xz - wy)) * s.x;
        out.m[3] = 0;
        out.m[4] = (2 * (xy - wz)) * s.y;
        out.m[5] = (1 - 2 * (xx + zz)) * s.y;
        out.m[6] = (2 * (yz + wx)) * s.y;
        out.m[7] = 0;
        out.m[8] = (2 * (xz + wy)) * s.z;
        out.m[9] = (2 * (yz - wx)) * s.z;
        out.m[10] = (1 - 2 * (xx + yy)) * s.z;
        out.m[11] = 0;
        out.m[12] = t.x;
        out.m[13] = t.y;
        out.m[14] = t.z;
        out.m[15] = 1;
        return out;
    }

    Mat4 operator*(const Mat4& b) const {
        Mat4 out;
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r) {
                f32 sum = 0;
                for (int k = 0; k < 4; ++k) sum += m[k * 4 + r] * b.m[c * 4 + k];
                out.m[c * 4 + r] = sum;
            }
        return out;
    }

    Vec3 Translation() const { return {m[12], m[13], m[14]}; }
};

} // namespace wasp
