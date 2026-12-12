// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "RenderBackendFactory.h"

#include "Null/NullRenderBackend.h"

#if defined(WASP_WITH_THEFORGE)
#    include "TheForge/TheForgeRenderBackend.h"
#endif

namespace wasp {

Result CreateRenderBackend(WaspRenderBackend kind, std::unique_ptr<RenderBackend>& out) {
    switch (kind) {
    case WASP_RENDER_BACKEND_NULL:
        out = std::make_unique<NullRenderBackend>();
        return Result::Ok();
    case WASP_RENDER_BACKEND_THEFORGE:
#if defined(WASP_WITH_THEFORGE)
        out = CreateTheForgeBackend();
        return Result::Ok();
#else
        return {ErrorCode::NotSupported, "Wasp3D was built without the TheForge backend (WASP_WITH_THEFORGE=OFF)"};
#endif
    }
    return {ErrorCode::InvalidArgument, "unknown render backend"};
}

} // namespace wasp
