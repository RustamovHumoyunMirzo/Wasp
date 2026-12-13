# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Android host: the NativeActivity library of the HelloWaspAndroid app
# (Samples/HelloWaspAndroid, built with Gradle, which builds this whole tree).
add_library(HelloWaspAndroid SHARED main.c
    "${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c")
target_include_directories(HelloWaspAndroid SYSTEM PRIVATE "${ANDROID_NDK}/sources/android/native_app_glue")
target_link_libraries(HelloWaspAndroid PRIVATE wasp_demo_scene Wasp::CompileOptions android log)
# The glue's entry point must stay exported (NativeActivity looks it up).
target_link_options(HelloWaspAndroid PRIVATE "-uANativeActivity_onCreate")
set_source_files_properties("${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c"
    PROPERTIES COMPILE_OPTIONS "-w")
set_target_properties(HelloWaspAndroid PROPERTIES FOLDER "Samples")
if(TARGET WaspScriptLua)
    add_dependencies(HelloWaspAndroid WaspScriptLua) # loaded at runtime from the APK's libraries
endif()
