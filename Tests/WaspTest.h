// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Tiny self-registering test framework (no external dependency).
//   WASP_TEST(Name) { WASP_CHECK(a == b); WASP_REQUIRE(ptr); }
#include <cstdio>
#include <functional>
#include <vector>

namespace wasptest {

struct TestCase {
    const char* name;
    void (*fn)();
};

inline std::vector<TestCase>& Registry() {
    static std::vector<TestCase> tests;
    return tests;
}

inline int& Failures() {
    static int failures = 0;
    return failures;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) { Registry().push_back({name, fn}); }
};

inline bool Report(bool ok, const char* expr, const char* file, int line) {
    if (!ok) {
        ++Failures();
        std::fprintf(stderr, "  FAILED: %s (%s:%d)\n", expr, file, line);
    }
    return ok;
}

} // namespace wasptest

#define WASP_TEST(name)                                                    \
    static void name();                                                    \
    static ::wasptest::Registrar name##_registrar(#name, &name);           \
    static void name()

#define WASP_CHECK(expr) ((void)::wasptest::Report(static_cast<bool>(expr), #expr, __FILE__, __LINE__))
#define WASP_REQUIRE(expr)                                                              \
    do {                                                                                \
        if (!::wasptest::Report(static_cast<bool>(expr), #expr, __FILE__, __LINE__)) return; \
    } while (0)
