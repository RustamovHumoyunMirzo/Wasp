# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

add_executable(WaspCook main.cpp)
target_link_libraries(WaspCook PRIVATE Wasp::Wasp3D Wasp::CompileOptions)
set_target_properties(WaspCook PROPERTIES FOLDER "Tools" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
