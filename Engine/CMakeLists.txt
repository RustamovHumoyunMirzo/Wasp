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
                "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/FSL/Wasp.srt.h")
    wasp_copy_theforge_runtime(Wasp3D)
endif()

set_target_properties(Wasp3D PROPERTIES
    OUTPUT_NAME "Wasp3D"
    PREFIX ""            # Wasp3D.dll / .so / .dylib (static: Wasp3D.lib / Wasp3D.a)
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    FOLDER "Engine")

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${WASP3D_SOURCES} ${WASP3D_PUBLIC_HEADERS})

# C ABI consumers (script plugins, C hosts) link this: it brings only the C
# headers' include path plus the Wasp3D import library.
add_library(wasp_capi INTERFACE)
add_library(Wasp::CApi ALIAS wasp_capi)
target_link_libraries(wasp_capi INTERFACE Wasp3D)
