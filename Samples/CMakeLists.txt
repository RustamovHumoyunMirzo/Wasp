# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

if(NOT IOS)
    add_subdirectory(HelloWasp) # console host
endif()

# Windowed hosts need a render backend that presents (TheForge). They share the
# demo scene in Common/; each owns only its window and loop.
if(WASP_WITH_THEFORGE)
    add_subdirectory(Common)
    if(WIN32)
        add_subdirectory(HelloWaspWindow) # Win32: Direct3D 12 or Vulkan
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
        add_subdirectory(HelloWaspX11)    # X11: Vulkan
    elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        add_subdirectory(HelloWaspUIKit)  # UIKit app: Metal
    elseif(APPLE)
        add_subdirectory(HelloWaspCocoa)  # AppKit: Metal
    endif()
    # Android: Samples/HelloWaspAndroid is a Gradle project that builds this
    # tree itself (NativeActivity host).
endif()
