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
#                         API per binary): D3D12 or VULKAN on Windows
#
# Source lists follow Examples_3/Unit_Tests/PC_VS2019/Libraries/{OS,Renderer}
# and Libraries/Tests/RendererVulkan.vcxproj. When updating the pinned TheForge
# tag, re-check those lists.
#
# Supported so far: Windows + MSVC with Direct3D 12 or Vulkan. Linux, Android
# (Vulkan) and Apple (Metal) are milestone M1 follow-ups (Docs/Roadmap.md).

set(TF "${WASP_THEFORGE_DIR}/Common_3")

if(NOT EXISTS "${TF}")
    message(FATAL_ERROR
        "WASP_WITH_THEFORGE=ON but TheForge was not found at ${WASP_THEFORGE_DIR}.\n"
        "Run: git submodule update --init --depth 1 ThirdParty/TheForge")
endif()
if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR
        "The TheForge backend currently builds on Windows with MSVC (Direct3D 12) only. "
        "Use the 'windows-msvc' preset, or configure with -DWASP_WITH_THEFORGE=OFF.")
endif()

set(WASP_THEFORGE_API "D3D12" CACHE STRING "Graphics API of the TheForge backend (Windows: D3D12 or VULKAN)")
set_property(CACHE WASP_THEFORGE_API PROPERTY STRINGS D3D12 VULKAN)
if(NOT WASP_THEFORGE_API MATCHES "^(D3D12|VULKAN)$")
    message(FATAL_ERROR "WASP_THEFORGE_API must be D3D12 or VULKAN (got '${WASP_THEFORGE_API}')")
endif()
message(STATUS "Wasp: TheForge render backend with ${WASP_THEFORGE_API}")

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
    # OS (Windows), without the application framework (WindowsBase/WindowsWindow)
    ${TF}/OS/CPUConfig.cpp
    ${TF}/OS/ThirdParty/OpenSource/cpu_features/src/impl_x86_windows.c
    ${TF}/OS/Windows/WindowsFileSystem.cpp
    ${TF}/OS/Windows/WindowsLog.c
    ${TF}/OS/Windows/WindowsStackTraceDump.cpp
    ${TF}/OS/Windows/WindowsThread.c
    ${TF}/OS/Windows/WindowsTime.c
    # Renderer, API independent part
    ${TF}/Graphics/GraphicsConfig.cpp
    ${TF}/Resources/ResourceLoader/ResourceLoader.cpp
    # Wasp's stand-ins for the parts of TheForge's app framework the renderer calls
    ${PROJECT_SOURCE_DIR}/Engine/Source/Render/TheForge/TheForgeOSShim.cpp
    # No-op stand-ins for NVAPI and WinPixEventRuntime (proprietary, not linked)
    ${PROJECT_SOURCE_DIR}/Engine/Source/Render/TheForge/TheForgeVendorStubs.c
)

if(WASP_THEFORGE_API STREQUAL "D3D12")
    list(APPEND WASP_THEFORGE_SOURCES
        ${TF}/Graphics/Direct3D12/Direct3D12.c
        ${TF}/Graphics/Direct3D12/Direct3D12_cxx.cpp
        ${TF}/Graphics/Direct3D12/Direct3D12Hooks.c
        ${TF}/Graphics/Direct3D12/Direct3D12Raytracing.c)
    set(WASP_FSL_LANGUAGE DIRECT3D12)
else()
    list(APPEND WASP_THEFORGE_SOURCES
        ${TF}/Graphics/Vulkan/Vulkan.c
        ${TF}/Graphics/Vulkan/Vulkan_cxx.cpp
        ${TF}/Graphics/Vulkan/VulkanRaytracing.c)
    set(WASP_FSL_LANGUAGE VULKAN)
endif()

add_library(wasp_theforge STATIC ${WASP_THEFORGE_SOURCES})
add_library(Wasp::TheForge ALIAS wasp_theforge)
set_target_properties(wasp_theforge PROPERTIES OUTPUT_NAME "TheForge" FOLDER "ThirdParty")
target_include_directories(wasp_theforge SYSTEM PUBLIC "${WASP_THEFORGE_DIR}" "${TF}")
target_compile_definitions(wasp_theforge PUBLIC
    EXTERNAL_CONFIG_FILEPATH="${WASP_THEFORGE_CONFIG}"
    WASP_THEFORGE_API_${WASP_THEFORGE_API}=1
    _HAS_EXCEPTIONS=0
    _CRT_SECURE_NO_WARNINGS
    NOMINMAX
    WIN32_LEAN_AND_MEAN)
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
set(_wasp_tf_vendor "${TF}/Graphics/ThirdParty/OpenSource")
target_link_libraries(wasp_theforge PUBLIC
    dxgi dxguid dbghelp wbemuuid shlwapi winmm
    "${_wasp_tf_vendor}/ags/ags_lib/lib/amd_ags_x64.lib")
