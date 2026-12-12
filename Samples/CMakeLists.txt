# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

add_subdirectory(HelloWasp)

# Needs a render backend that presents (TheForge); Windows/Direct3D 12 for now.
if(WASP_WITH_THEFORGE AND WIN32)
    add_subdirectory(HelloWaspWindow)
endif()
