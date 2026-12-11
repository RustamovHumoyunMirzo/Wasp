// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Internal: creates the render backend selected in EngineConfig.
#include <Wasp3D/Render/RenderBackend.h>

namespace wasp {
Result CreateRenderBackend(WaspRenderBackend kind, std::unique_ptr<RenderBackend>& out);
}
