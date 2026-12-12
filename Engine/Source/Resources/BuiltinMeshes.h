// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Resources/MeshAsset.h>

#include <string_view>

namespace wasp {

// "builtin:cube" (unit cube), "builtin:plane" (1x1, XZ, facing +Y),
// "builtin:sphere" (unit diameter). False for any other name.
bool MakeBuiltinMesh(std::string_view name, MeshAsset& out);

} // namespace wasp
