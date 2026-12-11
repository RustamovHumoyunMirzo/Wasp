// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
// Human-readable names for enums shared by reflection and TBA.
#include <Wasp3D/Reflection/Value.h>
#include <Wasp3D/TBA/Capability.h>

namespace wasp {

const char* ValueTypeName(ValueType type) {
    switch (type) {
    case ValueType::None: return "none";
    case ValueType::Bool: return "bool";
    case ValueType::Int: return "int";
    case ValueType::Float: return "float";
    case ValueType::Vec2: return "vec2";
    case ValueType::Vec3: return "vec3";
    case ValueType::Vec4: return "vec4";
    case ValueType::Quat: return "quat";
    case ValueType::Color: return "color";
    case ValueType::String: return "string";
    case ValueType::Object: return "object";
    }
    return "unknown";
}

const char* CapabilityName(Capabilities bit) {
    switch (bit) {
    case Capability::Transform: return "Transform";
    case Capability::Logic: return "Logic";
    case Capability::Camera: return "Camera";
    case Capability::Renderable: return "Renderable";
    case Capability::Physics: return "Physics";
    case Capability::Gui: return "Gui";
    case Capability::Text: return "Text";
    case Capability::Interactive: return "Interactive";
    case Capability::Audio: return "Audio";
    default: return bit >= Capability::UserFirst ? "User" : "Unknown";
    }
}

} // namespace wasp
