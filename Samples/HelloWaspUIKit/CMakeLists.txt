# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# iOS host in Objective-C: a UIKit app with a CAMetalLayer-backed view.
# Everything is linked statically (no runtime code loading on iOS).
add_executable(HelloWaspUIKit MACOSX_BUNDLE main.m)
set_source_files_properties(main.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(HelloWaspUIKit PRIVATE wasp_demo_scene Wasp::CompileOptions
    "-framework UIKit" "-framework QuartzCore" "-framework Metal")
set_target_properties(HelloWaspUIKit PROPERTIES
    FOLDER "Samples"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.wasp.HelloWaspUIKit"
    MACOSX_BUNDLE_BUNDLE_NAME "Hello Wasp"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "org.wasp.HelloWaspUIKit"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2")
# The bundle carries the demo content and TheForge's data (compiled shaders,
# gpu.data, gpu.cfg), which the backend reads next to the executable.
add_custom_command(TARGET HelloWaspUIKit POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${WASP_DEMO_CONTENT_DIR}" "$<TARGET_BUNDLE_DIR:HelloWaspUIKit>/Content"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${WASP_THEFORGE_DATA_DIR}/CompiledShaders" "$<TARGET_BUNDLE_DIR:HelloWaspUIKit>/CompiledShaders"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WASP_THEFORGE_GPU_CONFIG_DIR}/gpu.data" "${WASP_THEFORGE_GPU_CONFIG_DIR}/gpu.cfg" "$<TARGET_BUNDLE_DIR:HelloWaspUIKit>"
    VERBATIM)
# The engine's runtime target copies the data; build it first.
add_dependencies(HelloWaspUIKit Wasp3D)
