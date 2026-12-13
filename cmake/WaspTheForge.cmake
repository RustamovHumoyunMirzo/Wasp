# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# TheForge integration.
#
# TheForge ships its own per-platform projects (Visual Studio, Xcode, Android
# Gradle) rather than CMake. This module is the single place where Wasp adapts
# it. It produces:
#
#   Wasp::TheForge        static library: TheForge utilities, OS layer, renderer
#                         and resource loader (no app framework, UI, Lua, profiler)
#   wasp_add_fsl_shaders  compiles FSL shaders into the binary folder
#   WASP_THEFORGE_API     the graphics API compiled in (TheForge v1.63 builds one
#                         API per binary, ADR 0009): D3D12 or VULKAN on Windows,
#                         VULKAN on Android, METAL on macOS / iOS
#
# Source lists follow TheForge's own projects; re-check them when updating the
# pinned TheForge tag:
#   Windows  Examples_3/Unit_Tests/PC_VS2019/Libraries/{OS,Renderer}
#   Android  Examples_3/Unit_Tests/Android_VS2019/Libraries/{OS,Renderer}
#   Apple    Examples_3/Unit_Tests/macOS_Xcode/The-Forge (macOS and iOS targets)
#
#   Linux    Examples_3/Unit_Tests/SteamOS_CodeLite/{OSBase,Renderer}
#
# Status and CI coverage: Docs/Architecture/Platforms.md.

set(TF "${WASP_THEFORGE_DIR}/Common_3")

if(NOT EXISTS "${TF}")
    message(FATAL_ERROR
        "WASP_WITH_THEFORGE=ON but TheForge was not found at ${WASP_THEFORGE_DIR}.\n"
        "Run: git submodule update --init --depth 1 ThirdParty/TheForge")
endif()
# ---- platform and graphics API -----------------------------------------------
if(WIN32)
    if(NOT MSVC)
        message(FATAL_ERROR
            "TheForge does not build with MinGW. On Windows use the 'windows-msvc' or "
            "'windows-msvc-vulkan' preset, or configure with -DWASP_WITH_THEFORGE=OFF.")
    endif()
    set(WASP_THEFORGE_PLATFORM WINDOWS)
    set(_wasp_tf_apis D3D12 VULKAN)
elseif(ANDROID)
    if(NOT ANDROID_ABI STREQUAL "arm64-v8a")
        message(FATAL_ERROR
            "TheForge renders on Android only for arm64-v8a (got '${ANDROID_ABI}'). "
            "Use the 'android-arm64-theforge' preset, or -DWASP_WITH_THEFORGE=OFF for other ABIs.")
    endif()
    set(WASP_THEFORGE_PLATFORM ANDROID)
    set(_wasp_tf_apis VULKAN)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(WASP_THEFORGE_PLATFORM LINUX)
    set(_wasp_tf_apis VULKAN)
    # Vulkan.c and IOperatingSystem.h compile in both X11 (Xlib) and Wayland
    # surfaces; only their headers are needed (volk loads libvulkan.so at runtime).
    find_package(X11 REQUIRED)
    find_path(WASP_WAYLAND_INCLUDE_DIR wayland-client.h)
    if(NOT WASP_WAYLAND_INCLUDE_DIR)
        message(FATAL_ERROR "TheForge on Linux needs the Wayland client headers (Debian/Ubuntu: libwayland-dev)")
    endif()
elseif(APPLE)
    set(WASP_THEFORGE_PLATFORM APPLE)
    set(_wasp_tf_apis METAL)
    enable_language(OBJC OBJCXX) # TheForge's Metal renderer and its headers are Objective-C(++)
else()
    message(FATAL_ERROR
        "The TheForge backend does not support ${CMAKE_SYSTEM_NAME}. Configure with -DWASP_WITH_THEFORGE=OFF.")
endif()

