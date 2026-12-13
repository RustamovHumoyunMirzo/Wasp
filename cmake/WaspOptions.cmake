# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Build options. Every option is prefixed WASP_ and documented in Docs/Guides/Building.md.

option(WASP_BUILD_TESTS   "Build the Wasp unit tests"                         ON)
option(WASP_BUILD_SAMPLES "Build sample hosts that load Wasp3D"                 ON)
if(IOS OR ANDROID)
    set(_wasp_tools_default OFF)
else()
    set(_wasp_tools_default ON)
endif()
option(WASP_BUILD_TOOLS   "Build the command line tools (WaspCook); desktop only" ${_wasp_tools_default})
option(WASP_WITH_THEFORGE "Build the TheForge render backend (needs MSVC/Xcode/clang toolchain supported by TheForge)" OFF)
option(WASP_WARNINGS_AS_ERRORS "Treat compiler warnings as errors"            ON)
option(WASP_ENABLE_ASSERTS "Keep WASP_ASSERT checks in release builds"        OFF)

# iOS forbids loading code at runtime: Wasp3D and script plugins become static
# libraries linked into the app, and the host registers languages itself.
if(IOS)
    set(_wasp_shared_default OFF)
else()
    set(_wasp_shared_default ON)
endif()
option(WASP_BUILD_SHARED "Build Wasp3D and script plugins as shared libraries (forced OFF on iOS)" ${_wasp_shared_default})
if(IOS AND WASP_BUILD_SHARED)
    message(FATAL_ERROR "WASP_BUILD_SHARED must be OFF on iOS (no runtime code loading).")
endif()
if(IOS)
    # The editor and the tests do not target iOS; of the samples only the UIKit
    # host (HelloWaspUIKit, with the TheForge backend) does.
    set(WASP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
endif()
if(IOS OR ANDROID)
    set(WASP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
endif()

# Shared library names: Wasp3D.dll / .so / .dylib and WaspScript<Lang>.*, except
# on Android, which installs only lib*.so files from an APK (libWasp3D.so).
if(ANDROID)
    set(WASP_LIBRARY_PREFIX "lib")
else()
    set(WASP_LIBRARY_PREFIX "")
endif()

set(WASP_THEFORGE_DIR "${CMAKE_SOURCE_DIR}/ThirdParty/TheForge" CACHE PATH "Path to the TheForge checkout")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Symbols are hidden by default; only WASP_API / WASP_C_API symbols are exported.
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
