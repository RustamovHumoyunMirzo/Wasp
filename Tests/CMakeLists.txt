# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Unit tests: one executable, many files. Run with `ctest --preset ninja-debug`.
wasp_add_test(WaspTests SOURCES
    Main.cpp
    TestReflection.cpp
    TestScene.cpp
    TestBehaviors.cpp
    TestCApi.cpp
    TestScripting.cpp
    TestLua.cpp
    TestSerialization.cpp
    TestGameModules.cpp
    TestResources.cpp
    TestAudioAndFonts.cpp
    TestGltf.cpp
    TestPrefabs.cpp
    TestMaterials.cpp
    BasisTestData.h
    TestCook.cpp)

# Native game module used by TestGameModules.cpp: loaded from the bin folder in
# shared builds, linked in static builds.
wasp_add_game_module(WaspGameTest SOURCES GameModule/TestGameModule.cpp)
if(WASP_BUILD_SHARED)
    add_dependencies(WaspTests WaspGameTest)
    target_compile_definitions(WaspTests PRIVATE WASP_TEST_MODULE_EXTENSION="${CMAKE_SHARED_LIBRARY_SUFFIX}" WASP_TEST_MODULE_PREFIX="${WASP_LIBRARY_PREFIX}")
else()
    target_link_libraries(WaspTests PRIVATE WaspGameTest)
endif()

# The scripting tests load the Example and Lua plugins from the bin folder
# (shared builds) or link them and register them directly (static builds, as on iOS).
if(WASP_BUILD_SHARED)
    add_dependencies(WaspTests WaspScriptExample WaspScriptLua)
else()
    target_link_libraries(WaspTests PRIVATE WaspScriptExample WaspScriptLua)
endif()

# GPU smoke tests: the platform's windowed host renders frames into a real
# window through the C ABI. They need a display and a GPU (CI uses Xvfb and
# Mesa's software Vulkan on Linux), so they carry the "gpu" label (skip with
# `ctest -LE gpu` on headless machines).
set(_wasp_gpu_host "")
foreach(_host HelloWaspWindow HelloWaspX11 HelloWaspCocoa)
    if(TARGET ${_host})
        set(_wasp_gpu_host ${_host})
    endif()
endforeach()
if(_wasp_gpu_host)
    add_test(NAME ${_wasp_gpu_host}Renders
             COMMAND ${_wasp_gpu_host} --frames 60
             WORKING_DIRECTORY "$<TARGET_FILE_DIR:${_wasp_gpu_host}>")
    set_tests_properties(${_wasp_gpu_host}Renders PROPERTIES LABELS gpu TIMEOUT 120)
    # Device-lost recovery: debug builds honour WASP_SIMULATE_DEVICE_LOST_AT_FRAME,
    # so the renderer is torn down and recreated mid-run; every frame must still present.
    set(_wasp_debug_only "")
    if(CMAKE_CONFIGURATION_TYPES)
        set(_wasp_debug_only CONFIGURATIONS Debug)
    endif()
    if(CMAKE_CONFIGURATION_TYPES OR CMAKE_BUILD_TYPE STREQUAL "Debug")
        add_test(NAME ${_wasp_gpu_host}RecoversDevice
                 COMMAND ${_wasp_gpu_host} --frames 60
                 WORKING_DIRECTORY "$<TARGET_FILE_DIR:${_wasp_gpu_host}>"
                 ${_wasp_debug_only})
        set_tests_properties(${_wasp_gpu_host}RecoversDevice PROPERTIES
            LABELS gpu TIMEOUT 120
            ENVIRONMENT "WASP_SIMULATE_DEVICE_LOST_AT_FRAME=20"
            PASS_REGULAR_EXPRESSION "presented: 60,.*device resets: 1")
    endif()
endif()