list(GET _wasp_tf_apis 0 _wasp_tf_default_api)
set(WASP_THEFORGE_API "${_wasp_tf_default_api}" CACHE STRING "Graphics API of the TheForge backend (Windows: D3D12 or VULKAN; Android: VULKAN; Apple: METAL)")
set_property(CACHE WASP_THEFORGE_API PROPERTY STRINGS ${_wasp_tf_apis})
if(NOT WASP_THEFORGE_API IN_LIST _wasp_tf_apis)
    string(REPLACE ";" ", " _wasp_tf_api_text "${_wasp_tf_apis}")
    message(FATAL_ERROR "WASP_THEFORGE_API must be one of ${_wasp_tf_api_text} on ${CMAKE_SYSTEM_NAME} (got '${WASP_THEFORGE_API}')")
endif()
message(STATUS "Wasp: TheForge render backend with ${WASP_THEFORGE_API} (${CMAKE_SYSTEM_NAME})")

# ---- trimmed configuration -------------------------------------------------
# TheForge lets a project replace Application/Config.h (EXTERNAL_CONFIG_FILEPATH).
# We derive it from the pinned Config.h at configure time and switch off the
# subsystems Wasp does not use, instead of forking TheForge sources.
set(_wasp_tf_disabled
    ENABLE_FORGE_SCRIPTING ENABLE_FORGE_RELOAD_SHADER ENABLE_FORGE_UI ENABLE_FORGE_FONTS
    ENABLE_FORGE_INPUT ENABLE_FORGE_ANIMATION_DEBUG ENABLE_FORGE_MATERIALS ENABLE_ZIP_FILESYSTEM
    ENABLE_SCREENSHOT ENABLE_PROFILER ENABLE_MESHOPTIMIZER ENABLE_THREAD_PERFORMANCE_STATS
    ENABLE_FORGE_ANDROID_SHADERC)
file(READ "${TF}/Application/Config.h" _wasp_tf_config)
# The copy must not re-enter the override branch (it would include itself).
string(REPLACE "#if defined(EXTERNAL_CONFIG_FILEPATH)" "#if 0 // Wasp: this file is the external config"
       _wasp_tf_config "${_wasp_tf_config}")
string(REPLACE "#elif defined(EXTERNAL_CONFIG_FILEPATH_NO_STRING)" "#elif 0"
       _wasp_tf_config "${_wasp_tf_config}")
# TheForge v1.63 whitelists only the VS 2019 compiler (_MSC_VER 1929). Wasp builds
# it with VS 2022/2026 compilers too.
string(REPLACE "#if (_MSC_VER == 1929)" "#if (_MSC_VER >= 1929) // Wasp: VS 2019 or newer"
       _wasp_tf_config "${_wasp_tf_config}")
foreach(_flag ${_wasp_tf_disabled})
    string(REGEX REPLACE "\n#define ${_flag}\n" "\n// disabled by Wasp: #define ${_flag}\n" _wasp_tf_config "${_wasp_tf_config}")
endforeach()
set(WASP_THEFORGE_CONFIG "${CMAKE_BINARY_DIR}/TheForge/WaspForgeConfig.h")
file(WRITE "${WASP_THEFORGE_CONFIG}.tmp" "${_wasp_tf_config}")
file(COPY_FILE "${WASP_THEFORGE_CONFIG}.tmp" "${WASP_THEFORGE_CONFIG}" ONLY_IF_DIFFERENT)

# ---- sources ---------------------------------------------------------------
set(WASP_THEFORGE_SOURCES
    # Utilities
    ${TF}/Utilities/FileSystem/FileSystem.c
    ${TF}/Utilities/Log/Log.c
    ${TF}/Utilities/Math/Algorithms.c
    ${TF}/Utilities/Math/StbDs.c
    ${TF}/Utilities/MemoryTracking/MemoryTracking.c
    ${TF}/Utilities/ThirdParty/OpenSource/bstrlib/bstrlib.c
    ${TF}/Utilities/ThirdParty/OpenSource/lz4/lz4.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/common/debug.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/common/entropy_common.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/common/error_private.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/common/fse_decompress.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/common/pool.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/common/threading.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/common/xxhash.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/common/zstd_common.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/decompress/huf_decompress.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/decompress/zstd_ddict.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/decompress/zstd_decompress.c
    ${TF}/Utilities/ThirdParty/OpenSource/zstd/decompress/zstd_decompress_block.c
    ${TF}/Utilities/Threading/ThreadSystem.c
    ${TF}/Utilities/Timer.c
    # Renderer, API independent part
    ${TF}/Graphics/GraphicsConfig.cpp
    ${TF}/Resources/ResourceLoader/ResourceLoader.cpp
    # Wasp's stand-ins for the parts of TheForge's app framework the renderer calls
    ${PROJECT_SOURCE_DIR}/Engine/Source/Render/TheForge/TheForgeOSShim.cpp
)

