# Prefabs

A prefab is a reusable object subtree stored as a file. Instances placed in a
scene stay **linked** to it: values that differ from the prefab are
**overrides**, and everything else follows when the prefab changes.
Decision record: [ADR 0019](../Decisions/0019-prefabs.md).

## Files

A prefab is either:

- a **`.wprefab`** file: the scene text format (`wasp-scene 2`,
  [Serialization](Serialization.md)) with exactly one root, and an `id` on
  every `object` and `instance`; or
- a **glTF file** (`.gltf`/`.glb`): an `EmptyObject` root named after the file
  stem, holding the node hierarchy. Nodes with a mesh become `MeshObject`s
  (`mesh "robot.gltf#mesh=0"`, a single mesh without node transforms, and
  `material "robot.gltf#material=2"`); the others become `EmptyObject`s. A mesh
  with several primitives shows the first on the node. Each other primitive is a
  child `MeshObject` ("<node> part <P>", `#mesh=M&primitive=P`) with its own
  material ([ADR 0020](../Decisions/0020-gltf-materials-and-parts.md)). Name,
  position, rotation and scale come from the node; matrices are decomposed.

```
# Wasp prefab
wasp-scene 2
object EmptyObject
    id 1
    name "Car"
    instance "Prefabs/wheel.wprefab"   # a nested prefab
        id 10
        name "FrontWheel"              # override on the nested root
        override 2                     # override on object 2 of wheel.wprefab
            color 1 0 0 1
        end
    end
    object EmptyObject
        id 3
        name "Driver"
    end
end
```

A **variant** is a prefab whose root is an `instance` of another prefab:

```
wasp-scene 2
instance "Prefabs/car.wprefab"
    id 1
    name "PoliceCar"
    override 10/2          # the front tire: object 2 inside nested instance 10
        color 0 0 1 1
    end
    remove 3               # no driver
end
```

## Instance blocks (scenes and prefabs)

| Line | Meaning |
|---|---|
| `instance "<path>"` … `end` | an instance of the prefab |
| `id N` | file id of the root, as with `object` |
| `<field> <value>` | override on the root |
| `override <node>` … `end` | overrides on an inner object: fields, `id`, behavior lines, added children |
| `remove <node>` | that object (and its subtree) is not in this instance |
| `behavior-override <i>` … `end` | changed properties of the prefab's i-th behavior |
| `remove-behavior <i>` | the prefab's i-th behavior is not on this object |
| `behavior Name` … `end` | a behavior added to the instance |
| `object` / `instance` blocks | children added to the instance |

**Node paths** name objects inside a prefab: the file `id` (`3`); a node inside a
nested instance is `<instance id>/<its path there>` (`10/2`). A nested
instance's root is just its id (`10`). Paths stay valid while the prefab file
keeps its ids, so overrides survive edits to the prefab. An override whose node
no longer exists is dropped with a warning.

Inside a prefab, object references (`@3`) point within the prefab, and each
instance gets its own copies. A scene may reference objects inside an instance:
the writer gives them an `id` in an `override` block.

## Linking and overrides

Each object of an instance records its instance root and node path
(`ObjectRecord::prefabInstance`, `prefabNode`). The scene keeps a table of
instances (`Scene::PrefabInstance(root)`): the prefab path, its resource handle,
the flattened prefab the instance was last synced to, and its revision.

Overrides are **not stored**: they are the difference between the live objects
and the synced prefab, computed when a scene is saved or queried
(`IsPrefabOverride`, `PrefabOverrides`). Editing an instance therefore needs no
bookkeeping, and every edit path (inspector, scripts, C ABI) behaves the same.
Fields the prefab file leaves out compare against the type's default. Behaviors
are matched to the prefab's by name, in order.

## Propagation

Prefabs are resources (`ResourceKind::Prefab`). Nested prefabs are resolved
when a prefab loads (on the loader thread). The result is a **flat**
`PrefabAsset`: one node per object, values kept as text. A prefab records the
files it read (nested prefabs, glTF files), so `Reload` of any of them reloads
every prefab built from it, transitively.

`Engine::Tick` calls `SyncPrefabInstances` for every scene. Each instance whose
prefab revision changed is updated **in place**, against the old and new
flattened prefab:

- A field changes only where the object still has the old prefab value. Overrides win.
- New prefab objects and behaviors appear. Objects and behaviors the prefab
  dropped (or whose type changed) are destroyed. Objects that an instance
  removed stay removed, and objects added to the instance stay.
- Object ids are kept, so handles held by scripts stay valid.

## Operations

`<Wasp3D/Prefab/Prefab.h>` and the C ABI:

| C++ | C ABI | |
|---|---|---|
| `InstantiatePrefab(scene, path, parent, root)` | `wasp_prefab_instantiate` | loads synchronously |
| `CreatePrefab(scene, root, path)` | `wasp_prefab_create` | writes `root` as a new `.wprefab`; it becomes an instance; instances inside become nested prefabs |
| `ApplyPrefabInstance(scene, root)` | `wasp_prefab_apply` | writes the instance back into its prefab (a variant writes the variant); added objects join the prefab; refused for glTF prefabs |
| `RevertPrefabOverride(scene, object, field)` | `wasp_prefab_revert` | one field, or (empty / `NULL`) all fields and behavior properties |
| `UnpackPrefabInstance(scene, root)` | `wasp_prefab_unpack` | keeps the objects, drops the link |
| `PrefabInstanceRootOf`, `PrefabPathOf` | `wasp_prefab_instance_root` | |
| `IsPrefabOverride`, `PrefabOverrides` | `wasp_prefab_is_override` | |
| `SyncPrefabInstances(scene)` | (automatic in `wasp_engine_tick`) | |

Create and apply write the file atomically, reload the prefab and sync every
scene. Prefab paths are relative to the content directory
([Resources](Resources.md)).

## Limits and rules

- Nesting depth 32. A prefab containing itself (directly or through others) is an error.
- Binary scenes (`.wsceneb`) store instances expanded, without links: they are
  the shipped format, built from text scenes.
- A scene text file is written as version 1 when it has no instances, so older
  readers still read it. Version 1 files load unchanged.
