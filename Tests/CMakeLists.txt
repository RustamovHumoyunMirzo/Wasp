# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Unit tests: one executable, many files. Run with `ctest --preset ninja-debug`.
wasp_add_test(WaspTests SOURCES
    Main.cpp
    TestReflection.cpp
    TestScene.cpp
    TestBehaviors.cpp
    TestCApi.cpp
    TestScripting.cpp)

# The scripting test loads the Example plugin from the bin folder (shared builds)
# or links it and registers it directly (static builds, as on iOS).
if(WASP_BUILD_SHARED)
    add_dependencies(WaspTests WaspScriptExample)
else()
    target_link_libraries(WaspTests PRIVATE WaspScriptExample)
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