# OS layer, without TheForge's application framework (*Base / *Window files):
# the host owns windows and the main loop. TheForgeOSShim.cpp supplies the few
# framework functions the renderer calls.
if(WASP_THEFORGE_PLATFORM STREQUAL "WINDOWS")
    list(APPEND WASP_THEFORGE_SOURCES
        ${TF}/OS/CPUConfig.cpp
        ${TF}/OS/ThirdParty/OpenSource/cpu_features/src/impl_x86_windows.c
        ${TF}/OS/Windows/WindowsFileSystem.cpp
        ${TF}/OS/Windows/WindowsLog.c
        ${TF}/OS/Windows/WindowsStackTraceDump.cpp
        ${TF}/OS/Windows/WindowsThread.c
        ${TF}/OS/Windows/WindowsTime.c
        # No-op stand-ins for NVAPI and WinPixEventRuntime (proprietary, not linked)
        ${PROJECT_SOURCE_DIR}/Engine/Source/Render/TheForge/TheForgeVendorStubs.c)
elseif(WASP_THEFORGE_PLATFORM STREQUAL "ANDROID")
    list(APPEND WASP_THEFORGE_SOURCES
        ${TF}/OS/CPUConfig.cpp
        ${TF}/OS/ThirdParty/OpenSource/cpu_features/src/hwcaps.c
        ${TF}/OS/ThirdParty/OpenSource/cpu_features/src/impl_aarch64_linux_or_android.c
        ${TF}/OS/Android/AndroidFileSystem.cpp # resources come from the APK's assets
        ${TF}/OS/Android/AndroidLog.c
        ${TF}/OS/Android/AndroidThread.c
        ${TF}/OS/Android/AndroidTime.c
        ${TF}/Utilities/FileSystem/UnixFileSystem.c)
elseif(WASP_THEFORGE_PLATFORM STREQUAL "LINUX")
    list(APPEND WASP_THEFORGE_SOURCES
        ${TF}/OS/CPUConfig.cpp
        ${TF}/OS/Linux/LinuxFileSystem.c
        ${TF}/OS/Linux/LinuxLog.c
        ${TF}/OS/Linux/LinuxThread.c
        ${TF}/OS/Linux/LinuxTime.c
        ${TF}/Utilities/FileSystem/UnixFileSystem.c)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
        list(APPEND WASP_THEFORGE_SOURCES
            ${TF}/OS/ThirdParty/OpenSource/cpu_features/src/hwcaps.c
            ${TF}/OS/ThirdParty/OpenSource/cpu_features/src/impl_aarch64_linux_or_android.c)
    else()
        list(APPEND WASP_THEFORGE_SOURCES ${TF}/OS/ThirdParty/OpenSource/cpu_features/src/impl_x86_linux_or_android.c)
    endif()
