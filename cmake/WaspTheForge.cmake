# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# TheForge integration.
#
# TheForge ships its own per-platform projects (Visual Studio, Xcode, Android
# Gradle, Makefiles) rather than CMake. This module is the single place where
# Wasp adapts it: it validates the checkout and exposes the include paths as
# the Wasp::TheForge interface target that the TheForge render backend links.
#
# Compiling the TheForge runtime libraries (OS, Renderer, Tools) into a static
# library is milestone M1 - see Docs/Architecture/Rendering.md for the plan and
# the list of sources. Until then this module stops configuration with a clear
# message instead of producing a half-working build.

if(NOT EXISTS "${WASP_THEFORGE_DIR}/Common_3")
    message(FATAL_ERROR
        "WASP_WITH_THEFORGE=ON but TheForge was not found at ${WASP_THEFORGE_DIR}.\n"
        "Run: git submodule update --init --depth 1 ThirdParty/TheForge")
endif()

if(WIN32 AND NOT MSVC)
    message(FATAL_ERROR
        "TheForge on Windows requires the MSVC toolchain (Direct3D 12 / Vulkan backends). "
        "Use the 'windows-msvc' preset or turn WASP_WITH_THEFORGE off.")
endif()

add_library(wasp_theforge INTERFACE)
add_library(Wasp::TheForge ALIAS wasp_theforge)
target_include_directories(wasp_theforge SYSTEM INTERFACE
    "${WASP_THEFORGE_DIR}"
    "${WASP_THEFORGE_DIR}/Common_3")

message(FATAL_ERROR
    "The TheForge render backend is not implemented yet (milestone M1, Docs/Roadmap.md). "
    "Configure with -DWASP_WITH_THEFORGE=OFF to use the Null backend.")
