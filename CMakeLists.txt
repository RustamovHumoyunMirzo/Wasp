# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

cmake_minimum_required(VERSION 3.24)

project(Wasp
    VERSION 0.1.0
    DESCRIPTION "Wasp - editor-first 3D game engine built on the Typed-Behavior Architecture (TBA)"
    LANGUAGES C CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(WaspOptions)
include(WaspCompiler)
include(WaspModule)

# All binaries (Wasp3D.dll, samples, tests, script plugins) land in one folder so
# the runtime finds its plugins next to itself without install steps. A parent
# build that sets the folders itself (Android Gradle) keeps its own.
if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()
if(NOT CMAKE_LIBRARY_OUTPUT_DIRECTORY)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()
if(NOT CMAKE_ARCHIVE_OUTPUT_DIRECTORY)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
endif()

if(WASP_WITH_THEFORGE)
    include(WaspTheForge)
endif()

add_subdirectory(Engine)
add_subdirectory(Scripting)

if(WASP_BUILD_SAMPLES)
    add_subdirectory(Samples)
endif()

if(WASP_BUILD_TOOLS)
    add_subdirectory(Tools)
endif()

if(WASP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(Tests)
endif()

message(STATUS "Wasp ${PROJECT_VERSION}: TheForge=${WASP_WITH_THEFORGE} Tests=${WASP_BUILD_TESTS} Samples=${WASP_BUILD_SAMPLES} Tools=${WASP_BUILD_TOOLS}")
