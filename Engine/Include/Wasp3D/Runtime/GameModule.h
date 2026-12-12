// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Native game modules (ADR 0013): a game's own C++ object types and behaviors,
// registered at engine start-up next to the built-ins, before the type registry
// is locked. Script plugins add behaviors through the stable C ABI; game modules
// can also add *types* (native data structs), so they use the C++ API and must
// be built with the same toolchain, configuration and Wasp version as Wasp3D.
// The engine checks that with kGameModuleAbiTag and refuses a mismatch.
//
//   // MyGame.cpp, built as a shared library (WASP_BUILD_SHARED) or a static one
//   static wasp::Result RegisterTypes(wasp::TypeRegistry& types) {
//       types.Register<TurretData, wasp::MeshObjectData>("Turret", "MeshObject")
//           .Field<&TurretData::range>("range");
//       return wasp::Result::Ok();
//   }
//   static wasp::Result RegisterBehaviors(wasp::Engine& engine) {
//       return engine.Behaviors().RegisterNative<Aim>("Aim").AllowOn("Turret").Commit();
//   }
//   WASP_GAME_MODULE(MyGame, RegisterTypes, RegisterBehaviors)
//
// Loading: EngineConfig::gameModules (library paths) or, in static builds
// (iOS), EngineConfig::staticGameModules with WASP_DECLARE_GAME_MODULE(MyGame)
// and WaspGameModule_MyGame(). C hosts: wasp_engine_create_with_modules.
// <string> first (it reaches yvals.h on MSVC): the standard library macros the ABI tag reads (_ITERATOR_DEBUG_LEVEL,
// __GLIBCXX__, _LIBCPP_VERSION) must be defined before this header tests them,
// in every translation unit, or two copies of the tag would differ.
#include <string>

#include <Wasp3D/Core/Result.h>
#include <wasp/wasp.h>

namespace wasp {

class Engine;
class TypeRegistry;

// Bump when the C++ API changes in a way that breaks compiled modules (layout of
// TypeInfo/FieldInfo/BehaviorInfo, TypeBuilder or NativeBehaviorBuilder output).
constexpr int kGameModuleCppApiVersion = 1;

#define WASP_GM_STR2(x) #x
#define WASP_GM_STR(x) WASP_GM_STR2(x)
#if defined(_MSC_VER) && !defined(__clang__)
#    define WASP_GM_COMPILER "msvc" WASP_GM_STR(_MSC_VER)
#elif defined(__clang__)
#    define WASP_GM_COMPILER "clang" WASP_GM_STR(__clang_major__)
#elif defined(__GNUC__)
#    define WASP_GM_COMPILER "gcc" WASP_GM_STR(__GNUC__)
#else
#    define WASP_GM_COMPILER "unknown"
#endif
#if defined(_LIBCPP_VERSION)
#    define WASP_GM_STDLIB "libc++"
#elif defined(__GLIBCXX__)
#    define WASP_GM_STDLIB "libstdc++"
#elif defined(_MSVC_STL_VERSION)
#    define WASP_GM_STDLIB "msstl"
#else
#    define WASP_GM_STDLIB "stdlib"
#endif
#if defined(_ITERATOR_DEBUG_LEVEL)
#    define WASP_GM_DEBUG "-idl" WASP_GM_STR(_ITERATOR_DEBUG_LEVEL) // MSVC: debug and release STL layouts differ
#else
#    define WASP_GM_DEBUG ""
#endif

// Identifies everything a C++ module must share with Wasp3D. Compiled into both.
constexpr const char* kGameModuleAbiTag =
    "wasp-cpp" WASP_GM_STR(1) "/api" WASP_GM_STR(WASP_API_VERSION) "/" WASP_GM_COMPILER "/" WASP_GM_STDLIB WASP_GM_DEBUG;
static_assert(kGameModuleCppApiVersion == 1, "update the literal in kGameModuleAbiTag together with kGameModuleCppApiVersion");

struct GameModule {
    const char* abiTag = kGameModuleAbiTag;
    const char* name = "";
    // Before the type registry is finalized: register object types.
    Result (*registerTypes)(TypeRegistry& types) = nullptr;
    // After: register native behaviors (engine.Behaviors()), look up types.
    Result (*registerBehaviors)(Engine& engine) = nullptr;
    // Before the engine releases the module (scenes are already gone).
    void (*shutdown)(Engine& engine) = nullptr;
};

// Name of the entry point a shared module exports.
constexpr const char* kGameModuleEntryPoint = "WaspGameModuleEntry";
using GameModuleEntryFn = const GameModule* (*)();

} // namespace wasp

#if defined(_WIN32)
#    define WASP_GAME_MODULE_EXPORT __declspec(dllexport)
#else
#    define WASP_GAME_MODULE_EXPORT __attribute__((visibility("default")))
#endif

// Declares a statically linked module's accessor (for the host, static builds).
#define WASP_DECLARE_GAME_MODULE(Name) extern "C" const ::wasp::GameModule* WaspGameModule_##Name()

// Defines the module. RegisterTypesFn / RegisterBehaviorsFn may be nullptr.
#if defined(WASP_STATIC)
#    define WASP_GAME_MODULE_ENTRY(Name)
#else
#    define WASP_GAME_MODULE_ENTRY(Name) \
        extern "C" WASP_GAME_MODULE_EXPORT const ::wasp::GameModule* WaspGameModuleEntry() { return WaspGameModule_##Name(); }
#endif
#define WASP_GAME_MODULE_EX(Name, RegisterTypesFn, RegisterBehaviorsFn, ShutdownFn)                              \
    WASP_DECLARE_GAME_MODULE(Name);                                                                               \
    extern "C" const ::wasp::GameModule* WaspGameModule_##Name() {                                                \
        static const ::wasp::GameModule module{::wasp::kGameModuleAbiTag, #Name, RegisterTypesFn, RegisterBehaviorsFn, \
                                               ShutdownFn};                                                       \
        return &module;                                                                                           \
    }                                                                                                             \
    WASP_GAME_MODULE_ENTRY(Name)
#define WASP_GAME_MODULE(Name, RegisterTypesFn, RegisterBehaviorsFn) \
    WASP_GAME_MODULE_EX(Name, RegisterTypesFn, RegisterBehaviorsFn, nullptr)
