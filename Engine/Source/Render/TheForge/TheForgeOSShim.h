// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once

// Returns and clears the ResetType bits TheForge requested via requestReset()
// (for example RESET_TYPE_DEVICE_LOST). 0 when nothing is pending.
unsigned waspTakeForgeResetRequest();

#if defined(__ANDROID__)
struct WindowHandle;
// TheForge's Vulkan renderer sets up Android frame pacing (Swappy) with the
// activity of the window its app framework created (gWindow). Wasp has no such
// framework, so the backend hands over the host's window here before it adds a
// swapchain.
void waspSetForgeAndroidWindow(const WindowHandle& handle);
#endif
