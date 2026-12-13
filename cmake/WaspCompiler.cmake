# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Compiler flags shared by every Wasp target. Applied through the wasp_compile_options
# interface target so third-party code (TheForge) is not affected.

add_library(wasp_compile_options INTERFACE)
add_library(Wasp::CompileOptions ALIAS wasp_compile_options)

if(MSVC)
    target_compile_options(wasp_compile_options INTERFACE
        /W4 /permissive- /Zc:__cplusplus /Zc:preprocessor /utf-8 /MP
        /wd4251 /wd4275 # STL members in WASP_API classes: the C++ API is same-toolchain only
        $<$<BOOL:${WASP_WARNINGS_AS_ERRORS}>:/WX>)
    target_compile_definitions(wasp_compile_options INTERFACE
        _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    target_compile_options(wasp_compile_options INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion
        $<$<COMPILE_LANGUAGE:CXX>:-Wnon-virtual-dtor>
        $<$<BOOL:${WASP_WARNINGS_AS_ERRORS}>:-Werror>)
    if(WIN32)
        target_compile_definitions(wasp_compile_options INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
    endif()
endif()

# Sanitizers (GCC/Clang), e.g. -DWASP_SANITIZERS=address,undefined: CI runs the
# tests this way on Linux. Applied to Wasp's own targets and their link step.
set(WASP_SANITIZERS "" CACHE STRING "Comma-separated -fsanitize= list for Wasp targets (GCC/Clang), empty for none")
if(WASP_SANITIZERS)
    if(MSVC)
        message(FATAL_ERROR "WASP_SANITIZERS is for GCC/Clang builds")
    endif()
    # vptr checks need the C++ sanitizer runtime in every linked program, which
    # the C samples do not link.
    target_compile_options(wasp_compile_options INTERFACE -fsanitize=${WASP_SANITIZERS} -fno-sanitize=vptr
        -fno-omit-frame-pointer -fno-sanitize-recover=all)
    target_link_options(wasp_compile_options INTERFACE -fsanitize=${WASP_SANITIZERS} -fno-sanitize=vptr)
endif()

# Engine code does not throw: errors travel as wasp::Result (Docs/Guides/CodingStandards.md).
target_compile_definitions(wasp_compile_options INTERFACE
    $<$<CONFIG:Debug>:WASP_DEBUG=1>
    $<$<BOOL:${WASP_ENABLE_ASSERTS}>:WASP_ENABLE_ASSERTS=1>)

# MinGW: ship the toolchain's own C++ runtime next to the binaries. Otherwise
# Windows may resolve libstdc++-6.dll from another MinGW on PATH (e.g. Git's)
# and the process fails to start with 0xc0000139 (entry point not found).
if(MINGW)
    get_filename_component(_wasp_mingw_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(_dll libstdc++-6.dll libgcc_s_seh-1.dll libwinpthread-1.dll)
        if(EXISTS "${_wasp_mingw_bin}/${_dll}")
            file(COPY "${_wasp_mingw_bin}/${_dll}" DESTINATION "${CMAKE_BINARY_DIR}/bin")
        endif()
    endforeach()
endif()
