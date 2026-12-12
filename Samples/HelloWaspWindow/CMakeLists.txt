# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Windowed host in C: the host owns the window, Wasp3D renders into it.
add_executable(HelloWaspWindow main.c)
target_link_libraries(HelloWaspWindow PRIVATE Wasp::CApi Wasp::CompileOptions)
set_target_properties(HelloWaspWindow PROPERTIES FOLDER "Samples")
