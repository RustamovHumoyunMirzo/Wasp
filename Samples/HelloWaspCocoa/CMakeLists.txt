# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# macOS host in Objective-C: an AppKit window with a CAMetalLayer-backed view,
# Wasp3D renders into it with Metal.
add_executable(HelloWaspCocoa main.m)
set_source_files_properties(main.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(HelloWaspCocoa PRIVATE "-framework AppKit" "-framework QuartzCore")
wasp_demo_host(HelloWaspCocoa)
