// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
// Reflection registration of the built-in TBA object types.
//
// Hierarchy and capabilities (caps accumulate down the hierarchy):
//   Object (abstract)        Transform           name, active, position, rotation, scale
//   ├─ EmptyObject           + Logic
//   ├─ Camera                + Camera
//   ├─ MeshObject            + Renderable, Physics
//   ├─ AudioEmitter          + Audio
//   └─ GuiElement (abstract) + Gui
//      └─ GuiText            + Text
//         └─ Button          + Interactive
#include <Wasp3D/Objects/BuiltinTypes.h>
#include <Wasp3D/Reflection/TypeRegistry.h>
#include <Wasp3D/Scene/ObjectRecord.h>

namespace wasp {

void RegisterBuiltinTypes(TypeRegistry& types) {
    types.Register<ObjectRecord>("Object")
        .CommonStorage()
        .Abstract()
        .Caps(Capability::Transform)
        .Field<&ObjectRecord::name>("name").Category("Object")
        .Field<&ObjectRecord::active>("active").Tooltip("Inactive objects skip behavior updates").Category("Object")
        .Field<&ObjectRecord::position>("position").Category("Transform")
        .Field<&ObjectRecord::rotation>("rotation").Category("Transform")
        .Field<&ObjectRecord::scale>("scale").Category("Transform");

    types.Register<>("EmptyObject", "Object")
        .Caps(Capability::Logic);

    types.Register<CameraData>("Camera", "Object")
        .Caps(Capability::Camera)
        .Field<&CameraData::fovDegrees>("fov").Range(1.f, 179.f).Tooltip("Vertical field of view in degrees")
        .Field<&CameraData::nearPlane>("near").Range(0.0001f, 1.0e6f)
        .Field<&CameraData::farPlane>("far").Range(0.001f, 1.0e7f)
        .Field<&CameraData::orthographic>("orthographic")
        .Field<&CameraData::orthoSize>("orthoSize").Range(0.001f, 1.0e6f)
        .Field<&CameraData::clearColor>("clearColor")
        .Field<&CameraData::priority>("priority").Tooltip("Higher priority cameras render later")
        .Method<&Camera::SetPerspective>("setPerspective", {"fov", "near", "far"});

    types.Register<MeshObjectData>("MeshObject", "Object")
        .Caps(Capability::Renderable | Capability::Physics)
        .Field<&MeshObjectData::mesh>("mesh").Tooltip("Mesh asset path")
        .Field<&MeshObjectData::material>("material").Tooltip("Material path (.wmat, or a glTF \"#material=K\"); empty: white")
        .Field<&MeshObjectData::color>("color").Tooltip("Base color, multiplied by the material")
        .Field<&MeshObjectData::visible>("visible")
        .Field<&MeshObjectData::castShadows>("castShadows")
        .Field<&MeshObjectData::receiveShadows>("receiveShadows");

    types.Register<AudioEmitterData>("AudioEmitter", "Object")
        .Caps(Capability::Audio)
        .Field<&AudioEmitterData::clip>("clip").Tooltip("Audio clip asset path")
        .Field<&AudioEmitterData::volume>("volume").Range(0.f, 1.f)
        .Field<&AudioEmitterData::pitch>("pitch").Range(0.01f, 4.f)
        .Field<&AudioEmitterData::loop>("loop")
        .Field<&AudioEmitterData::spatial>("spatial").Tooltip("3D positional audio")
        .Field<&AudioEmitterData::playOnStart>("playOnStart")
        .Field<&AudioEmitterData::playing>("playing", FieldFlags::ReadOnly | FieldFlags::Transient)
        .Method<&AudioEmitter::Play>("play")
        .Method<&AudioEmitter::Stop>("stop")
        .Method<&AudioEmitter::IsPlaying>("isPlaying");

    types.Register<GuiElementData>("GuiElement", "Object")
        .Abstract()
        .Caps(Capability::Gui)
        .Field<&GuiElementData::size>("size")
        .Field<&GuiElementData::anchor>("anchor")
        .Field<&GuiElementData::visible>("visible");

    types.Register<GuiTextData, GuiElementData>("GuiText", "GuiElement")
        .Caps(Capability::Text)
        .Field<&GuiTextData::text>("text")
        .Field<&GuiTextData::font>("font").Tooltip("Font asset path")
        .Field<&GuiTextData::fontSize>("fontSize").Range(1.f, 512.f)
        .Field<&GuiTextData::color>("color");

    types.Register<ButtonData, GuiTextData>("Button", "GuiText")
        .Caps(Capability::Interactive)
        .Field<&ButtonData::interactable>("interactable")
        .Field<&ButtonData::hoverColor>("hoverColor")
        .Field<&ButtonData::pressedColor>("pressedColor")
        .Field<&ButtonData::clickCount>("clickCount", FieldFlags::ReadOnly | FieldFlags::Transient)
        .Method<&Button::Click>("click");
}

} // namespace wasp
