# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Linux host in C: an Xlib window, Wasp3D renders into it with Vulkan.
find_package(X11 REQUIRED)
add_executable(HelloWaspX11 main.c)
target_link_libraries(HelloWaspX11 PRIVATE X11::X11)
wasp_demo_host(HelloWaspX11)
