// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// glTF 2.0 mesh import (our own, ADR 0018): .gltf (JSON, with data: URIs or
// external buffers) and .glb (binary). Every triangle primitive of every mesh
// in the default scene is baked into one MeshAsset with its node's world
// transform applied. Materials (base color factor and texture) are read on
// their own, for #material=K and #image=I resources and for prefabs. Skins,
// morph targets and animation are ignored.
#include <Wasp3D/Core/Math.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/MeshAsset.h>
#include <Wasp3D/Resources/ResourceManager.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace wasp {

// Reads an external buffer named by a URI relative to the glTF file (already
// percent-decoded). The resource manager confines it to the content directory.
using GltfFileReader = std::function<Result(std::string_view relativeUri, std::string& out)>;

// On error, 'error' holds the reason and the Result points into it.
// mesh < 0: the whole default scene baked into one mesh. mesh >= 0: only that
// glTF mesh, in its own space (no node transform), as prefabs use it.
// primitive >= 0 (with mesh >= 0): only that primitive of the mesh.
Result ParseGltf(std::string_view data, const GltfFileReader& readFile, MeshAsset& out, std::string& error, i32 mesh = -1,
                 i32 primitive = -1);

// A texture of a material: an image embedded in the file (image >= 0: buffer
// view or data: URI) or an external file (uri, percent-decoded, relative to
// the glTF file). Neither: no texture.
struct GltfTextureRef {
    i32 image = -1;
    std::string uri;
    TextureTransform transform; // texCoord and KHR_texture_transform
    bool IsSet() const { return image >= 0 || !uri.empty(); }
};
// A glTF metallic-roughness material, with glTF's defaults. Textures on UV
// sets past TEXCOORD_1 are left out. KHR_texture_basisu images are preferred
// over the plain source. The sampler is the base color
// texture's (else the first texture's that has one).
struct GltfMaterialInfo {
    Color baseColor{1.f, 1.f, 1.f, 1.f};
    GltfTextureRef baseTexture;
    f32 metallic = 1.f, roughness = 1.f;
    GltfTextureRef metallicRoughnessTexture;
    GltfTextureRef normalTexture;
    f32 normalScale = 1.f;
    GltfTextureRef occlusionTexture;
    f32 occlusionStrength = 1.f;
    Color emissive{0.f, 0.f, 0.f, 1.f}; // emissiveFactor x KHR_materials_emissive_strength
    GltfTextureRef emissiveTexture;
    AlphaMode alphaMode = AlphaMode::Opaque;
    f32 alphaCutoff = 0.5f;
    bool doubleSided = false;
    SamplerSettings sampler;
};
Result ParseGltfMaterial(std::string_view data, const GltfFileReader& readFile, i32 material, GltfMaterialInfo& out, std::string& error);

// The encoded bytes (PNG/JPEG) of image 'image', wherever the file keeps them.
Result ParseGltfImage(std::string_view data, const GltfFileReader& readFile, i32 image, std::string& out, std::string& error);

// The node hierarchy of the default scene, for building a prefab from the file.
struct GltfNodeInfo {
    std::string name;
    i32 parent = -1; // index into GltfSceneInfo::nodes; -1: a scene root
    Vec3 translation;
    Quat rotation;
    Vec3 scale{1.f, 1.f, 1.f};
    i32 mesh = -1; // glTF mesh index, or -1
};
struct GltfPrimitiveInfo {
    i32 index = 0;     // in the mesh's primitive list
    i32 material = -1; // -1: the glTF default material (white)
};
struct GltfMeshInfo {
    std::vector<GltfPrimitiveInfo> primitives; // triangle primitives only
};
struct GltfSceneInfo {
    std::vector<GltfNodeInfo> nodes;   // parents before children
    std::vector<GltfMeshInfo> meshes;  // every mesh of the file
    usize materialCount = 0;
    usize imageCount = 0;
};
Result ParseGltfScene(std::string_view data, const GltfFileReader& readFile, GltfSceneInfo& out, std::string& error);

} // namespace wasp
