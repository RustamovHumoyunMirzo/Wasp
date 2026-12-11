/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * Wasp3D symbol export macros. Shared by the C ABI (wasp.h) and the C++ API (Wasp3D/...).
 *
 *   WASP_BUILDING_DLL  defined only while compiling Wasp3D itself (set by CMake).
 *   WASP_STATIC        defined (by CMake) when Wasp3D is a static library (WASP_BUILD_SHARED=OFF, iOS).
 */
#ifndef WASP_EXPORT_H
#define WASP_EXPORT_H

#if defined(WASP_STATIC)
#    define WASP_EXPORT
#elif defined(_WIN32)
#    if defined(WASP_BUILDING_DLL)
#        define WASP_EXPORT __declspec(dllexport)
#    else
#        define WASP_EXPORT __declspec(dllimport)
#    endif
#else
#    define WASP_EXPORT __attribute__((visibility("default")))
#endif

/* Marks a symbol a plugin library exports for the engine to find at load time. */
#if defined(_WIN32)
#    define WASP_PLUGIN_EXPORT __declspec(dllexport)
#else
#    define WASP_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
#    define WASP_EXTERN_C extern "C"
#else
#    define WASP_EXTERN_C
#endif

/* Every function of the stable C ABI is declared with WASP_C_API. */
#define WASP_C_API WASP_EXTERN_C WASP_EXPORT

#endif /* WASP_EXPORT_H */
