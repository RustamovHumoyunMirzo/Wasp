# Object model: the Typed-Behavior Architecture in code

This page maps each pillar of [`ConceptTBA.txt`](../../ConceptTBA.txt) to the implementation.

## A. Strict type specialization → `TypeInfo` + native data structs

Every object has exactly one concrete **type**, registered in `TypeRegistry`:

```
Object (abstract)        Transform           name, active, position, rotation, scale
├─ EmptyObject           + Logic
├─ Camera                + Camera            fov, near, far, orthographic, …
├─ MeshObject            + Renderable, Physics   mesh, material, visible, …
├─ AudioEmitter          + Audio             clip, volume, pitch, loop, …
└─ GuiElement (abstract) + Gui               size, anchor, visible
   └─ GuiText            + Text              text, font, fontSize, color
      └─ Button          + Interactive       interactable, hoverColor, …, clickCount
```

- A type's identity fields live in its **native data struct** (`CameraData`, …).
  The inspector shows those fields directly: there is no component list.
- Derived types extend the parent's struct (`ButtonData : GuiTextData`), using
  single, non-virtual inheritance. The registry verifies the layout at
  registration.
- Abstract types (`Object`, `GuiElement`) cannot be instantiated.
- Typed wrappers (`Camera`, `Button`, … deriving `ObjectRef`) are the **native
  API**: `cam.Native().fovDegrees = 70`, `audio.Play()`. Script code reaches the
  same API through reflection.

## B. Behaviors instead of components → `BehaviorInfo`, capabilities

- A **capability** (`Capability::Audio`, …; `WASP_CAP_*` in C) states what a type
  natively *is able to do*. Capabilities accumulate down the hierarchy.
- A **behavior** declares `required` capabilities and, optionally, a whitelist of
  allowed types. `CanAttach(behavior, type)` holds when the type is concrete, has
  every required capability, and matches the whitelist (subtypes included).
- Examples (from the tests): `Ragdoll` (Physics + Renderable) cannot go on a
  `Camera`; `Doppler` (Audio) cannot go on a `Button`; `GameManager` (Logic) goes
  only on an `EmptyObject`; `Spinner` (Transform) goes anywhere.
- The editor's "Add Behavior" menu is `BehaviorRegistry::CompatibleWith(type)`,
  so invalid states cannot be authored. `Scene::AddBehavior` enforces the same rule
  at runtime and returns `IncompatibleBehavior`.
- Native C++ behaviors and script behaviors are both `BehaviorInfo` entries with
  the same callback table (`create / destroy / onStart / onUpdate / onDestroy`), so
  there is one code path for every language.

Lifecycle: `create` when attached → `onStart` before the first update →
`onUpdate` each frame while the owner is active → `onDestroy` + `destroy` when it
is removed or its owner is destroyed.

## C. The Empty Object

`EmptyObject` has no native data and is the only built-in type with
`Capability::Logic`. It hosts managers, spawners, trigger volumes and state
machines, and it acts as a logical group parent.

## D. Unrestricted scene graph

`Scene::SetParent` accepts any pair of objects and rejects only cycles. A
`MeshObject` under a `Camera` (view-model weapon) and a `GuiText` under a
`MeshObject` (health bar) are both valid. World matrices are resolved every frame
in `Scene::UpdateTransforms`.

## Storage (why TBA is also fast)

| Store | Contents | Notes |
|---|---|---|
| `m_records` | `ObjectRecord` per slot: common data + hierarchy links + behavior slots | free-list reuse |
| `m_pools[type]` | dense array of that type's native struct | swap-remove keeps it contiguous |
| `m_behaviors` | behavior instance slots | updated in slot order |

`ObjectId` = {index, generation}. Destroying an object bumps the generation, so
stale handles never alias new objects. Systems iterate a single type contiguously
with `Scene::ForEachOfType` (the renderer walks cameras and meshes this way)
without touching unrelated objects. The engine knows exactly which data belongs to
which type.

Destroying or removing behaviors *during* an update is deferred until the update
ends. Behavior callbacks may create objects, so engine code re-resolves records
after every callback.
