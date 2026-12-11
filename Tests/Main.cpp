// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Core/Log.h>

#include "WaspTest.h"

int main() {
    wasp::SetMinLogLevel(wasp::LogLevel::Error); // keep test output readable
    int failedTests = 0;
    for (const auto& test : wasptest::Registry()) {
        const int before = wasptest::Failures();
        test.fn();
        const bool ok = wasptest::Failures() == before;
        failedTests += ok ? 0 : 1;
        std::printf("[%s] %s\n", ok ? " OK " : "FAIL", test.name);
    }
    std::printf("\n%zu tests, %d failed\n", wasptest::Registry().size(), failedTests);
    return failedTests == 0 ? 0 : 1;
}
