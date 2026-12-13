# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Windowed host in C: the host owns the window, Wasp3D renders into it.
add_executable(HelloWaspWindow main.c)
target_link_libraries(HelloWaspWindow PRIVATE Wasp::CApi Wasp::CompileOptions)
set_target_properties(HelloWaspWindow PROPERTIES FOLDER "Samples")
# Content/Scripts/Bobber.lua runs on the Lua plugin, loaded from the bin folder.
if(TARGET WaspScriptLua AND WASP_BUILD_SHARED)
    add_dependencies(HelloWaspWindow WaspScriptLua)
endif()

# Assets: Content/ is copied next to the executable (the sample sets it as the
# content directory). Until the asset pipeline exists, files are used as they are.
add_custom_command(TARGET HelloWaspWindow POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/Content" "$<TARGET_FILE_DIR:HelloWaspWindow>/Content"
    VERBATIM)
