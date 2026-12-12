// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Wavefront OBJ reader (our own, no dependency): v / vt / vn / f, polygons are
// fan-triangulated, negative (relative) indices are supported, faces without
// normals get flat face normals. Groups, materials and other statements are
// ignored. Vertices are de-duplicated per (position, uv, normal) triple.
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/MeshAsset.h>

#include <string>
#include <string_view>

namespace wasp {

// On error, 'error' holds "line N: ..." and the Result points into it.
Result ParseObj(std::string_view text, MeshAsset& out, std::string& error);

} // namespace wasp