else() # APPLE (time functions live in TheForge's app framework there: see the shim)
    list(APPEND WASP_THEFORGE_SOURCES
        ${TF}/OS/CPUConfig.cpp
        ${TF}/OS/Darwin/CocoaFileSystem.mm
        ${TF}/OS/Darwin/DarwinLog.c
        ${TF}/OS/Darwin/DarwinThread.c
        ${TF}/Utilities/FileSystem/UnixFileSystem.c)
    if(CMAKE_OSX_ARCHITECTURES MATCHES "x86_64" OR (NOT CMAKE_OSX_ARCHITECTURES AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64"))
        list(APPEND WASP_THEFORGE_SOURCES ${TF}/OS/ThirdParty/OpenSource/cpu_features/src/impl_x86_macos.c)
    endif()
    if(CMAKE_OSX_ARCHITECTURES MATCHES "arm64" OR (NOT CMAKE_OSX_ARCHITECTURES AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64"))
        list(APPEND WASP_THEFORGE_SOURCES ${TF}/OS/ThirdParty/OpenSource/cpu_features/src/impl_aarch64_iOS.c)
    endif()
endif()

if(WASP_THEFORGE_API STREQUAL "D3D12")
    list(APPEND WASP_THEFORGE_SOURCES
        ${TF}/Graphics/Direct3D12/Direct3D12.c
        ${TF}/Graphics/Direct3D12/Direct3D12_cxx.cpp
        ${TF}/Graphics/Direct3D12/Direct3D12Hooks.c
        ${TF}/Graphics/Direct3D12/Direct3D12Raytracing.c)
    set(WASP_FSL_LANGUAGE DIRECT3D12)
elseif(WASP_THEFORGE_API STREQUAL "VULKAN")
    list(APPEND WASP_THEFORGE_SOURCES
        ${TF}/Graphics/Vulkan/Vulkan.c
        ${TF}/Graphics/Vulkan/Vulkan_cxx.cpp
        ${TF}/Graphics/Vulkan/VulkanRaytracing.c)
    if(ANDROID)
        set(WASP_FSL_LANGUAGE ANDROID_VULKAN)
    else()
        set(WASP_FSL_LANGUAGE VULKAN)
    endif()
else() # METAL
    list(APPEND WASP_THEFORGE_SOURCES
        ${TF}/Graphics/Metal/MetalRenderer.mm
        ${TF}/Graphics/Metal/MetalRaytracing.mm)
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        set(WASP_FSL_LANGUAGE IOS)
    else()
        set(WASP_FSL_LANGUAGE MACOS)
    endif()
endif()

add_library(wasp_theforge STATIC ${WASP_THEFORGE_SOURCES})
if(WASP_THEFORGE_PLATFORM STREQUAL "APPLE")
    # TheForge's headers hold Metal (Objective-C) types: its Xcode project
    # compiles every C++ file as Objective-C++ and every C file as Objective-C.
    foreach(_src ${WASP_THEFORGE_SOURCES})
        if(_src MATCHES "\\.cpp$")
            set_source_files_properties("${_src}" PROPERTIES LANGUAGE OBJCXX)
        elseif(_src MATCHES "\\.c$")
            set_source_files_properties("${_src}" PROPERTIES LANGUAGE OBJC)
        endif()
    endforeach()
endif()
add_library(Wasp::TheForge ALIAS wasp_theforge)
set_target_properties(wasp_theforge PROPERTIES OUTPUT_NAME "TheForge" FOLDER "ThirdParty")
target_include_directories(wasp_theforge SYSTEM PUBLIC "${WASP_THEFORGE_DIR}" "${TF}")
# zstd's x86-64 Huffman decoder is an assembly file TheForge does not build: use the C one.
target_compile_definitions(wasp_theforge PRIVATE ZSTD_DISABLE_ASM=1)
target_compile_definitions(wasp_theforge PUBLIC
    EXTERNAL_CONFIG_FILEPATH="${WASP_THEFORGE_CONFIG}"
    WASP_THEFORGE_API_${WASP_THEFORGE_API}=1)
set(_wasp_tf_vendor "${TF}/Graphics/ThirdParty/OpenSource")

if(WASP_THEFORGE_PLATFORM STREQUAL "WINDOWS")
    target_compile_definitions(wasp_theforge PUBLIC _HAS_EXCEPTIONS=0 _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
    if(WASP_THEFORGE_API STREQUAL "D3D12")
        target_compile_definitions(wasp_theforge PUBLIC D3D12_AGILITY_SDK=1 D3D12_AGILITY_SDK_VERSION=715)
    else()
        # TheForge's switch for "Vulkan instead of the platform default" on Windows.
        target_compile_definitions(wasp_theforge PUBLIC FORGE_EXPLICIT_RENDERER_API FORGE_EXPLICIT_RENDERER_API_VULKAN)
    endif()
    # Direct3D12.c defines three IIDs that "dxguid.lib is missing"; Windows SDK
    # 10.0.26100 added them, which makes the link fail with duplicate symbols.
    # Renaming them inside this library keeps TheForge's own copies private.
    target_compile_definitions(wasp_theforge PRIVATE
        IID_ID3D12StateObjectProperties1=WaspTF_IID_ID3D12StateObjectProperties1
        IID_ID3D12WorkGraphProperties=WaspTF_IID_ID3D12WorkGraphProperties
        IID_ID3D12GraphicsCommandList10=WaspTF_IID_ID3D12GraphicsCommandList10)
    # Same flags TheForge's own projects use; its warnings are not ours to fix.
    target_compile_options(wasp_theforge PRIVATE /W3 /MP /GR- /permissive- /wd4201 /wd4324 /wd4127 /wd5287)
    # Licensing (Wasp is GPLv3, see Docs/ThirdParty.md): only GPL-compatible vendor
    # code is linked. DXC is NCSA-licensed and AMD AGS is MIT. NVIDIA NVAPI and
    # Microsoft WinPixEventRuntime are proprietary: they are NOT linked, and
    # TheForgeVendorStubs.c answers "not available" in their place.
    target_link_libraries(wasp_theforge PUBLIC
        dxgi dxguid dbghelp wbemuuid shlwapi winmm
        "${_wasp_tf_vendor}/ags/ags_lib/lib/amd_ags_x64.lib")
    if(WASP_THEFORGE_API STREQUAL "D3D12")
        target_link_libraries(wasp_theforge PUBLIC d3d12 "${_wasp_tf_vendor}/DirectXShaderCompiler/lib/x64/dxcompiler.lib")
    endif()
    # Vulkan needs no import library: volk loads vulkan-1.dll (the system loader) at runtime.
else()
    # GCC / clang (Linux, NDK, Apple). TheForge is C99/C++14 code with its own warning level;
    # its warnings are not ours to fix (Wasp's own code keeps -Werror).
    target_compile_options(wasp_theforge PRIVATE -w -fno-exceptions -fno-rtti
        $<$<COMPILE_LANGUAGE:C,OBJC>:-std=gnu99>)
    set_target_properties(wasp_theforge PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

if(WASP_THEFORGE_PLATFORM STREQUAL "ANDROID")
    # Android Frame Pacing (Swappy, from Google's AGDK, Apache-2.0): TheForge's
    # Vulkan renderer always uses it on Android. libvulkan.so is loaded by volk.
    target_compile_definitions(wasp_theforge PUBLIC ANDROID_ARM_NEON)
    # IOperatingSystem.h includes the NDK's native_app_glue header (types only;
    # the glue itself is compiled by hosts that use it).
    target_include_directories(wasp_theforge SYSTEM PUBLIC
        "${ANDROID_NDK}/sources/android/native_app_glue"
        "${TF}/OS/ThirdParty/OpenSource/agdk/include")
    target_link_libraries(wasp_theforge PUBLIC
        "${TF}/OS/ThirdParty/OpenSource/agdk/libs/arm64-v8a_cpp_static_Release/libswappy_static.a"
        android log atomic)
endif()

if(WASP_THEFORGE_PLATFORM STREQUAL "LINUX")
    # Config.h uses static_assert in C, which GCC knows only as _Static_assert in
    # TheForge's gnu99 mode (its own Linux projects build with clang).
    target_compile_definitions(wasp_theforge PRIVATE $<$<AND:$<COMPILE_LANGUAGE:C>,$<C_COMPILER_ID:GNU>>:static_assert=_Static_assert>)
    target_include_directories(wasp_theforge SYSTEM PUBLIC ${X11_INCLUDE_DIR} "${WASP_WAYLAND_INCLUDE_DIR}")
    find_package(Threads REQUIRED)
    target_link_libraries(wasp_theforge PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()

if(WASP_THEFORGE_PLATFORM STREQUAL "APPLE")
    target_compile_options(wasp_theforge PRIVATE $<$<COMPILE_LANGUAGE:OBJC,OBJCXX>:-fobjc-arc>)
    target_link_libraries(wasp_theforge PUBLIC
        "-framework Foundation" "-framework Metal" "-framework MetalKit"
        "-framework MetalPerformanceShaders" "-framework QuartzCore" "-framework IOKit"
        "-framework CoreGraphics" "-framework CoreVideo")
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        target_link_libraries(wasp_theforge PUBLIC "-framework UIKit")
    else()
        target_link_libraries(wasp_theforge PUBLIC "-framework AppKit")
    endif()
endif()

# Sources outside wasp_theforge that include TheForge headers (the backend) need
# them compiled the same way: as Objective-C++ with ARC on Apple, where
# IGraphics.h holds Metal (id<MTL...>) members.
function(wasp_theforge_source_properties)
    if(WASP_THEFORGE_PLATFORM STREQUAL "APPLE")
        set_source_files_properties(${ARGN} PROPERTIES LANGUAGE OBJCXX COMPILE_OPTIONS "-fobjc-arc")
    endif()
endfunction()

# ---- runtime files ------------------------------------------------------------
# Windows: DXC (runtime shader reflection, NCSA), AMD AGS (MIT), the GPU database,
# and the D3D12 Agility SDK runtime (Microsoft license; loaded only by hosts that
# opt in with WASP_D3D12_AGILITY_SDK_EXPORTS, see Docs/ThirdParty.md). dxil.dll
# (Microsoft, shader signing) is not needed: shaders are compiled at build time.
# Vulkan: the Khronos validation layer (Apache-2.0), enabled by TheForge in debug
# builds; the backend points VK_LAYER_PATH at the runtime dir.
set(_wasp_tf_bin "${TF}/Graphics/ThirdParty/OpenSource")
set(WASP_THEFORGE_RUNTIME_FILES "")
set(_wasp_agility_dlls "")
if(WASP_THEFORGE_PLATFORM STREQUAL "WINDOWS")
    list(APPEND WASP_THEFORGE_RUNTIME_FILES "${_wasp_tf_bin}/ags/ags_lib/lib/amd_ags_x64.dll")
    if(WASP_THEFORGE_API STREQUAL "D3D12")
        list(APPEND WASP_THEFORGE_RUNTIME_FILES "${_wasp_tf_bin}/DirectXShaderCompiler/bin/x64/dxcompiler.dll")
        file(GLOB _wasp_agility_dlls "${_wasp_tf_bin}/Direct3d12Agility/bin/x64/*.dll")
    else()
        list(APPEND WASP_THEFORGE_RUNTIME_FILES
            "${_wasp_tf_bin}/VulkanSDK/bin/Win32/VkLayer_khronos_validation.dll"
            "${_wasp_tf_bin}/VulkanSDK/bin/Win32/VkLayer_khronos_validation.json")
    endif()
    set(_wasp_gpu_data "${TF}/OS/Windows/pc_gpu.data")
elseif(WASP_THEFORGE_PLATFORM STREQUAL "ANDROID")
    # Goes into the APK's native library folder; Android loads layers from there.
    list(APPEND WASP_THEFORGE_RUNTIME_FILES "${_wasp_tf_bin}/VulkanSDK/bin/Android/libVkLayer_khronos_validation.so")
    set(_wasp_gpu_data "${TF}/OS/Android/android_gpu.data")
elseif(WASP_THEFORGE_PLATFORM STREQUAL "LINUX")
    # The Khronos validation layer (debug builds), as on Windows.
    list(APPEND WASP_THEFORGE_RUNTIME_FILES
        "${_wasp_tf_bin}/VulkanSDK/bin/Linux/libVkLayer_khronos_validation.so"
        "${_wasp_tf_bin}/VulkanSDK/bin/Linux/VkLayer_khronos_validation.json")
    set(_wasp_gpu_data "${TF}/OS/Windows/pc_gpu.data") # desktop GPUs, the same list as Windows
else()
    set(_wasp_gpu_data "${TF}/OS/Darwin/apple_gpu.data")
endif()

# Executables and shared libraries go to <build>/bin (or bin/<config> with
# multi-config generators).
if(CMAKE_CONFIGURATION_TYPES)
    set(WASP_RUNTIME_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>")
else()
    set(WASP_RUNTIME_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
endif()
# Where TheForge reads its data (shaders, gpu.data, gpu.cfg). Desktop: next to the
# binaries. Android: <build>/assets, to be packaged as the APK's assets (TheForge
# reads them through the AAssetManager; PathStatement.txt maps its directories).
# gpu.data / gpu.cfg sit in <data dir>/GPUConfig on Android (PathStatement.Android.txt).
if(WASP_THEFORGE_PLATFORM STREQUAL "ANDROID")
    # An app build (Samples/HelloWaspAndroid's Gradle project) passes its own
    # asset folder with -DWASP_ANDROID_ASSETS_DIR.
    if(WASP_ANDROID_ASSETS_DIR)
        set(WASP_THEFORGE_DATA_DIR "${WASP_ANDROID_ASSETS_DIR}")
    else()
        set(WASP_THEFORGE_DATA_DIR "${CMAKE_BINARY_DIR}/assets")
    endif()
    set(WASP_THEFORGE_GPU_CONFIG_DIR "${WASP_THEFORGE_DATA_DIR}/GPUConfig")
else()
    set(WASP_THEFORGE_DATA_DIR "${WASP_RUNTIME_DIR}")
    set(WASP_THEFORGE_GPU_CONFIG_DIR "${WASP_RUNTIME_DIR}")
endif()

# Copies TheForge runtime files and data after <target> builds.
function(wasp_copy_theforge_runtime target)
    set(_commands "")
    if(WASP_THEFORGE_RUNTIME_FILES)
        list(APPEND _commands COMMAND ${CMAKE_COMMAND} -E copy_if_different ${WASP_THEFORGE_RUNTIME_FILES} "${WASP_RUNTIME_DIR}")
    endif()
    if(_wasp_agility_dlls)
        list(APPEND _commands
            COMMAND ${CMAKE_COMMAND} -E make_directory "${WASP_RUNTIME_DIR}/D3D12"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_wasp_agility_dlls} "${WASP_RUNTIME_DIR}/D3D12")
    endif()
    if(WASP_THEFORGE_PLATFORM STREQUAL "ANDROID")
        list(APPEND _commands COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${PROJECT_SOURCE_DIR}/Engine/Config/PathStatement.Android.txt" "${WASP_THEFORGE_DATA_DIR}/PathStatement.txt")
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${WASP_THEFORGE_GPU_CONFIG_DIR}"
        ${_commands}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_wasp_gpu_data}" "${WASP_THEFORGE_GPU_CONFIG_DIR}/gpu.data"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/Engine/Config/gpu.cfg" "${WASP_THEFORGE_GPU_CONFIG_DIR}/gpu.cfg"
        VERBATIM)
endfunction()

# ---- FSL shaders -----------------------------------------------------------
# wasp_add_fsl_shaders(<target> LIST <shaders.list> [DEPENDS <files>...])
# Compiles every shader in the FSL list file for WASP_THEFORGE_API at build time:
# DXC for D3D12, TheForge's bundled glslangValidator for Vulkan (Windows and Linux
# hosts), xcrun metal for Metal (needs a Mac with Xcode).
# Output: <data dir>/Shaders (generated sources) and <data dir>/CompiledShaders/<API>
# (binaries), where the TheForge backend looks for them.
if(CMAKE_HOST_WIN32)
    set(WASP_THEFORGE_PYTHON "${WASP_THEFORGE_DIR}/Tools/python-3.6.0-embed-amd64/python.exe")
else()
    find_package(Python3 3.6 REQUIRED COMPONENTS Interpreter)
    set(WASP_THEFORGE_PYTHON "${Python3_EXECUTABLE}")
endif()
set(_wasp_fsl_env "")
if(CMAKE_SYSTEM_NAME STREQUAL "iOS" AND CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
    # FSL compiles iOS shaders with "xcrun -sdk iphoneos". The Simulator needs
    # libraries built for its own SDK, so simulator builds put a small xcrun
    # wrapper first on PATH that switches the SDK (TheForge stays unmodified).
    set(_wasp_xcrun_dir "${CMAKE_BINARY_DIR}/TheForge/xcrun-simulator")
    file(WRITE "${_wasp_xcrun_dir}/xcrun.tmp"
"#!/bin/sh
# Generated by cmake/WaspTheForge.cmake: FSL's iOS shader builds, for the Simulator.
args=
for a in \"$@\"; do
  case \"$a\" in
    iphoneos) a=iphonesimulator ;;
    -mios-version-min=*) a=\"-mios-simulator-version-min=\${a#-mios-version-min=}\" ;;
  esac
  args=\"$args '$a'\"
done
eval exec /usr/bin/xcrun $args
")
    file(COPY_FILE "${_wasp_xcrun_dir}/xcrun.tmp" "${_wasp_xcrun_dir}/xcrun" ONLY_IF_DIFFERENT)
    file(CHMOD "${_wasp_xcrun_dir}/xcrun" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    set(_wasp_fsl_env "PATH=${_wasp_xcrun_dir}:$ENV{PATH}")
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    # TheForge's bundled glslangValidator is checked in without the executable
    # bit: run a copy that has it.
    set(_wasp_glslang_dir "${CMAKE_BINARY_DIR}/TheForge/glslang")
    file(COPY "${TF}/Graphics/ThirdParty/OpenSource/VulkanSDK/bin/Linux/glslangValidator" DESTINATION "${_wasp_glslang_dir}"
         FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    # fsl.py keeps both paths only when FSL_COMPILER_VK is set (it is not used on Linux).
    set(_wasp_fsl_env "FSL_COMPILER_VK=${_wasp_glslang_dir}" "FSL_COMPILER_LINUX_VK=${_wasp_glslang_dir}")
elseif(CMAKE_HOST_APPLE AND WASP_THEFORGE_API STREQUAL "VULKAN")
    message(WARNING "TheForge bundles no glslangValidator for macOS hosts: set FSL_COMPILER_VK to a folder with glslangValidator.exe (or build Vulkan shaders on Windows/Linux).")
endif()
function(wasp_add_fsl_shaders target)
    cmake_parse_arguments(ARG "" "LIST" "DEPENDS" ${ARGN})
    get_filename_component(_name "${ARG_LIST}" NAME_WE)
    set(_stamp "${CMAKE_CURRENT_BINARY_DIR}/fsl/$<CONFIG>/${target}_${_name}.stamp") # per config: each has its own bin dir
    set(_out "${WASP_THEFORGE_DATA_DIR}")
    set(_sources "${_out}/Shaders")
    if(WASP_THEFORGE_PLATFORM STREQUAL "ANDROID")
        set(_sources "${CMAKE_CURRENT_BINARY_DIR}/fsl_sources") # not needed in the APK
    endif()
    add_custom_command(
        OUTPUT "${_stamp}"
        COMMAND ${CMAKE_COMMAND} -E env ${_wasp_fsl_env} -- "${WASP_THEFORGE_PYTHON}" "${TF}/Tools/ForgeShadingLanguage/fsl.py"
                "${ARG_LIST}"
                -d "${_sources}" -b "${_out}/CompiledShaders"
                -i "${CMAKE_CURRENT_BINARY_DIR}/fsl_tmp"
                -l ${WASP_FSL_LANGUAGE} --compile
        COMMAND ${CMAKE_COMMAND} -E touch "${_stamp}"
        DEPENDS "${ARG_LIST}" ${ARG_DEPENDS}
        COMMENT "FSL: compiling ${ARG_LIST}"
        VERBATIM)
    add_custom_target(${target}_${_name}_fsl DEPENDS "${_stamp}")
    add_dependencies(${target} ${target}_${_name}_fsl)
endfunction()
