/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * wasp_platform.h - platform detection shared by C and C++ code.
 *
 * Runtime targets: Windows, Linux, macOS, Android, iOS.
 * Editor targets:  Windows, Linux, macOS, Android (no iOS editor).
 * See Docs/Architecture/Platforms.md.
 */
#ifndef WASP_PLATFORM_H
#define WASP_PLATFORM_H

#if defined(_WIN32)
#    define WASP_PLATFORM_WINDOWS 1
#    define WASP_PLATFORM_NAME "Windows"
#elif defined(__APPLE__)
#    include <TargetConditionals.h>
#    if TARGET_OS_IPHONE
#        define WASP_PLATFORM_IOS 1
#        define WASP_PLATFORM_NAME "iOS"
#    else
#        define WASP_PLATFORM_MACOS 1
#        define WASP_PLATFORM_NAME "macOS"
#    endif
#    define WASP_PLATFORM_APPLE 1
#elif defined(__ANDROID__)
#    define WASP_PLATFORM_ANDROID 1
#    define WASP_PLATFORM_NAME "Android"
#elif defined(__linux__)
#    define WASP_PLATFORM_LINUX 1
#    define WASP_PLATFORM_NAME "Linux"
#else
#    error "Unsupported platform: Wasp targets Windows, Linux, macOS, Android and iOS."
#endif

#if defined(WASP_PLATFORM_IOS) || defined(WASP_PLATFORM_ANDROID)
#    define WASP_PLATFORM_MOBILE 1
#endif

/* iOS apps may not load code at runtime: engine and script plugins are linked
 * statically and languages are registered by the host. */
#if !defined(WASP_PLATFORM_IOS)
#    define WASP_PLATFORM_DYNAMIC_PLUGINS 1
#endif

/* The editor is not built for iOS. */
#if !defined(WASP_PLATFORM_IOS)
#    define WASP_PLATFORM_HAS_EDITOR 1
#endif

/*
 * WASP_D3D12_AGILITY_SDK_EXPORTS()
 * Windows hosts using the TheForge (Direct3D 12) backend put this once, at file
 * scope, in the *executable* (D3D12 only reads these exports from the .exe). It
 * selects the Agility SDK runtime that the build copies to <exe dir>/D3D12/;
 * without it the OS's built-in D3D12 runtime is used. Keep the version equal to
 * D3D12_AGILITY_SDK_VERSION in cmake/WaspTheForge.cmake. No-op on other platforms.
 */
#define WASP_D3D12_AGILITY_SDK_VERSION 715
#if defined(_WIN32) && defined(__cplusplus)
#    define WASP_D3D12_AGILITY_SDK_EXPORTS()                                                                  \
        extern "C" {                                                                                        \
        __declspec(dllexport) extern const unsigned int D3D12SDKVersion = WASP_D3D12_AGILITY_SDK_VERSION; \
        __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";                          \
        }
#elif defined(_WIN32)
#    define WASP_D3D12_AGILITY_SDK_EXPORTS()                                                    \
        __declspec(dllexport) const unsigned int D3D12SDKVersion = WASP_D3D12_AGILITY_SDK_VERSION; \
        __declspec(dllexport) const char* D3D12SDKPath = ".\\D3D12\\";
#else
#    define WASP_D3D12_AGILITY_SDK_EXPORTS()
#endif

#endif /* WASP_PLATFORM_H */
