# Adding a native (C++) behavior

```cpp
#include <Wasp3D/Wasp3D.h>

class Bobbing : public wasp::Behavior {
public:
    float height = 0.5f;
    float speed = 2.f;

    void OnStart() override { m_origin = Owner().Position(); }
    void OnUpdate(float dt) override {
        m_time += dt;
        Owner().SetPosition(m_origin + wasp::Vec3{0, height * std::sin(m_time * speed), 0});
    }

private:
    wasp::Vec3 m_origin;
    float m_time = 0;
};

engine.Behaviors().RegisterNative<Bobbing>("Bobbing")
    .Requires(wasp::Capability::Transform)          // what the host must BE able to do
    .Property<&Bobbing::height>("height", "Amplitude in world units")
    .Property<&Bobbing::speed>("speed")
    .Commit();
```

- Choose the **narrowest** capabilities that express what the behavior needs.
  Standalone logic (managers, spawners) requires `Capability::Logic`, which
  restricts it to `EmptyObject`.
- Use `AllowOn("TypeName")` only to restrict further, for type-specific behaviors.
- Use the host's native API with `Host<Camera>()` instead of reflection in C++.
- Destroying objects (including the owner) inside `OnUpdate` is safe: it is
  deferred until the update ends.

Script behaviors follow the same rules. Their language plugin registers them
through `wasp_behavior_register`.
