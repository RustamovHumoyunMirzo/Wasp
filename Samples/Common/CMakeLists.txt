# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# The demo scene shared by the windowed sample hosts, and their content.
add_library(wasp_demo_scene STATIC DemoScene.c DemoScene.h)
target_include_directories(wasp_demo_scene PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(wasp_demo_scene PUBLIC Wasp::CApi PRIVATE Wasp::CompileOptions)
if(UNIX AND NOT APPLE)
    target_link_libraries(wasp_demo_scene PUBLIC m)
endif()
if(NOT WASP_BUILD_SHARED AND TARGET WaspScriptLua)
    target_link_libraries(wasp_demo_scene PUBLIC WaspScriptLua) # registered by DemoSceneCreate
endif()
set_target_properties(wasp_demo_scene PROPERTIES FOLDER "Samples" POSITION_INDEPENDENT_CODE ON)
set(WASP_DEMO_CONTENT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Content" CACHE INTERNAL "Content of the windowed samples")

# wasp_demo_host(<target>): links the demo scene, copies Content/ next to the
# executable and makes the Lua plugin build first (it is loaded at runtime).
function(wasp_demo_host target)
    target_link_libraries(${target} PRIVATE wasp_demo_scene Wasp::CompileOptions)
    set_target_properties(${target} PROPERTIES FOLDER "Samples")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${WASP_DEMO_CONTENT_DIR}" "$<TARGET_FILE_DIR:${target}>/Content"
        VERBATIM)
    if(TARGET WaspScriptLua AND WASP_BUILD_SHARED)
        add_dependencies(${target} WaspScriptLua)
    endif()
endfunction()
