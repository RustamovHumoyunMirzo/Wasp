# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Wasp3D: the engine runtime shared library.
#
# Public headers:
#   Include/wasp/     stable C ABI (scripting plugins, editor, foreign languages)
#   Include/Wasp3D/   C++ API (same-toolchain consumers: editor, native modules)
# Private sources: Source/ (mirrors the Include/Wasp3D layout).
#
# Sources are listed explicitly (no GLOB) so adding a file is a reviewed change.

set(WASP3D_SOURCES
    Source/CApi/CApi.cpp
    Source/Core/Assert.cpp
    Source/Core/Log.cpp
    Source/Core/Names.cpp
    Source/Objects/BuiltinTypes.cpp
    Source/Objects/BuiltinTypes.Methods.cpp
    Source/Platform/DynamicLibrary.cpp
    Source/Platform/Environment.cpp
    Source/Platform/FileSystem.cpp
    Source/Platform/PlatformContext.cpp
    Source/Reflection/TypeRegistry.cpp
    Source/Render/Null/NullRenderBackend.cpp
    Source/Render/RenderBackendFactory.cpp
    Source/Resources/AudioLoader.cpp
    Source/Resources/BuiltinMeshes.cpp
    Source/Resources/FontLoader.cpp
    Source/Resources/GltfLoader.cpp
    Source/Resources/Json.cpp
    Source/Resources/Ktx2Loader.cpp
    Source/Resources/TextureTranscode.cpp
    Source/Resources/TextureTranscode.h
    Source/Resources/Cook.cpp
    Source/Resources/CookedAsset.cpp
    Source/Prefab/Prefab.cpp
    Source/Prefab/PrefabFlatten.cpp
    Source/Prefab/PrefabLive.cpp
    Source/Resources/MaterialLoader.cpp
    Source/Resources/ObjLoader.cpp
    Source/Resources/ResourceManager.cpp
    Source/Resources/TextureLoader.cpp
    Source/Runtime/Engine.cpp
    Source/Runtime/GameModules.cpp
    Source/Scene/ObjectRef.cpp
    Source/Scene/Scene.cpp
    Source/Scripting/ScriptHost.cpp
    Source/Serialization/SceneBinary.cpp
    Source/Serialization/SceneDocument.cpp
    Source/Serialization/SceneText.cpp
    Source/Serialization/TextValue.cpp
    Source/TBA/BehaviorRegistry.cpp
)

