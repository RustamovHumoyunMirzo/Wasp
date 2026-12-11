// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Internal: conversions between C ABI opaque handles and C++ engine objects.
// The opaque C structs are never defined; pointers are reinterpreted.
#include <Wasp3D/Reflection/TypeInfo.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>
#include <Wasp3D/TBA/BehaviorRegistry.h>

namespace wasp {

inline WaspEngine* ToC(Engine* e) { return reinterpret_cast<WaspEngine*>(e); }
inline WaspScene* ToC(Scene* s) { return reinterpret_cast<WaspScene*>(s); }
inline const WaspType* ToC(const TypeInfo* t) { return reinterpret_cast<const WaspType*>(t); }
inline const WaspField* ToC(const FieldInfo* f) { return reinterpret_cast<const WaspField*>(f); }
inline const WaspMethod* ToC(const MethodInfo* m) { return reinterpret_cast<const WaspMethod*>(m); }
inline const WaspBehaviorType* ToC(const BehaviorInfo* b) { return reinterpret_cast<const WaspBehaviorType*>(b); }

inline Engine* FromC(WaspEngine* e) { return reinterpret_cast<Engine*>(e); }
inline const Engine* FromC(const WaspEngine* e) { return reinterpret_cast<const Engine*>(e); }
inline Scene* FromC(WaspScene* s) { return reinterpret_cast<Scene*>(s); }
inline const Scene* FromC(const WaspScene* s) { return reinterpret_cast<const Scene*>(s); }
inline const TypeInfo* FromC(const WaspType* t) { return reinterpret_cast<const TypeInfo*>(t); }
inline const FieldInfo* FromC(const WaspField* f) { return reinterpret_cast<const FieldInfo*>(f); }
inline const MethodInfo* FromC(const WaspMethod* m) { return reinterpret_cast<const MethodInfo*>(m); }
inline const BehaviorInfo* FromC(const WaspBehaviorType* b) { return reinterpret_cast<const BehaviorInfo*>(b); }

} // namespace wasp
