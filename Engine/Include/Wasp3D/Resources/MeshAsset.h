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
};
static_assert(sizeof(MeshVertex) == 32);

struct MeshAsset {
    std::vector<MeshVertex> vertices;
    std::vector<u32> indices; // triangle list, counter-clockwise front faces
    f32 boundsMin[3] = {0, 0, 0};
    f32 boundsMax[3] = {0, 0, 0};

    void ComputeBounds();
};

} // namespace wasp
