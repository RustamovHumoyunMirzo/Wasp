// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// CPU-side mesh data, shared by every render backend. Backends upload it once
// per (resource, revision) and keep their own GPU copy.
#include <Wasp3D/Core/Types.h>

#include <vector>

namespace wasp {

struct MeshVertex {
    f32 position[3];
    f32 normal[3];
    f32 uv[2];
    f32 tangent[4]; // xyz: tangent along +u; w: bitangent sign (+1/-1), for normal maps
    f32 uv1[2];     // second UV set (glTF TEXCOORD_1); a copy of 'uv' when the source has none
};
static_assert(sizeof(MeshVertex) == 56);

struct MeshAsset {
    std::vector<MeshVertex> vertices;
    std::vector<u32> indices; // triangle list, counter-clockwise front faces
    f32 boundsMin[3] = {0, 0, 0};
    f32 boundsMax[3] = {0, 0, 0};

    void ComputeBounds();
    // Per-vertex tangents from positions, normals and UVs, for the triangles
    // indices[firstIndex..] (vertices used only there). Degenerate UVs get any
    // tangent perpendicular to the normal.
    void ComputeTangents(usize firstIndex = 0);
};

} // namespace wasp
