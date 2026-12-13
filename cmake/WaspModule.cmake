# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Helpers that keep every Wasp target configured the same way.
#
#   wasp_add_script_plugin(<name> SOURCES ... [LIBS ...])
#       Builds a scripting-language plugin named WaspScript<name>: a shared library
#       loaded at runtime, or a static library the host links and registers when
#       WASP_BUILD_SHARED is OFF (iOS). Plugins talk to the engine only through the
#       C ABI (Engine/Include/wasp/*.h), so they never need to be rebuilt when engine
#       internals change.
#
#   wasp_add_game_module(<name> SOURCES ... [LIBS ...])
#       Builds a native game module (ADR 0013): C++ types and behaviors, linked
#       to the Wasp3D C++ API. Shared library in shared builds (load it with
#       EngineConfig::gameModules), static in static builds (link it into the
#       host and pass WaspGameModule_<Name>() in EngineConfig::staticGameModules).
#   wasp_add_test(<name> SOURCES ...)
#       Builds a test executable linked to Wasp3D and registers it with CTest.

function(wasp_add_script_plugin name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS" ${ARGN})
    set(target WaspScript${name})
    if(WASP_BUILD_SHARED)
        add_library(${target} SHARED ${ARG_SOURCES})
    else()
        add_library(${target} STATIC ${ARG_SOURCES})
    endif()
    target_link_libraries(${target} PRIVATE Wasp::CApi Wasp::CompileOptions ${ARG_LIBS})
    set_target_properties(${target} PROPERTIES PREFIX "${WASP_LIBRARY_PREFIX}" FOLDER "Scripting")
endfunction()

function(wasp_add_game_module name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS" ${ARGN})
    if(WASP_BUILD_SHARED)
        add_library(${name} SHARED ${ARG_SOURCES})
    else()
        add_library(${name} STATIC ${ARG_SOURCES})
    endif()
    target_link_libraries(${name} PRIVATE Wasp::Wasp3D Wasp::CompileOptions ${ARG_LIBS})
    set_target_properties(${name} PROPERTIES PREFIX "${WASP_LIBRARY_PREFIX}" FOLDER "GameModules")
endfunction()

function(wasp_add_test name)
    cmake_parse_arguments(ARG "" "" "SOURCES" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE Wasp::Wasp3D Wasp::CompileOptions)
    target_include_directories(${name} PRIVATE "${CMAKE_SOURCE_DIR}/Tests")
    set_target_properties(${name} PROPERTIES FOLDER "Tests")
    add_test(NAME ${name} COMMAND ${name} WORKING_DIRECTORY "$<TARGET_FILE_DIR:${name}>")
endfunction()
