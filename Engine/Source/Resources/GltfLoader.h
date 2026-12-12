// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// glTF 2.0 mesh import (our own, ADR 0018): .gltf (JSON, with data: URIs or
// external buffers) and .glb (binary). Every triangle primitive of every mesh
// in the default scene is baked into one MeshAsset with its node's world
// transform applied. Materials, skins, morph targets and animation are ignored.
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/MeshAsset.h>

#include <functional>
#include <string>
#include <string_view>

namespace wasp {

// Reads an external buffer named by a URI relative to the glTF file (already
// percent-decoded). The resource manager confines it to the content directory.
using GltfFileReader = std::function<Result(std::string_view relativeUri, std::string& out)>;

// On error, 'error' holds the reason and the Result points into it.
Result ParseGltf(std::string_view data, const GltfFileReader& readFile, MeshAsset& out, std::string& error);

} // namespace wasp
