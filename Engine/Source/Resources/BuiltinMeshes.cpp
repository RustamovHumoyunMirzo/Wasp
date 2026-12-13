// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "BuiltinMeshes.h"

#include <cmath>
#include <numbers>

namespace wasp {
namespace {

void AddQuad(MeshAsset& mesh, const f32 n[3], const f32 u[3], const f32 v[3]) {
    // Face centered at n * 0.5 spanning u and v (unit cube); counter-clockwise seen from outside.
    const u32 base = static_cast<u32>(mesh.vertices.size());
    const f32 corners[4][2] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
    for (const auto& c : corners) {
        MeshVertex vert{};
        for (int i = 0; i < 3; ++i) {
            vert.position[i] = n[i] * 0.5f + u[i] * c[0] + v[i] * c[1];
            vert.normal[i] = n[i];
        }
        vert.uv[0] = c[0] + 0.5f;
        vert.uv[1] = 0.5f - c[1];
        vert.uv1[0] = vert.uv[0], vert.uv1[1] = vert.uv[1];
        mesh.vertices.push_back(vert);
    }
    for (u32 i : {0u, 1u, 2u, 0u, 2u, 3u}) mesh.indices.push_back(base + i);
}

void MakeCube(MeshAsset& mesh) {
    // n, u, v with u x v = n so every face winds counter-clockwise from outside.
    const f32 faces[6][3][3] = {
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}}, {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
    };
    for (const auto& f : faces) AddQuad(mesh, f[0], f[1], f[2]);
}

void MakePlane(MeshAsset& mesh) {
    const f32 n[3] = {0, 1, 0}, u[3] = {1, 0, 0}, v[3] = {0, 0, -1};
    AddQuad(mesh, n, u, v);
    for (MeshVertex& vert : mesh.vertices) vert.position[1] = 0.f;
}

void MakeSphere(MeshAsset& mesh, u32 slices = 32, u32 stacks = 16) {
    const f32 pi = std::numbers::pi_v<f32>;
    for (u32 stack = 0; stack <= stacks; ++stack) {
        const f32 phi = pi * f32(stack) / f32(stacks);
        for (u32 slice = 0; slice <= slices; ++slice) {
            const f32 theta = 2.f * pi * f32(slice) / f32(slices);
            const f32 n[3] = {std::sin(phi) * std::cos(theta), std::cos(phi), -std::sin(phi) * std::sin(theta)};
            const f32 u = f32(slice) / f32(slices), v = f32(stack) / f32(stacks);
            mesh.vertices.push_back({{n[0] * 0.5f, n[1] * 0.5f, n[2] * 0.5f}, {n[0], n[1], n[2]}, {u, v}, {1.f, 0.f, 0.f, 1.f}, {u, v}}); // tangents computed below
        }
    }
    const u32 row = slices + 1;
    for (u32 stack = 0; stack < stacks; ++stack)
        for (u32 slice = 0; slice < slices; ++slice) {
            const u32 a = stack * row + slice, b = a + row, c = a + 1, d = b + 1;
            for (u32 i : {a, b, c, c, b, d}) mesh.indices.push_back(i);
        }
}

} // namespace

bool MakeBuiltinMesh(std::string_view name, MeshAsset& out) {
    out = {};
    if (name == "builtin:cube") MakeCube(out);
    else if (name == "builtin:plane") MakePlane(out);
    else if (name == "builtin:sphere") MakeSphere(out);
    else return false;
    out.ComputeTangents();
    out.ComputeBounds();
    return true;
}

} // namespace wasp
