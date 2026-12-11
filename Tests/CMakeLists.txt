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
