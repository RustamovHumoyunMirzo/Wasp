// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Factory for the TheForge render backend. This header exposes no TheForge
// types; only TheForgeRenderBackend.cpp includes TheForge.
#include <Wasp3D/Render/RenderBackend.h>

namespace wasp {

std::unique_ptr<RenderBackend> CreateTheForgeBackend();

} // namespace wasp
