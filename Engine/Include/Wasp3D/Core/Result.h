// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <wasp/wasp.h>

namespace wasp {

// Mirrors WaspResult one-to-one so results cross the C ABI without translation.
enum class ErrorCode : int {
    Ok = WASP_OK,
    InvalidArgument = WASP_ERROR_INVALID_ARGUMENT,
    NotFound = WASP_ERROR_NOT_FOUND,
    InvalidHandle = WASP_ERROR_INVALID_HANDLE,
    TypeMismatch = WASP_ERROR_TYPE_MISMATCH,
    ReadOnly = WASP_ERROR_READ_ONLY,
    IncompatibleBehavior = WASP_ERROR_INCOMPATIBLE_BEHAVIOR,
    AlreadyExists = WASP_ERROR_ALREADY_EXISTS,
    NotSupported = WASP_ERROR_NOT_SUPPORTED,
    OutOfMemory = WASP_ERROR_OUT_OF_MEMORY,
    VersionMismatch = WASP_ERROR_VERSION_MISMATCH,
    Internal = WASP_ERROR_INTERNAL,
};

// Engine code does not throw. Fallible operations return Result.
// 'message' must point to storage that outlives the Result (normally a string
// literal); for dynamic detail, log it before returning.
class [[nodiscard]] Result {
public:
    constexpr Result() = default;
    constexpr Result(ErrorCode code, const char* message = "") : m_code(code), m_message(message) {}

    static constexpr Result Ok() { return {}; }

    constexpr bool IsOk() const { return m_code == ErrorCode::Ok; }
    constexpr explicit operator bool() const { return IsOk(); }
    constexpr ErrorCode Code() const { return m_code; }
    constexpr const char* Message() const { return m_message; }
    constexpr WaspResult ToC() const { return static_cast<WaspResult>(m_code); }

private:
    ErrorCode m_code = ErrorCode::Ok;
    const char* m_message = "";
};

#define WASP_TRY(expr)                                   \
    do {                                                 \
        ::wasp::Result wasp_try_result_ = (expr);        \
        if (!wasp_try_result_.IsOk()) return wasp_try_result_; \
    } while (0)

} // namespace wasp
