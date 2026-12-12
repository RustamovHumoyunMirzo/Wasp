/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * Stand-ins for two proprietary vendor libraries that TheForge's Direct3D 12
 * renderer references unconditionally:
 *
 *   NVIDIA NVAPI            (nvapi64.lib)           driver/GPU info on NVIDIA
 *   Microsoft WinPixEvents  (WinPixEventRuntime.lib) PIX capture markers
 *
 * Neither license is GPLv3-compatible, so Wasp does not link them. These
 * functions report "not available" exactly as the real libraries do when the
 * driver/PIX is absent, and TheForge already handles that path. Written from
 * the public function signatures only; no vendor code or headers are used.
 * Compiled into the TheForge static library (cmake/WaspTheForge.cmake).
 */
#include <stdbool.h>
#include <stdint.h>

/* ---- NVAPI: NvAPI_Status is an int; NVAPI_LIBRARY_NOT_FOUND == -2 ---------- */
#define WASP_NVAPI_LIBRARY_NOT_FOUND (-2)

int __cdecl NvAPI_Initialize(void) { return WASP_NVAPI_LIBRARY_NOT_FOUND; }

int __cdecl NvAPI_Unload(void) { return WASP_NVAPI_LIBRARY_NOT_FOUND; }

int __cdecl NvAPI_SYS_GetDriverAndBranchVersion(uint32_t* driverVersion, char* branch) {
    (void)driverVersion;
    (void)branch;
    return WASP_NVAPI_LIBRARY_NOT_FOUND;
}

/* ---- WinPixEventRuntime ----------------------------------------------------
 * PIX's inline marker code writes into the per-thread block only while
 * destination < limit, and asks for a new block only when limit != NULL. A
 * zeroed thread info (what the runtime hands out when no PIX capture is
 * attached) therefore turns every marker into a no-op. */
typedef struct WaspPixThreadInfo {
    void* block;
    uint64_t* biasedLimit;
    uint64_t* destination;
} WaspPixThreadInfo;

static __declspec(thread) WaspPixThreadInfo g_waspPixThreadInfo;

WaspPixThreadInfo* PIXGetThreadInfo(void) { return &g_waspPixThreadInfo; }

uint64_t PIXEventsReplaceBlock(WaspPixThreadInfo* threadInfo, bool getEarliestTime) {
    (void)threadInfo;
    (void)getEarliestTime;
    return 0; /* 0 = no block: callers return immediately */
}
