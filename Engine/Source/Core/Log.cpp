// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Core/Log.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace wasp {
namespace {

std::mutex g_logMutex;
LogSink g_sink = nullptr;
void* g_sinkUserData = nullptr;
std::atomic<int> g_minLevel{static_cast<int>(LogLevel::Info)};

const char* LevelTag(LogLevel level) {
    switch (level) {
    case LogLevel::Trace: return "trace";
    case LogLevel::Info: return "info";
    case LogLevel::Warning: return "warning";
    case LogLevel::Error: return "error";
    }
    return "?";
}

} // namespace

void SetLogSink(LogSink sink, void* userData) {
    std::lock_guard lock(g_logMutex);
    g_sink = sink;
    g_sinkUserData = userData;
}

void SetMinLogLevel(LogLevel level) { g_minLevel.store(static_cast<int>(level)); }

void LogMessage(LogLevel level, const char* format, ...) {
    if (static_cast<int>(level) < g_minLevel.load()) return;

    char buffer[2048];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    std::lock_guard lock(g_logMutex);
    if (g_sink) {
        g_sink(g_sinkUserData, static_cast<WaspLogLevel>(level), buffer);
        return;
    }
    FILE* out = level >= LogLevel::Warning ? stderr : stdout;
    std::fprintf(out, "[wasp:%s] %s\n", LevelTag(level), buffer);
    std::fflush(out);
}

} // namespace wasp
