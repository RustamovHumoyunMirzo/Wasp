// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Scene/ObjectRef.h>

namespace wasp {

struct MeshObjectData {
    std::string mesh;     // ResourceManager path: "Meshes/crate.obj" (content directory) or a
                          // built-in: "builtin:cube" (default when empty), "builtin:plane", "builtin:sphere"
    std::string material; // ResourceManager path to a .wmat (empty: builtin:default, white)
    Color color{0.8f, 0.8f, 0.8f, 1.f}; // multiplied by the material base color and texture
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
