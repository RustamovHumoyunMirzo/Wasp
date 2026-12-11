// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Objects/GuiElement.h>

namespace wasp {

struct GuiTextData : GuiElementData {
    std::string text;
    std::string font; // asset path
    f32 fontSize = 16.f;
    Color color{1.f, 1.f, 1.f, 1.f};
};

class WASP_API GuiText : public ObjectRef {
public:
    static constexpr const char* kTypeName = "GuiText";
    using Data = GuiTextData;
    using ObjectRef::ObjectRef;

    Data& Native() const { return NativeAs<Data>(); }

    const std::string& Text() const { return Native().text; }
    void SetText(std::string_view text) const { Native().text = text; }
};

} // namespace wasp
