// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Scene/ObjectRef.h>

namespace wasp {

struct MeshObjectData {
    std::string mesh;     // asset path, resolved by the resource system (M2)
    std::string material; // asset path
    bool visible = true;
    bool castShadows = true;
    bool receiveShadows = true;
};

class WASP_API MeshObject : public ObjectRef {
public:
    static constexpr const char* kTypeName = "MeshObject";
    using Data = MeshObjectData;
    using ObjectRef::ObjectRef;

    Data& Native() const { return NativeAs<Data>(); }

    bool IsVisible() const { return Native().visible; }
    void SetVisible(bool visible) const { Native().visible = visible; }
};

} // namespace wasp
