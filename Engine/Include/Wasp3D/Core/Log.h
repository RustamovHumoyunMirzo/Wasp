// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Core/Export.h>
#include <wasp/wasp.h>

namespace wasp {

enum class LogLevel : int {
    Trace = WASP_LOG_TRACE,
    Info = WASP_LOG_INFO,
    Warning = WASP_LOG_WARNING,
    Error = WASP_LOG_ERROR,
};

using LogSink = WaspLogCallback;

// Process-wide log sink. The editor console and hosts install their own;
// default prints to stdout (info/trace) and stderr (warning/error).
WASP_API void SetLogSink(LogSink sink, void* userData);
WASP_API void SetMinLogLevel(LogLevel level);
WASP_API void LogMessage(LogLevel level, const char* format, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

} // namespace wasp

#define WASP_LOG_TRACE(...) ::wasp::LogMessage(::wasp::LogLevel::Trace, __VA_ARGS__)
#define WASP_LOG_INFO(...) ::wasp::LogMessage(::wasp::LogLevel::Info, __VA_ARGS__)
#define WASP_LOG_WARNING(...) ::wasp::LogMessage(::wasp::LogLevel::Warning, __VA_ARGS__)
#define WASP_LOG_ERROR(...) ::wasp::LogMessage(::wasp::LogLevel::Error, __VA_ARGS__)
