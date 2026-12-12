// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// What every backend draws for a MeshObject: its mesh, its material's texture
// and the final base color. Shared so all backends resolve resources the same way.
#include <Wasp3D/Objects/MeshObject.h>
#include <Wasp3D/Resources/ResourceManager.h>

namespace wasp {

struct ResolvedMesh {
    MeshHandle mesh;
    TextureHandle texture; // always a ready texture (white while the real one loads)
    Color color;           // object color x material base color
};

// False while the mesh is loading or if it failed (draw nothing). Materials and
// textures that are not ready yet fall back to white, so objects appear at once.
inline bool ResolveMeshObject(ResourceManager& resources, const MeshObjectData& data, ResolvedMesh& out) {
    out.mesh = resources.Request<MeshAsset>(data.mesh);
    if (!resources.Get(out.mesh)) return false;
    out.color = data.color;
    const MaterialAsset* material = resources.Get(resources.Request<MaterialAsset>(data.material));
    std::string_view texture;
    if (material) {
        out.color = {out.color.r * material->baseColor.r, out.color.g * material->baseColor.g, out.color.b * material->baseColor.b,
                     out.color.a * material->baseColor.a};
        texture = material->baseTexture;
    }
    out.texture = resources.Request<TextureAsset>(texture);
    if (!resources.Get(out.texture)) out.texture = resources.Request<TextureAsset>({}); // builtin:white
    return resources.Get(out.texture) != nullptr;
}

} // namespace wasp
