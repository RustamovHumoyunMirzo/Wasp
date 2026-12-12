// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// OS-layer hooks that TheForge's renderer calls but that normally live in its
// application framework (OS/Windows/WindowsBase.cpp). Wasp does not use that
// framework: the host owns the window and the main loop. Compiled into the
// TheForge static library (cmake/WaspTheForge.cmake).
#define IMEMORY_FROM_HEADER
#include <Common_3/OS/Interfaces/IOperatingSystem.h>
#include <Common_3/Utilities/Interfaces/ILog.h>

#include "TheForgeOSShim.h"

#include <atomic>

namespace {
std::atomic<unsigned> g_resetRequest{0};
}

// The renderer calls this, for example from queuePresent when the device is lost.
void requestReset(const ResetDesc* pResetDesc) {
    if (!pResetDesc) return;
    LOGF(eWARNING, "renderer requested a reset (type 0x%x)", unsigned(pResetDesc->mType));
    g_resetRequest.fetch_or(unsigned(pResetDesc->mType));
}

unsigned waspTakeForgeResetRequest() { return g_resetRequest.exchange(0); }
