// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// OS-layer hooks that TheForge's renderer calls but that normally live in its
// application framework (OS/<Platform>/<Platform>Base and <Platform>Window).
// Wasp does not use that framework: the host owns the window and the main loop.
// Compiled into the TheForge static library (cmake/WaspTheForge.cmake); on Apple
// as Objective-C++.
#define IMEMORY_FROM_HEADER
#include <Common_3/OS/Interfaces/IOperatingSystem.h>
#include <Common_3/Utilities/Interfaces/ILog.h>

#include "TheForgeOSShim.h"

#include <atomic>

namespace {
std::atomic<unsigned> g_resetRequest{0};
}

#if defined(_WINDOWS) || defined(__ANDROID__) // TheForge declares requestReset only there
// The renderer calls this, for example from queuePresent when the device is lost.
void requestReset(const ResetDesc* pResetDesc) {
    if (!pResetDesc) return;
    LOGF(eWARNING, "renderer requested a reset (type 0x%x)", unsigned(pResetDesc->mType));
    g_resetRequest.fetch_or(unsigned(pResetDesc->mType));
}
#endif

unsigned waspTakeForgeResetRequest() { return g_resetRequest.exchange(0); }

#if defined(__ANDROID__)
#include <android/native_activity.h>

// Read by Vulkan.c (addSwapChain) for Swappy; normally defined in AndroidWindow.cpp.
WindowDesc gWindow;

void waspSetForgeAndroidWindow(const WindowHandle& handle) { gWindow.handle = handle; }

// Normally in AndroidBase.cpp: attaches the calling thread to the Java VM.
extern "C" jint AndroidAttachToCurrentThread(WindowDesc* pWindow, JNIEnv** ppEnv) {
    if (!pWindow || !pWindow->handle.activity || !pWindow->handle.activity->vm) return JNI_ERR;
    return pWindow->handle.activity->vm->AttachCurrentThread(ppEnv, nullptr);
}
#endif

#if defined(__APPLE__)
// On Apple the time functions live in TheForge's app framework (macOSBase.mm /
// iOSBase.mm); these have the same meaning (monotonic clock). ITime.h declares
// them extern "C", which these definitions inherit.
#include <Common_3/Utilities/Interfaces/ITime.h>

#include <ctime>

uint32_t getSystemTime() { // milliseconds
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return uint32_t(int64_t(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000);
}
int64_t getUSec(bool) {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000000 + ts.tv_nsec / 1000;
}
int64_t getTimerFrequency() { return 1000000; } // getUSec ticks per second
uint32_t getTimeSinceStart() { return uint32_t(time(nullptr)); }
#endif
