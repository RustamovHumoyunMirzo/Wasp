// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// EmptyObject: the universal wild card. No native data or rendering; it is the
// only built-in type with Capability::Logic, so it hosts standalone game logic
// (managers, spawners, state machines) and serves as a logical group parent.
#include <Wasp3D/Scene/ObjectRef.h>

namespace wasp {

class WASP_API EmptyObject : public ObjectRef {
public:
    static constexpr const char* kTypeName = "EmptyObject";
    using ObjectRef::ObjectRef;
};

} // namespace wasp
