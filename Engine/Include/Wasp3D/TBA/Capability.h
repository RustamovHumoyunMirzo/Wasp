// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// TBA capabilities: what an object type natively IS able to do. Behaviors declare
// the capabilities they require; the registry refuses to attach a behavior to a
// type that lacks them (no invalid states). Values mirror WASP_CAP_* in wasp.h.
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Types.h>
#include <wasp/wasp.h>

namespace wasp {

using Capabilities = u64;

namespace Capability {
inline constexpr Capabilities None = 0;
inline constexpr Capabilities Transform = WASP_CAP_TRANSFORM;
inline constexpr Capabilities Logic = WASP_CAP_LOGIC;
inline constexpr Capabilities Camera = WASP_CAP_CAMERA;
inline constexpr Capabilities Renderable = WASP_CAP_RENDERABLE;
inline constexpr Capabilities Physics = WASP_CAP_PHYSICS;
inline constexpr Capabilities Gui = WASP_CAP_GUI;
inline constexpr Capabilities Text = WASP_CAP_TEXT;
inline constexpr Capabilities Interactive = WASP_CAP_INTERACTIVE;
inline constexpr Capabilities Audio = WASP_CAP_AUDIO;
inline constexpr Capabilities UserFirst = WASP_CAP_USER_FIRST;
} // namespace Capability

constexpr bool HasCapabilities(Capabilities have, Capabilities required) { return (have & required) == required; }

// Name of a single built-in capability bit, or "User" / "Unknown".
WASP_API const char* CapabilityName(Capabilities singleBit);

} // namespace wasp
