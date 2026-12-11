// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Core/Assert.h>
#include <Wasp3D/Core/Log.h>

#include <cstdlib>

namespace wasp::detail {

void AssertFailed(const char* expression, const char* message, const char* file, int line) {
    LogMessage(LogLevel::Error, "Assertion failed: %s (%s) at %s:%d", expression, message, file, line);
    std::abort();
}

} // namespace wasp::detail