file(GLOB_RECURSE WASP3D_PUBLIC_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Include/*.h")

if(WASP_BUILD_SHARED)
    add_library(Wasp3D SHARED ${WASP3D_SOURCES} ${WASP3D_PUBLIC_HEADERS})
else()
    add_library(Wasp3D STATIC ${WASP3D_SOURCES} ${WASP3D_PUBLIC_HEADERS})
    target_compile_definitions(Wasp3D PUBLIC WASP_STATIC WASP_STATIC_PLUGINS)
endif()
add_library(Wasp::Wasp3D ALIAS Wasp3D)

target_include_directories(Wasp3D
    PUBLIC  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include>"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_compile_definitions(Wasp3D
    PRIVATE WASP_BUILDING_DLL WASP_VERSION_STRING="${PROJECT_VERSION}"
            $<$<BOOL:${WASP_WITH_THEFORGE}>:WASP_WITH_THEFORGE=1>)
target_link_libraries(Wasp3D PRIVATE Wasp::CompileOptions ${CMAKE_DL_LIBS})

# stb_image (PNG/JPEG, ADR 0016) and stb_truetype (fonts, ADR 0017): the copies bundled with TheForge, which
# is in the source tree in every configuration (with or without the TheForge
# renderer). Third-party code: its own object library, without the engine's
# warnings-as-errors flags. Its objects become part of Wasp3D.
add_library(wasp_stb_image OBJECT Source/Resources/StbImage.c Source/Resources/StbTrueType.c)
target_include_directories(wasp_stb_image PRIVATE
    "${PROJECT_SOURCE_DIR}/ThirdParty/TheForge/Common_3/Utilities/ThirdParty/OpenSource/Nothings")
set_target_properties(wasp_stb_image PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden FOLDER "ThirdParty")
target_sources(Wasp3D PRIVATE $<TARGET_OBJECTS:wasp_stb_image>)
# Basis Universal transcoder (ADR 0024, Apache-2.0, ThirdParty/basis_universal):
# turns Basis KTX2 textures into GPU block formats, and decodes BC/ASTC blocks
# on the CPU when the GPU cannot read them. Third-party code like stb above.
# Its zstd calls resolve to the zstd below (TheForge's). Formats Wasp never
# requests are compiled out. TextureTranscode.cpp is the only engine file that
# includes its headers, with the same definitions.
set(WASP_BASISU_DIR "${PROJECT_SOURCE_DIR}/ThirdParty/basis_universal/transcoder")
if(NOT EXISTS "${WASP_BASISU_DIR}/basisu_transcoder.cpp")
    message(FATAL_ERROR "ThirdParty/basis_universal is missing: run 'git submodule update --init --depth 1'")
endif()
set(WASP_BASISU_DEFINITIONS
    BASISD_SUPPORT_KTX2=1 BASISD_SUPPORT_KTX2_ZSTD=1
    BASISD_SUPPORT_PVRTC1=0 BASISD_SUPPORT_PVRTC2=0 BASISD_SUPPORT_ATC=0 BASISD_SUPPORT_FXT1=0)
add_library(wasp_basisu OBJECT "${WASP_BASISU_DIR}/basisu_transcoder.cpp")
target_compile_definitions(wasp_basisu PRIVATE ${WASP_BASISU_DEFINITIONS})
target_compile_features(wasp_basisu PRIVATE cxx_std_17)
set_target_properties(wasp_basisu PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON FOLDER "ThirdParty")
if(MSVC)
    target_compile_options(wasp_basisu PRIVATE /W0 /bigobj)
else()
    target_compile_options(wasp_basisu PRIVATE -w)
endif()
target_sources(Wasp3D PRIVATE $<TARGET_OBJECTS:wasp_basisu>)
target_include_directories(Wasp3D SYSTEM PRIVATE "${WASP_BASISU_DIR}")
set_source_files_properties(Source/Resources/TextureTranscode.cpp PROPERTIES COMPILE_DEFINITIONS "${WASP_BASISU_DEFINITIONS}")

# zstd (KTX2 supercompression, ADR 0021): the decompressor bundled with
# TheForge. The TheForge library already contains it. Other builds compile a
# copy made here at configure time: TheForge's common/debug.h includes
# TheForge's logging header (which needs TheForge's platform config), so the
# copy replaces that one include. ThirdParty/ itself is never edited.
set(WASP_ZSTD_DIR "${PROJECT_SOURCE_DIR}/ThirdParty/TheForge/Common_3/Utilities/ThirdParty/OpenSource/zstd")
target_include_directories(Wasp3D SYSTEM PRIVATE "${WASP_ZSTD_DIR}")
if(NOT WASP_WITH_THEFORGE)
    set(_wasp_zstd_copy "${CMAKE_BINARY_DIR}/ThirdParty/zstd")
    set(_wasp_zstd_sources
        common/debug.c common/entropy_common.c common/error_private.c common/fse_decompress.c
        common/xxhash.c common/zstd_common.c
        decompress/huf_decompress.c decompress/zstd_ddict.c decompress/zstd_decompress.c decompress/zstd_decompress_block.c)
    file(GLOB _wasp_zstd_headers RELATIVE "${WASP_ZSTD_DIR}" "${WASP_ZSTD_DIR}/*.h" "${WASP_ZSTD_DIR}/common/*.h" "${WASP_ZSTD_DIR}/decompress/*.h")
    set(_wasp_zstd_files)
    foreach(_file ${_wasp_zstd_sources} ${_wasp_zstd_headers})
        file(READ "${WASP_ZSTD_DIR}/${_file}" _content)
        if(_file STREQUAL "common/debug.h")
            string(REPLACE "#include \"../../../../Interfaces/ILog.h\""
                "#define COMPILE_ASSERT(c) { enum { wasp_zstd_static_assert = 1 / (int)(!!(c)) }; } /* Wasp: was TheForge's ILog.h */"
                _content "${_content}")
        endif()
        file(WRITE "${_wasp_zstd_copy}/${_file}.tmp" "${_content}")
        file(COPY_FILE "${_wasp_zstd_copy}/${_file}.tmp" "${_wasp_zstd_copy}/${_file}" ONLY_IF_DIFFERENT)
        file(REMOVE "${_wasp_zstd_copy}/${_file}.tmp")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${WASP_ZSTD_DIR}/${_file}")
    endforeach()
    list(TRANSFORM _wasp_zstd_sources PREPEND "${_wasp_zstd_copy}/")
    add_library(wasp_zstd OBJECT ${_wasp_zstd_sources})
    target_compile_definitions(wasp_zstd PRIVATE ZSTD_DISABLE_ASM=1)
    set_target_properties(wasp_zstd PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden FOLDER "ThirdParty")
    target_sources(Wasp3D PRIVATE $<TARGET_OBJECTS:wasp_zstd>)
endif()
if(WASP_WITH_THEFORGE)
    # The only engine sources that see TheForge (rule: no graphics API types
    # outside Engine/Source/Render/<Backend>/).
    target_sources(Wasp3D PRIVATE
        Source/Render/TheForge/TheForgeRenderBackend.cpp
        Source/Render/TheForge/TheForgeRenderBackend.h)
    wasp_theforge_source_properties(Source/Render/TheForge/TheForgeRenderBackend.cpp) # Objective-C++ on Apple
    target_link_libraries(Wasp3D PRIVATE Wasp::TheForge)
    # Engine shaders and TheForge runtime files: next to Wasp3D (desktop) or in
    # <build>/assets for the APK (Android).
    wasp_add_fsl_shaders(Wasp3D LIST "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/FSL/shaders.list"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/FSL/Mesh.vert.fsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/FSL/Mesh.frag.fsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/FSL/MeshOit.frag.fsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/FSL/MeshShading.h.fsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/FSL/MeshData.h.fsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/FSL/MaterialData.h.fsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/FSL/Fullscreen.vert.fsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/FSL/OitComposite.frag.fsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/FSL/Wasp.srt.h")
    wasp_copy_theforge_runtime(Wasp3D)
endif()

set_target_properties(Wasp3D PROPERTIES
    OUTPUT_NAME "Wasp3D"
    PREFIX "${WASP_LIBRARY_PREFIX}" # Wasp3D.dll / .so / .dylib (static: Wasp3D.lib / Wasp3D.a); Android: libWasp3D.so
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    FOLDER "Engine")

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${WASP3D_SOURCES} ${WASP3D_PUBLIC_HEADERS})

# C ABI consumers (script plugins, C hosts) link this: it brings only the C
# headers' include path plus the Wasp3D import library.
add_library(wasp_capi INTERFACE)
add_library(Wasp::CApi ALIAS wasp_capi)
target_link_libraries(wasp_capi INTERFACE Wasp3D)
