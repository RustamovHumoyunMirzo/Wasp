// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Registration of the engine's built-in TBA object types. Adding a built-in
// type = header + .cpp in Objects/ + one line in RegisterBuiltinTypes().
#include <Wasp3D/Objects/AudioEmitter.h>
#include <Wasp3D/Objects/Button.h>
#include <Wasp3D/Objects/Camera.h>
#include <Wasp3D/Objects/EmptyObject.h>
#include <Wasp3D/Objects/GuiElement.h>
#include <Wasp3D/Objects/GuiText.h>
#include <Wasp3D/Objects/MeshObject.h>

namespace wasp {

class TypeRegistry;

WASP_API void RegisterBuiltinTypes(TypeRegistry& types);

} // namespace wasp
