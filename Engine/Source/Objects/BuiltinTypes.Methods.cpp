// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
// Native API of the built-in object types (the methods behind reflection).
#include <Wasp3D/Objects/BuiltinTypes.h>

#include <cmath>
#include <numbers>

namespace wasp {

void Camera::SetPerspective(f32 fovDegrees, f32 nearPlane, f32 farPlane) const {
    Data& d = Native();
    d.orthographic = false;
    d.fovDegrees = fovDegrees;
    d.nearPlane = nearPlane;
    d.farPlane = farPlane;
}

Mat4 Camera::Projection(f32 aspect) const {
    // Right-handed, depth 0..1 (D3D12/Vulkan/Metal convention), reverse-Z not applied here.
    const Data& d = Native();
    Mat4 p;
    for (f32& v : p.m) v = 0.f;
    if (d.orthographic) {
        const f32 h = d.orthoSize, w = h * aspect;
        p.m[0] = 1.f / w;
        p.m[5] = 1.f / h;
        p.m[10] = 1.f / (d.nearPlane - d.farPlane);
        p.m[14] = d.nearPlane / (d.nearPlane - d.farPlane);
        p.m[15] = 1.f;
    } else {
        const f32 f = 1.f / std::tan(d.fovDegrees * std::numbers::pi_v<f32> / 360.f);
        p.m[0] = f / aspect;
        p.m[5] = f;
        p.m[10] = d.farPlane / (d.nearPlane - d.farPlane);
        p.m[11] = -1.f;
        p.m[14] = d.nearPlane * d.farPlane / (d.nearPlane - d.farPlane);
    }
    return p;
}

bool Button::Click() const {
    Data& d = Native();
    if (!d.interactable) return false;
    ++d.clickCount;
    return true;
}

void AudioEmitter::Play() const { Native().playing = true; }
void AudioEmitter::Stop() const { Native().playing = false; }

} // namespace wasp
