# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Lua 5.4 scripting (ADR 0026). The interpreter (ThirdParty/lua, MIT) is
# compiled into the plugin: no JIT, so it runs everywhere including iOS.
set(WASP_LUA_DIR "${PROJECT_SOURCE_DIR}/ThirdParty/lua")
if(NOT EXISTS "${WASP_LUA_DIR}/lua.h")
    message(FATAL_ERROR "ThirdParty/lua is missing: run 'git submodule update --init --depth 1'")
endif()

# Core and standard libraries; lua.c, luac.c, onelua.c and ltests.c are left out.
set(_wasp_lua_sources
    lapi.c lcode.c lctype.c ldebug.c ldo.c ldump.c lfunc.c lgc.c llex.c lmem.c
    lobject.c lopcodes.c lparser.c lstate.c lstring.c ltable.c ltm.c lundump.c
    lvm.c lzio.c lauxlib.c lbaselib.c lcorolib.c ldblib.c liolib.c lmathlib.c
    loadlib.c loslib.c lstrlib.c ltablib.c lutf8lib.c linit.c)
list(TRANSFORM _wasp_lua_sources PREPEND "${WASP_LUA_DIR}/")
add_library(wasp_lua OBJECT ${_wasp_lua_sources})
set_target_properties(wasp_lua PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden FOLDER "ThirdParty")
# Third-party code: its own warning level, not the engine's warnings-as-errors.
if(MSVC)
    target_compile_options(wasp_lua PRIVATE /W0)
else()
    target_compile_options(wasp_lua PRIVATE -w)
endif()
# POSIX goodies (mkstemp, popen) where they exist; no dlopen: scripts cannot
# load native modules. iOS has no system().
if(APPLE OR ANDROID OR (UNIX AND NOT APPLE))
    target_compile_definitions(wasp_lua PRIVATE LUA_USE_POSIX)
endif()
if(IOS)
    target_compile_definitions(wasp_lua PRIVATE LUA_USE_IOS)
endif()

# The value-type prelude (LuaPrelude.lua), embedded as bytes at configure time.
set(_wasp_prelude "${CMAKE_CURRENT_SOURCE_DIR}/LuaPrelude.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_wasp_prelude}")
file(READ "${_wasp_prelude}" _wasp_prelude_hex HEX)
string(LENGTH "${_wasp_prelude_hex}" _wasp_prelude_len)
math(EXPR _wasp_prelude_size "${_wasp_prelude_len} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _wasp_prelude_bytes "${_wasp_prelude_hex}")
string(REGEX REPLACE "((0x..,){24})" "\\1\n    " _wasp_prelude_bytes "${_wasp_prelude_bytes}")
set(_wasp_prelude_header "${CMAKE_CURRENT_BINARY_DIR}/generated/LuaPrelude.h")
file(CONFIGURE OUTPUT "${_wasp_prelude_header}" CONTENT
"/* Generated from Scripting/Lua/LuaPrelude.lua by CMake. Do not edit. */
static const char kLuaPrelude[] = {
    @_wasp_prelude_bytes@ 0x00};
static const size_t kLuaPreludeSize = @_wasp_prelude_size@;
" @ONLY)

wasp_add_script_plugin(Lua SOURCES LuaLanguage.c LuaPrelude.lua $<TARGET_OBJECTS:wasp_lua>)
target_include_directories(WaspScriptLua SYSTEM PRIVATE "${WASP_LUA_DIR}")
target_include_directories(WaspScriptLua PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
set_source_files_properties(LuaPrelude.lua PROPERTIES HEADER_FILE_ONLY ON)
if(UNIX AND NOT APPLE)
    target_link_libraries(WaspScriptLua PRIVATE m)
endif()
