// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Button: a GuiText that receives interaction.
#include <Wasp3D/Objects/GuiText.h>

namespace wasp {

struct ButtonData : GuiTextData {
    bool interactable = true;
    Color hoverColor{0.85f, 0.85f, 0.9f, 1.f};
    Color pressedColor{0.6f, 0.6f, 0.7f, 1.f};
    i64 clickCount = 0; // read-only, transient
};

class WASP_API Button : public ObjectRef {
public:
    static constexpr const char* kTypeName = "Button";
    using Data = ButtonData;
    using ObjectRef::ObjectRef;

    Data& Native() const { return NativeAs<Data>(); }

    // Simulates a click (input routing arrives with the GUI system).
    // Returns false when the button is not interactable.
    bool Click() const;
};

} // namespace wasp
