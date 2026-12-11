// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Native (C++) behaviors. Script behaviors are registered through the C ABI
// (WaspBehaviorDesc); native ones use this base class plus NativeBehaviorBuilder,
// which generates the same C callbacks, so both run through one code path.
//
//   class Spinner : public wasp::Behavior {
//   public:
//       float speed = 1.f;
//       void OnUpdate(float dt) override { ... Owner().SetRotation(...); }
//   };
//   engine.Behaviors().RegisterNative<Spinner>("Spinner")
//       .Requires(Capability::Transform)
//       .Property<&Spinner::speed>("speed")
//       .Commit();
#include <Wasp3D/Scene/ObjectRef.h>

namespace wasp {

class Behavior {
public:
    virtual ~Behavior() = default;

    virtual void OnStart() {}
    virtual void OnUpdate(float deltaSeconds) { (void)deltaSeconds; }
    virtual void OnDestroy() {}

    const ObjectRef& Owner() const { return m_owner; }

    // Typed access to the host object's native API, e.g. Host<Camera>().
    template <class T>
    T Host() const {
        return m_owner.As<T>();
    }

private:
    template <class>
    friend class NativeBehaviorBuilder;
    ObjectRef m_owner;
};

} // namespace wasp
