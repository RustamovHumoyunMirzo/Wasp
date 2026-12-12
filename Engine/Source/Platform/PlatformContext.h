// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once

// Process-wide objects the OS gives the host and that engine subsystems need
// before (or without) a render surface. Set through the C ABI
// (wasp_android_set_activity) before wasp_engine_create.
namespace wasp::platform {

// Android: the app's ANativeActivity* (null until the host sets it). TheForge
// reads shaders and GPU data from the APK's assets through it. Other platforms:
// always null.
void SetAndroidActivity(void* activity);
void* AndroidActivity();

} // namespace wasp::platform
