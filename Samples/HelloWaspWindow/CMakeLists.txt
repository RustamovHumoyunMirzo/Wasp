# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Win32 host in C: the host owns the window, Wasp3D renders into it.
add_executable(HelloWaspWindow main.c)
wasp_demo_host(HelloWaspWindow)
