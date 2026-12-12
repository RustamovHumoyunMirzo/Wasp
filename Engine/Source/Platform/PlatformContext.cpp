// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "PlatformContext.h"

#include <atomic>

namespace wasp::platform {
namespace {
std::atomic<void*> g_androidActivity{nullptr};
}

void SetAndroidActivity(void* activity) { g_androidActivity.store(activity); }
void* AndroidActivity() { return g_androidActivity.load(); }

} // namespace wasp::platform
