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
    target_compile_definitions(WaspTests PRIVATE WASP_TEST_MODULE_EXTENSION="${CMAKE_SHARED_LIBRARY_SUFFIX}")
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

# GPU smoke test: renders frames into a real window through the C ABI. Needs a
# desktop session and a D3D12 GPU, so it carries the "gpu" label
# (skip with `ctest -LE gpu` on headless machines).
if(WASP_WITH_THEFORGE AND WASP_BUILD_SAMPLES AND WIN32)
    add_test(NAME HelloWaspWindowRenders
             COMMAND HelloWaspWindow --frames 60
             WORKING_DIRECTORY "$<TARGET_FILE_DIR:HelloWaspWindow>")
    set_tests_properties(HelloWaspWindowRenders PROPERTIES LABELS gpu TIMEOUT 120)
endif()
if(WASP_WITH_THEFORGE AND WASP_BUILD_SAMPLES AND WIN32)
    # Device-lost recovery: debug builds honour WASP_SIMULATE_DEVICE_LOST_AT_FRAME,
    # so the renderer is torn down and recreated mid-run; every frame must still present.
    add_test(NAME HelloWaspWindowRecoversDevice
             COMMAND HelloWaspWindow --frames 60
             WORKING_DIRECTORY "$<TARGET_FILE_DIR:HelloWaspWindow>"
             CONFIGURATIONS Debug)
    set_tests_properties(HelloWaspWindowRecoversDevice PROPERTIES
        LABELS gpu TIMEOUT 120
        ENVIRONMENT "WASP_SIMULATE_DEVICE_LOST_AT_FRAME=20"
        PASS_REGULAR_EXPRESSION "presented: 60,.*device resets: 1")
endif()
