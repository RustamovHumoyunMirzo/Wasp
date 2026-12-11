// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// GuiElement: abstract base of GUI types. Data shared by every GUI element.
#include <Wasp3D/Scene/ObjectRef.h>

namespace wasp {

struct GuiElementData {
    Vec2 size{100.f, 30.f};
    Vec2 anchor{0.5f, 0.5f};
    bool visible = true;
};

class WASP_API GuiElement : public ObjectRef {
public:
    static constexpr const char* kTypeName = "GuiElement";
    using Data = GuiElementData;
    using ObjectRef::ObjectRef;

    Data& Native() const { return NativeAs<Data>(); }
};

} // namespace wasp