if(WASP_THEFORGE_API STREQUAL "D3D12")
    target_link_libraries(wasp_theforge PUBLIC d3d12 "${_wasp_tf_vendor}/DirectXShaderCompiler/lib/x64/dxcompiler.lib")
endif()
# Vulkan needs no import library: volk loads vulkan-1.dll (the system loader) at runtime.

# ---- runtime files next to the binaries ------------------------------------
# DXC (runtime shader reflection, NCSA), AMD AGS (MIT), the GPU database, and
# the D3D12 Agility SDK runtime (Microsoft license; loaded only by hosts that opt
# in with WASP_D3D12_AGILITY_SDK_EXPORTS, see Docs/ThirdParty.md). dxil.dll
# (Microsoft, shader signing) is not needed: shaders are compiled at build time.
# Vulkan: the Khronos validation layer (Apache-2.0), enabled by TheForge in debug
# builds; the backend points VK_LAYER_PATH at the runtime dir.
set(_wasp_tf_bin "${TF}/Graphics/ThirdParty/OpenSource")
set(WASP_THEFORGE_RUNTIME_FILES "${_wasp_tf_bin}/ags/ags_lib/lib/amd_ags_x64.dll")
set(_wasp_agility_dlls "")
if(WASP_THEFORGE_API STREQUAL "D3D12")
    list(APPEND WASP_THEFORGE_RUNTIME_FILES "${_wasp_tf_bin}/DirectXShaderCompiler/bin/x64/dxcompiler.dll")
    file(GLOB _wasp_agility_dlls "${_wasp_tf_bin}/Direct3d12Agility/bin/x64/*.dll")
else()
    list(APPEND WASP_THEFORGE_RUNTIME_FILES
        "${_wasp_tf_bin}/VulkanSDK/bin/Win32/VkLayer_khronos_validation.dll"
        "${_wasp_tf_bin}/VulkanSDK/bin/Win32/VkLayer_khronos_validation.json")
endif()

# Executables and shared libraries go to <build>/bin (or bin/<config> with
# multi-config generators); TheForge's runtime files must sit beside them.
if(CMAKE_CONFIGURATION_TYPES)
    set(WASP_RUNTIME_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>")
else()
    set(WASP_RUNTIME_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
endif()

# Copies TheForge runtime files into the runtime directory after <target> builds.
function(wasp_copy_theforge_runtime target)
    set(_agility "")
    if(_wasp_agility_dlls)
        set(_agility
            COMMAND ${CMAKE_COMMAND} -E make_directory "${WASP_RUNTIME_DIR}/D3D12"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_wasp_agility_dlls} "${WASP_RUNTIME_DIR}/D3D12")
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${WASP_THEFORGE_RUNTIME_FILES} "${WASP_RUNTIME_DIR}"
        ${_agility}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${TF}/OS/Windows/pc_gpu.data" "${WASP_RUNTIME_DIR}/gpu.data"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/Engine/Config/gpu.cfg" "${WASP_RUNTIME_DIR}/gpu.cfg"
        VERBATIM)
endfunction()

# ---- FSL shaders -----------------------------------------------------------
# wasp_add_fsl_shaders(<target> LIST <shaders.list> [DEPENDS <files>...])
# Compiles every shader in the FSL list file for WASP_THEFORGE_API at build time
# (DXC for D3D12, TheForge's bundled glslangValidator for Vulkan).
# Output: <runtime dir>/Shaders (generated HLSL) and <runtime dir>/CompiledShaders
# (binaries), where the TheForge backend looks for them.
set(WASP_THEFORGE_PYTHON "${WASP_THEFORGE_DIR}/Tools/python-3.6.0-embed-amd64/python.exe")
function(wasp_add_fsl_shaders target)
    cmake_parse_arguments(ARG "" "LIST" "DEPENDS" ${ARGN})
    get_filename_component(_name "${ARG_LIST}" NAME_WE)
    set(_stamp "${CMAKE_CURRENT_BINARY_DIR}/fsl/$<CONFIG>/${target}_${_name}.stamp") # per config: each has its own bin dir
    set(_out "${WASP_RUNTIME_DIR}")
    add_custom_command(
        OUTPUT "${_stamp}"
        COMMAND "${WASP_THEFORGE_PYTHON}" "${TF}/Tools/ForgeShadingLanguage/fsl.py"
                "${ARG_LIST}"
                -d "${_out}/Shaders" -b "${_out}/CompiledShaders"
                -i "${CMAKE_CURRENT_BINARY_DIR}/fsl_tmp"
                -l ${WASP_FSL_LANGUAGE} --compile
        COMMAND ${CMAKE_COMMAND} -E touch "${_stamp}"
        DEPENDS "${ARG_LIST}" ${ARG_DEPENDS}
        COMMENT "FSL: compiling ${ARG_LIST}"
        VERBATIM)
    add_custom_target(${target}_${_name}_fsl DEPENDS "${_stamp}")
    add_dependencies(${target} ${target}_${_name}_fsl)
endfunction()
