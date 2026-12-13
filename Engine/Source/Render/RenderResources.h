// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// What every backend draws for a MeshObject: its mesh, its material's textures
// and parameters, and the final base color. Shared so all backends resolve
// resources the same way.
#include <Wasp3D/Objects/MeshObject.h>
#include <Wasp3D/Resources/ResourceManager.h>

namespace wasp {

// Texture slots of the PBR material, in shader order.
enum MaterialMap : u32 { kMapBase, kMapMetallicRoughness, kMapNormal, kMapOcclusion, kMapEmissive, kMapCount };

struct ResolvedMesh {
    MeshHandle mesh;
    TextureHandle maps[kMapCount]; // always ready: white (normal: flat) while the real ones load
    Color color;                   // object color x material base color
    MaterialAsset params;          // the material's numbers (texture paths unused here)
};

inline bool IsColorMap(u32 map) { return map == kMapBase || map == kMapEmissive; }

// False while the mesh is loading or if it failed (draw nothing). Materials and
// textures that are not ready yet fall back to defaults, so objects appear at once.
inline bool ResolveMeshObject(ResourceManager& resources, const MeshObjectData& data, ResolvedMesh& out) {
    out.mesh = resources.Request<MeshAsset>(data.mesh);
    if (!resources.Get(out.mesh)) return false;
    out.color = data.color;
    const MaterialAsset* material = resources.Get(resources.Request<MaterialAsset>(data.material));
    static const MaterialAsset kDefaults;
    const MaterialAsset& m = material ? *material : kDefaults;
    out.color = {out.color.r * m.baseColor.r, out.color.g * m.baseColor.g, out.color.b * m.baseColor.b, out.color.a * m.baseColor.a};
    out.params.metallic = m.metallic;
    out.params.roughness = m.roughness;
    out.params.normalScale = m.normalScale;
    out.params.occlusionStrength = m.occlusionStrength;
    out.params.emissive = m.emissive;
    out.params.alphaMode = m.alphaMode;
    out.params.alphaCutoff = m.alphaCutoff;
    out.params.doubleSided = m.doubleSided;
    out.params.sampler = m.sampler;
    out.params.baseTransform = m.baseTransform;
    out.params.metallicRoughnessTransform = m.metallicRoughnessTransform;
    out.params.normalTransform = m.normalTransform;
    out.params.occlusionTransform = m.occlusionTransform;
    out.params.emissiveTransform = m.emissiveTransform;
    const std::string* paths[kMapCount] = {&m.baseTexture, &m.metallicRoughnessTexture, &m.normalTexture, &m.occlusionTexture, &m.emissiveTexture};
    for (u32 i = 0; i < kMapCount; ++i) {
        const std::string_view fallback = i == kMapNormal ? "builtin:normal" : "builtin:white";
        TextureHandle h = paths[i]->empty() ? TextureHandle{} : resources.Request<TextureAsset>(*paths[i]);
        if (!h.IsValid() || !resources.Get(h)) h = resources.Request<TextureAsset>(fallback);
        out.maps[i] = h;
        if (!resources.Get(h)) return false; // built-ins are always ready; defensive
    }
    return true;
}

} // namespace wasp
