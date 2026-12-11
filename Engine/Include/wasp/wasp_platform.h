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

#endif /* WASP_PLATFORM_H */
