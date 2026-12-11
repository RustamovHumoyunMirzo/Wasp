// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Core/Export.h>

namespace wasp::detail {
[[noreturn]] WASP_API void AssertFailed(const char* expression, const char* message, const char* file, int line);
}

// WASP_ASSERT: internal invariants. Compiled out in release unless WASP_ENABLE_ASSERTS.
// Never use it to validate input coming through the C ABI: return a Result instead.
#if defined(WASP_DEBUG) || defined(WASP_ENABLE_ASSERTS)
#    define WASP_ASSERT(expr, message)                                                  \
        do {                                                                            \
            if (!(expr)) ::wasp::detail::AssertFailed(#expr, message, __FILE__, __LINE__); \
        } while (0)
#else
#    define WASP_ASSERT(expr, message) ((void)0)
#endif

#define WASP_UNREACHABLE() ::wasp::detail::AssertFailed("unreachable", "", __FILE__, __LINE__)
