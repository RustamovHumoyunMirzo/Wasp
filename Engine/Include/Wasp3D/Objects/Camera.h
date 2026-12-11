// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Scene/ObjectRef.h>

namespace wasp {

struct CameraData {
    f32 fovDegrees = 60.f;
    f32 nearPlane = 0.1f;
    f32 farPlane = 1000.f;
    bool orthographic = false;
    f32 orthoSize = 5.f;
    Color clearColor{0.08f, 0.08f, 0.1f, 1.f};
    i32 priority = 0; // higher renders later (on top)
};

class WASP_API Camera : public ObjectRef {
public:
    static constexpr const char* kTypeName = "Camera";
    using Data = CameraData;
    using ObjectRef::ObjectRef;

    Data& Native() const { return NativeAs<Data>(); }

    void SetPerspective(f32 fovDegrees, f32 nearPlane, f32 farPlane) const;
    Mat4 Projection(f32 aspect) const;
};

} // namespace wasp
