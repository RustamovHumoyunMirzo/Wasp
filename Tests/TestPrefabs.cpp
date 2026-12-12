// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
// Prefabs (ADR 0019): instances, overrides, propagation, apply/revert/unpack,
// nesting, variants, glTF sources and the scene text format around them.
#include "TestHelpers.h"

#include <Wasp3D/Prefab/Prefab.h>
#include <Wasp3D/Serialization/SceneText.h>
#include <wasp/wasp.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace wasp;

namespace {

struct Spin : Behavior {
    float speed = 1.f;
    ObjectId target;
};

void RegisterSpin(Engine& engine) {
    if (engine.Behaviors().Find("Spin")) return;
    (void)engine.Behaviors()
        .RegisterNative<Spin>("Spin")
        .Requires(Capability::Transform)
        .Property<&Spin::speed>("speed")
        .Property<&Spin::target>("target")
        .Commit(nullptr);
}

struct PrefabContent {
    std::filesystem::path root;
    PrefabContent() {
        std::error_code ec;
        root = std::filesystem::temp_directory_path(ec) / "wasp_test_prefabs";
        std::filesystem::remove_all(root, ec);
        std::filesystem::create_directories(root / "Prefabs", ec);
    }
    ~PrefabContent() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    void Write(const char* name, const std::string& bytes) const { std::ofstream(root / name, std::ios::binary) << bytes; }
    std::string Read(const char* name) const {
        std::ifstream in(root / name, std::ios::binary);
        std::stringstream s;
        s << in.rdbuf();
        return s.str();
    }
};

struct Fixture {
    PrefabContent content;
    std::unique_ptr<Engine> engine = MakeTestEngine();
    Scene* scene = nullptr;
    Fixture() {
        if (!engine) return;
        RegisterSpin(*engine);
        engine->Resources().SetContentDirectory(content.root.string());
        engine->Resources().SetAsyncLoading(false);
        scene = engine->CreateScene("Prefabs");
    }
};

ObjectId Make(Scene& scene, const char* type, const char* name, ObjectId parent = {}) {
    ObjectId id;
    WASP_CHECK(scene.Create(type, name, parent, id).IsOk());
    return id;
}

void Set(Scene& scene, ObjectId id, const char* field, const Value& value) {
    const FieldInfo* info = scene.Record(id)->type->FindField(field);
    WASP_CHECK(info && scene.SetField(id, *info, value).IsOk());
}

Value Get(const Scene& scene, ObjectId id, const char* field) {
    Value value;
    const FieldInfo* info = scene.Record(id)->type->FindField(field);
    WASP_CHECK(info && scene.GetField(id, *info, value).IsOk());
    return value;
}

std::string Name(const Scene& scene, ObjectId id) { return scene.Record(id)->name; }

// The n-th child (0-based).
ObjectId Child(const Scene& scene, ObjectId id, int n = 0) {
    ObjectId c = scene.Record(id)->firstChild;
    for (int i = 0; i < n && c.IsValid(); ++i) c = scene.Record(c)->nextSibling;
    return c;
}

ObjectId FindChild(const Scene& scene, ObjectId id, const std::string& name) {
    if (!id.IsValid()) return {};
    for (ObjectId c = scene.Record(id)->firstChild; c.IsValid(); c = scene.Record(c)->nextSibling)
        if (scene.Record(c)->name == name) return c;
    return {};
}

int ChildCount(const Scene& scene, ObjectId id) {
    int n = 0;
    for (ObjectId c = scene.Record(id)->firstChild; c.IsValid(); c = scene.Record(c)->nextSibling) ++n;
    return n;
}

Color ColorOf(const Scene& scene, ObjectId id) {
    Color c;
    Get(scene, id, "color").Get(c);
    return c;
}

bool Near(f32 a, f32 b) { return a - b < 1e-5f && b - a < 1e-5f; }

int Count(const std::string& text, const std::string& what) {
    int n = 0;
    for (usize at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) ++n;
    return n;
}

const Color kRed{1, 0, 0, 1};
const Color kBlue{0, 0, 1, 1};

// "Enemy" (EmptyObject, Spin targeting its Eye) > "Body" (MeshObject) > "Eye" (Camera).
ObjectId BuildEnemy(Scene& scene) {
    const ObjectId enemy = Make(scene, "EmptyObject", "Enemy");
    const ObjectId body = Make(scene, "MeshObject", "Body", enemy);
    const ObjectId eye = Make(scene, "Camera", "Eye", body);
    Set(scene, body, "mesh", Value::Of(std::string_view("builtin:sphere")));
    WASP_CHECK(scene.AddBehavior(enemy, *scene.GetEngine().Behaviors().Find("Spin")).IsOk());
    WASP_CHECK(scene.SetBehaviorProperty(enemy, 0, "target", Value::Of(eye)).IsOk());
    WASP_CHECK(scene.SetBehaviorProperty(enemy, 0, "speed", Value::Of(2.f)).IsOk());
    return enemy;
}

} // namespace

WASP_TEST(PrefabCreateInstantiateOverrideAndSave) {
    Fixture f;
    WASP_REQUIRE(f.scene);
    Scene& scene = *f.scene;
    const ObjectId original = BuildEnemy(scene);
    WASP_REQUIRE(CreatePrefab(scene, original, "Prefabs/enemy.wprefab").IsOk());
    WASP_CHECK(PrefabInstanceRootOf(scene, original) == original); // the source became an instance
    WASP_CHECK(PrefabInstanceRootOf(scene, Child(scene, original)) == original);
    WASP_CHECK(PrefabPathOf(scene, Child(scene, original)) == "Prefabs/enemy.wprefab");
    const std::string file = f.content.Read("Prefabs/enemy.wprefab");
    WASP_CHECK(file.find("wasp-scene 2") != std::string::npos && Count(file, "    id ") >= 3);

    ObjectId a, b;
    WASP_REQUIRE(InstantiatePrefab(scene, "Prefabs/enemy.wprefab", {}, a).IsOk());
    WASP_REQUIRE(InstantiatePrefab(scene, "Prefabs/enemy.wprefab", {}, b).IsOk());
    const ObjectId aBody = Child(scene, a), aEye = Child(scene, aBody);
    WASP_CHECK(Name(scene, a) == "Enemy" && Name(scene, aBody) == "Body" && Name(scene, aEye) == "Eye");
    // A reference inside the prefab points into the same instance.
    Value target;
    WASP_CHECK(scene.GetBehaviorProperty(a, 0, "target", target).IsOk());
    ObjectId t;
    WASP_CHECK(target.Get(t) && t == aEye);

    // Overrides: any difference from the prefab.
    Set(scene, a, "position", Value::Of(Vec3{5, 0, 0}));
    Set(scene, aBody, "color", Value::Of(kRed));
    WASP_CHECK(scene.SetBehaviorProperty(a, 0, "speed", Value::Of(9.f)).IsOk());
    WASP_CHECK(IsPrefabOverride(scene, aBody, "color") && !IsPrefabOverride(scene, aBody, "mesh"));
    WASP_CHECK(PrefabOverrides(scene, aBody) == std::vector<std::string>{"color"});
    WASP_CHECK(PrefabOverrides(scene, Child(scene, b)).empty());
    const ObjectId added = Make(scene, "EmptyObject", "Hat", aEye); // an object added to an instance
    // References across the instance boundary, both ways.
    const ObjectId watcher = Make(scene, "EmptyObject", "Watcher");
    WASP_CHECK(scene.AddBehavior(watcher, *f.engine->Behaviors().Find("Spin")).IsOk());
    const ObjectId bEye = Child(scene, Child(scene, b));
    WASP_CHECK(scene.SetBehaviorProperty(watcher, 0, "target", Value::Of(bEye)).IsOk()); // into b, which has no overrides
    WASP_CHECK(scene.SetBehaviorProperty(a, 0, "target", Value::Of(watcher)).IsOk());   // out of a

    std::string text;
    WASP_REQUIRE(SaveSceneText(scene, text).IsOk());
    WASP_CHECK(Count(text, "instance \"Prefabs/enemy.wprefab\"") == 3);
    WASP_CHECK(text.find("override") != std::string::npos && text.find("behavior-override 0") != std::string::npos);
    WASP_CHECK(Count(text, "mesh ") == 0); // unchanged values are not repeated
    WASP_CHECK(text.find("\"Hat\"") != std::string::npos);
    (void)added;

    Scene* copy = f.engine->CreateScene("Copy");
    WASP_REQUIRE(LoadSceneText(*copy, text).IsOk());
    std::vector<ObjectId> roots = copy->PrefabInstanceRoots();
    WASP_REQUIRE(roots.size() == 3);
    const ObjectId ca = roots[1];
    const ObjectId caBody = Child(*copy, ca), caEye = Child(*copy, caBody);
    Vec3 p;
    WASP_CHECK(Get(*copy, ca, "position").Get(p) && p.x == 5.f);
    WASP_CHECK(ColorOf(*copy, caBody) == kRed && IsPrefabOverride(*copy, caBody, "color"));
    WASP_CHECK(FindChild(*copy, caEye, "Hat").IsValid() && !PrefabInstanceRootOf(*copy, FindChild(*copy, caEye, "Hat")).IsValid());
    Value speed;
    WASP_CHECK(copy->GetBehaviorProperty(ca, 0, "speed", speed).IsOk() && speed.as.number == 9.0);
    const ObjectId copyWatcher = FindChild(*copy, {}, "Watcher");
    (void)copyWatcher;
    ObjectId watcherCopy;
    for (ObjectId r = copy->FirstRoot(); r.IsValid(); r = copy->Record(r)->nextSibling)
        if (copy->Record(r)->name == "Watcher") watcherCopy = r;
    WASP_REQUIRE(watcherCopy.IsValid());
    WASP_CHECK(copy->GetBehaviorProperty(ca, 0, "target", target).IsOk() && target.Get(t) && t == watcherCopy);
    WASP_CHECK(copy->GetBehaviorProperty(watcherCopy, 0, "target", target).IsOk() && target.Get(t) &&
               t == Child(*copy, Child(*copy, roots[2])));
    // Saving the copy gives the same text.
    std::string again;
    WASP_REQUIRE(SaveSceneText(*copy, again).IsOk());
    WASP_CHECK(again == text);
}

WASP_TEST(PrefabChangesReachInstancesAndKeepOverrides) {
    Fixture f;
    WASP_REQUIRE(f.scene);
    Scene& scene = *f.scene;
    f.content.Write("Prefabs/tower.wprefab", R"(wasp-scene 2
object EmptyObject
    id 1
    name "Tower"
    object MeshObject
        id 2
        name "Top"
        color 1 1 1 1
    end
    object EmptyObject
        id 3
        name "Flag"
    end
end
)");
    ObjectId a, b;
    WASP_REQUIRE(InstantiatePrefab(scene, "Prefabs/tower.wprefab", {}, a).IsOk());
    WASP_REQUIRE(InstantiatePrefab(scene, "Prefabs/tower.wprefab", {}, b).IsOk());
    const ObjectId aTop = FindChild(scene, a, "Top"), bTop = FindChild(scene, b, "Top");
    Set(scene, aTop, "color", Value::Of(kRed));      // override in a
    scene.Destroy(FindChild(scene, b, "Flag"));       // b removes the flag
    const ObjectId extra = Make(scene, "EmptyObject", "Extra", a); // a adds an object

    f.content.Write("Prefabs/tower.wprefab", R"(wasp-scene 2
object EmptyObject
    id 1
    name "Tower"
    object MeshObject
        id 2
        name "Top"
        color 0 0 1 1
        scale 2 2 2
    end
    object EmptyObject
        id 3
        name "Banner"
    end
    object Camera
        id 4
        name "Lookout"
    end
end
)");
    WASP_REQUIRE(f.engine->Resources().Reload("Prefabs/tower.wprefab").IsOk());
    f.engine->Tick(0.f); // Engine::Tick syncs instances

    Vec3 s;
    WASP_CHECK(scene.IsAlive(aTop) && scene.IsAlive(bTop)); // updated in place: same objects
    WASP_CHECK(ColorOf(scene, aTop) == kRed);               // override kept
    WASP_CHECK(ColorOf(scene, bTop) == kBlue);              // follows the prefab
    WASP_CHECK(Get(scene, aTop, "scale").Get(s) && s.x == 2.f);
    WASP_CHECK(FindChild(scene, a, "Banner").IsValid() && !FindChild(scene, b, "Banner").IsValid()); // b's removal kept
    WASP_CHECK(FindChild(scene, a, "Lookout").IsValid() && FindChild(scene, b, "Lookout").IsValid()); // new object in both
    WASP_CHECK(scene.IsAlive(extra) && scene.Record(extra)->parent == a);

    // The prefab drops an object: it leaves every instance.
    f.content.Write("Prefabs/tower.wprefab", "wasp-scene 2\nobject EmptyObject\n id 1\n name \"Tower\"\n object MeshObject\n  id 2\n  name \"Top\"\n  color 0 0 1 1\n  scale 2 2 2\n end\nend\n");
    WASP_REQUIRE(f.engine->Resources().Reload("Prefabs/tower.wprefab").IsOk());
    SyncPrefabInstances(scene);
    WASP_CHECK(ChildCount(scene, a) == 2 && ChildCount(scene, b) == 1); // a: Top + Extra
    WASP_CHECK(ColorOf(scene, aTop) == kRed);
}

WASP_TEST(PrefabApplyRevertAndUnpack) {
    Fixture f;
    WASP_REQUIRE(f.scene);
    Scene& scene = *f.scene;
    const ObjectId a = BuildEnemy(scene);
    WASP_REQUIRE(CreatePrefab(scene, a, "Prefabs/enemy.wprefab").IsOk());
    ObjectId b;
    WASP_REQUIRE(InstantiatePrefab(scene, "Prefabs/enemy.wprefab", {}, b).IsOk());

    // Edit instance a, then apply it to the prefab.
    const ObjectId aBody = Child(scene, a);
    Set(scene, aBody, "color", Value::Of(kBlue));
    const ObjectId shield = Make(scene, "MeshObject", "Shield", a);
    WASP_CHECK(scene.AddBehavior(aBody, *f.engine->Behaviors().Find("Spin")).IsOk());
    WASP_REQUIRE(ApplyPrefabInstance(scene, a).IsOk());
    WASP_CHECK(PrefabOverrides(scene, aBody).empty());               // a is the prefab now
    WASP_CHECK(PrefabInstanceRootOf(scene, shield) == a);            // the added object joined the prefab
    WASP_CHECK(ColorOf(scene, Child(scene, b)) == kBlue);            // b followed
    WASP_CHECK(FindChild(scene, b, "Shield").IsValid() && ChildCount(scene, a) == 2);
    WASP_CHECK(scene.BehaviorCount(Child(scene, b)) == 1);

    // Revert one field, then everything.
    const ObjectId bBody = Child(scene, b);
    Set(scene, bBody, "color", Value::Of(kRed));
    Set(scene, bBody, "name", Value::Of(std::string_view("Renamed")));
    WASP_CHECK(RevertPrefabOverride(scene, bBody, "color").IsOk());
    WASP_CHECK(ColorOf(scene, bBody) == kBlue && Name(scene, bBody) == "Renamed");
    WASP_CHECK(RevertPrefabOverride(scene, bBody).IsOk());
    WASP_CHECK(Name(scene, bBody) == "Body" && PrefabOverrides(scene, bBody).empty());
    WASP_CHECK(RevertPrefabOverride(scene, bBody, "nope").Code() == ErrorCode::NotFound);

    // Unpack: plain objects again, saved in full.
    WASP_REQUIRE(UnpackPrefabInstance(scene, b).IsOk());
    WASP_CHECK(!PrefabInstanceRootOf(scene, bBody).IsValid() && !scene.PrefabInstance(b));
    std::string text;
    WASP_REQUIRE(SaveSceneText(scene, text).IsOk());
    WASP_CHECK(Count(text, "instance \"") == 1);
    WASP_CHECK(UnpackPrefabInstance(scene, b).Code() == ErrorCode::InvalidArgument);
    WASP_CHECK(ApplyPrefabInstance(scene, bBody).Code() == ErrorCode::InvalidArgument);
}

WASP_TEST(PrefabNestingVariantsAndCycles) {
    Fixture f;
    WASP_REQUIRE(f.scene);
    Scene& scene = *f.scene;
    f.content.Write("Prefabs/wheel.wprefab", R"(wasp-scene 2
object EmptyObject
    id 1
    name "Wheel"
    object MeshObject
        id 2
        name "Tire"
        color 0.1 0.1 0.1 1
    end
end
)");
    // A car nests two wheels; the second wheel's tire is red; one wheel gets a hubcap.
    f.content.Write("Prefabs/car.wprefab", R"(wasp-scene 2
object EmptyObject
    id 1
    name "Car"
    instance "Prefabs/wheel.wprefab"
        id 10
        name "FrontWheel"
    end
    instance "Prefabs/wheel.wprefab"
        id 20
        name "BackWheel"
        override 2
            color 1 0 0 1
            object EmptyObject
                id 21
                name "Hubcap"
            end
        end
    end
    object EmptyObject
        id 3
        name "Driver"
    end
end
)");
    // A variant: a car with another name, a blue front tire, and no driver.
    f.content.Write("Prefabs/police.wprefab", R"(wasp-scene 2
instance "Prefabs/car.wprefab"
    id 1
    name "PoliceCar"
    override 10/2
        color 0 0 1 1
    end
    remove 3
end
)");
    ObjectId car;
    WASP_REQUIRE(InstantiatePrefab(scene, "Prefabs/police.wprefab", {}, car).IsOk());
    WASP_CHECK(Name(scene, car) == "PoliceCar" && ChildCount(scene, car) == 2); // two wheels, no driver
    const ObjectId front = FindChild(scene, car, "FrontWheel"), back = FindChild(scene, car, "BackWheel");
    WASP_REQUIRE(front.IsValid() && back.IsValid());
    WASP_CHECK(ColorOf(scene, Child(scene, front)) == kBlue && ColorOf(scene, Child(scene, back)) == kRed);
    WASP_CHECK(FindChild(scene, Child(scene, back), "Hubcap").IsValid());
    WASP_CHECK(scene.Record(Child(scene, front))->prefabNode == "1/10/2"); // a variant's base objects sit under its root id

    // Changing the innermost prefab reaches the variant's instances.
    Set(scene, Child(scene, back), "color", Value::Of(Color{0, 1, 0, 1})); // an instance override on top
    f.content.Write("Prefabs/wheel.wprefab", "wasp-scene 2\nobject EmptyObject\n id 1\n name \"Wheel\"\n object MeshObject\n  id 2\n  name \"Tire\"\n  color 0.1 0.1 0.1 1\n  scale 3 3 3\n end\nend\n");
    WASP_REQUIRE(f.engine->Resources().Reload("Prefabs/wheel.wprefab").IsOk()); // reloads car and police too
    SyncPrefabInstances(scene);
    Vec3 s;
    WASP_CHECK(Get(scene, Child(scene, front), "scale").Get(s) && s.x == 3.f);
    WASP_CHECK(ColorOf(scene, Child(scene, front)) == kBlue);
    WASP_CHECK(ColorOf(scene, Child(scene, back)) == Color(0, 1, 0, 1));

    // Saving and loading the scene keeps the nested override.
    std::string text;
    WASP_REQUIRE(SaveSceneText(scene, text).IsOk());
    WASP_CHECK(text.find("override 1/20/2") != std::string::npos);
    Scene* copy = f.engine->CreateScene("Copy");
    WASP_REQUIRE(LoadSceneText(*copy, text).IsOk());
    const ObjectId copyBack = FindChild(*copy, copy->PrefabInstanceRoots().front(), "BackWheel");
    WASP_CHECK(ColorOf(*copy, Child(*copy, copyBack)) == Color(0, 1, 0, 1));

    // Apply on the variant writes the variant, not the car.
    Set(scene, car, "name", Value::Of(std::string_view("Ambulance")));
    WASP_REQUIRE(ApplyPrefabInstance(scene, car).IsOk());
    const std::string police = f.content.Read("Prefabs/police.wprefab");
    WASP_CHECK(police.find("instance \"Prefabs/car.wprefab\"") != std::string::npos && police.find("Ambulance") != std::string::npos);
    WASP_CHECK(f.content.Read("Prefabs/car.wprefab").find("Ambulance") == std::string::npos);
    WASP_CHECK(police.find("remove 3") != std::string::npos);
    ObjectId again;
    WASP_REQUIRE(InstantiatePrefab(scene, "Prefabs/police.wprefab", {}, again).IsOk());
    WASP_CHECK(Name(scene, again) == "Ambulance" && ChildCount(scene, again) == 2);
    WASP_CHECK(ColorOf(scene, Child(scene, FindChild(scene, again, "BackWheel"))) == Color(0, 1, 0, 1)); // applied override

    // Applying a car whose nested wheel was edited writes a wheel override into
    // car.wprefab; the police variant (built on the car) follows.
    ObjectId plain;
    WASP_REQUIRE(InstantiatePrefab(scene, "Prefabs/car.wprefab", {}, plain).IsOk());
    const ObjectId plainBackTire = Child(scene, FindChild(scene, plain, "BackWheel"));
    Set(scene, plainBackTire, "scale", Value::Of(Vec3{5, 5, 5}));
    WASP_REQUIRE(ApplyPrefabInstance(scene, plain).IsOk());
    const std::string carFile = f.content.Read("Prefabs/car.wprefab");
    WASP_CHECK(carFile.find("override 2") != std::string::npos && carFile.find("scale 5 5 5") != std::string::npos);
    WASP_CHECK(f.content.Read("Prefabs/wheel.wprefab").find("5 5 5") == std::string::npos);
    WASP_CHECK(Get(scene, Child(scene, FindChild(scene, again, "BackWheel")), "scale").Get(s) && s.x == 5.f);
    WASP_CHECK(Get(scene, Child(scene, FindChild(scene, again, "FrontWheel")), "scale").Get(s) && s.x == 3.f);

    // Cycles are refused.
    f.content.Write("Prefabs/a.wprefab", "wasp-scene 2\nobject EmptyObject\n id 1\n instance \"Prefabs/b.wprefab\"\n  id 2\n end\nend\n");
    f.content.Write("Prefabs/b.wprefab", "wasp-scene 2\nobject EmptyObject\n id 1\n instance \"Prefabs/a.wprefab\"\n  id 2\n end\nend\n");
    ObjectId cyclic;
    const Result r = InstantiatePrefab(scene, "Prefabs/a.wprefab", {}, cyclic);
    WASP_CHECK(!r.IsOk() && std::string(r.Message()).find("contains itself") != std::string::npos);
}

WASP_TEST(PrefabCreateNestsExistingInstances) {
    Fixture f;
    WASP_REQUIRE(f.scene);
    Scene& scene = *f.scene;
    const ObjectId enemy = BuildEnemy(scene);
    WASP_REQUIRE(CreatePrefab(scene, enemy, "Prefabs/enemy.wprefab").IsOk());
    // A squad: an empty object with two enemies (one recolored) under it.
    const ObjectId squad = Make(scene, "EmptyObject", "Squad");
    WASP_REQUIRE(scene.SetParent(enemy, squad).IsOk());
    ObjectId second;
    WASP_REQUIRE(InstantiatePrefab(scene, "Prefabs/enemy.wprefab", squad, second).IsOk());
    Set(scene, Child(scene, second), "color", Value::Of(kRed));
    WASP_REQUIRE(CreatePrefab(scene, squad, "Prefabs/squad.wprefab").IsOk());
    const std::string file = f.content.Read("Prefabs/squad.wprefab");
    WASP_CHECK(Count(file, "instance \"Prefabs/enemy.wprefab\"") == 2);
    WASP_CHECK(!scene.PrefabInstance(enemy) && PrefabInstanceRootOf(scene, enemy) == squad); // nested now
    ObjectId copy;
    WASP_REQUIRE(InstantiatePrefab(scene, "Prefabs/squad.wprefab", {}, copy).IsOk());
    WASP_CHECK(ChildCount(scene, copy) == 2 && ColorOf(scene, Child(scene, Child(scene, copy, 1))) == kRed);
    // Changing the enemy prefab reaches enemies inside squads, and keeps the red override.
    ObjectId lone;
    WASP_REQUIRE(InstantiatePrefab(scene, "Prefabs/enemy.wprefab", {}, lone).IsOk());
    Set(scene, Child(scene, lone), "scale", Value::Of(Vec3{4, 4, 4}));
    WASP_REQUIRE(ApplyPrefabInstance(scene, lone).IsOk());
    Vec3 s;
    for (ObjectId member : {Child(scene, copy, 0), Child(scene, copy, 1), enemy, second}) {
        WASP_CHECK(Get(scene, Child(scene, member), "scale").Get(s) && s.x == 4.f);
        WASP_CHECK(!IsPrefabOverride(scene, Child(scene, member), "scale"));
    }
    WASP_CHECK(ColorOf(scene, Child(scene, Child(scene, copy, 1))) == kRed);
}

WASP_TEST(PrefabFromGltfAndFileErrors) {
    Fixture f;
    WASP_REQUIRE(f.scene);
    Scene& scene = *f.scene;
    // glTF: node 0 "Base" (translated) with child node 1 "Arm" carrying a one-triangle mesh.
    std::string bin;
    for (float v : {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f}) bin.append(reinterpret_cast<const char*>(&v), 4);
    std::string b64;
    {
        static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (usize i = 0; i < bin.size(); i += 3) {
            const u32 v = (u32(u8(bin[i])) << 16) | (u32(u8(bin[i + 1])) << 8) | u32(u8(bin[i + 2]));
            for (int k = 3; k >= 0; --k) b64.push_back(t[(v >> (6 * k)) & 63]);
        }
    }
    std::error_code ec;
    std::filesystem::create_directories(f.content.root / "Models", ec);
    f.content.Write("Models/robot.gltf", R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
      "nodes":[{"name":"Base","translation":[1,2,3],"children":[1]},{"name":"Arm","mesh":0,"scale":[2,2,2]}],
      "meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],
      "buffers":[{"byteLength":36,"uri":"data:application/octet-stream;base64,)" + b64 + R"("}],
      "bufferViews":[{"buffer":0,"byteLength":36}],
      "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}]})");
    ObjectId robot;
    WASP_REQUIRE(InstantiatePrefab(scene, "Models/robot.gltf", {}, robot).IsOk());
    WASP_CHECK(Name(scene, robot) == "robot");
    const ObjectId base = Child(scene, robot), arm = Child(scene, base);
    WASP_REQUIRE(base.IsValid() && arm.IsValid());
    Vec3 p, s;
    WASP_CHECK(Name(scene, base) == "Base" && Get(scene, base, "position").Get(p) && p.z == 3.f);
    WASP_CHECK(scene.Record(arm)->type->Name() == "MeshObject" && Get(scene, arm, "scale").Get(s) && s.y == 2.f);
    std::string mesh;
    const Value meshValue = Get(scene, arm, "mesh");
    mesh.assign(meshValue.as.string.data, meshValue.as.string.length);
    WASP_CHECK(mesh == "Models/robot.gltf#mesh=0");
    MeshHandle h;
    WASP_REQUIRE(f.engine->Resources().Load(mesh, h).IsOk());
    WASP_CHECK(f.engine->Resources().Get(h)->vertices.size() == 3); // one mesh, untransformed
    WASP_CHECK(Near(f.engine->Resources().Get(h)->boundsMax[0], 1.f));
    WASP_CHECK(ApplyPrefabInstance(scene, robot).Code() == ErrorCode::NotSupported);
    // A variant of a glTF file is a normal prefab.
    Set(scene, arm, "color", Value::Of(kRed));
    WASP_REQUIRE(CreatePrefab(scene, robot, "Prefabs/red_robot.wprefab").IsOk());
    WASP_CHECK(f.content.Read("Prefabs/red_robot.wprefab").find("instance \"Models/robot.gltf\"") != std::string::npos);

    // Malformed prefab files.
    struct Case {
        const char* file;
        const char* text;
        const char* expect;
    };
    const Case cases[] = {
        {"Prefabs/noid.wprefab", "wasp-scene 2\nobject EmptyObject\nend\n", "needs an 'id'"},
        {"Prefabs/two.wprefab", "wasp-scene 2\nobject EmptyObject\n id 1\nend\nobject EmptyObject\n id 2\nend\n", "exactly one root"},
        {"Prefabs/dup.wprefab", "wasp-scene 2\nobject EmptyObject\n id 1\n object EmptyObject\n  id 1\n end\nend\n", "used twice"},
        {"Prefabs/missing.wprefab", "wasp-scene 2\nobject EmptyObject\n id 1\n instance \"Prefabs/nope.wprefab\"\n  id 2\n end\nend\n", "nope.wprefab"},
        {"Prefabs/badref.wprefab", "wasp-scene 2\nobject EmptyObject\n id 1\n behavior Spin\n  target @7\n end\nend\n", "id 7"},
        {"Prefabs/badtype.wprefab", "wasp-scene 2\nobject Spaceship\n id 1\nend\n", "Spaceship"},
    };
    for (const Case& c : cases) {
        f.content.Write(c.file, c.text);
        ObjectId out;
        const Result r = InstantiatePrefab(scene, c.file, {}, out);
        const bool ok = !r.IsOk() && std::string(r.Message()).find(c.expect) != std::string::npos;
        if (!ok) std::printf("  %s -> %s\n", c.file, r.Message());
        WASP_CHECK(ok);
    }
    // A scene whose instance overrides an object the prefab no longer has still loads.
    f.content.Write("Prefabs/small.wprefab", "wasp-scene 2\nobject EmptyObject\n id 1\n name \"Small\"\nend\n");
    Scene* other = f.engine->CreateScene("Other");
    WASP_CHECK(LoadSceneText(*other, "wasp-scene 2\ninstance \"Prefabs/small.wprefab\"\n override 5\n  name \"Gone\"\n end\n remove 6\nend\n").IsOk());
    WASP_CHECK(other->ObjectCount() == 1);
    // A scene instance of a missing prefab fails with its line.
    const Result r = LoadSceneText(*other, "wasp-scene 2\n\ninstance \"Prefabs/absent.wprefab\"\nend\n");
    WASP_CHECK(r.Code() == ErrorCode::NotFound && std::string(r.Message()).find("line 3") != std::string::npos);
    // Version 1 files still load; version 1 cannot hold instances.
    WASP_CHECK(LoadSceneText(*other, "wasp-scene 1\nobject EmptyObject\nend\n").IsOk());
    WASP_CHECK(LoadSceneText(*other, "wasp-scene 1\ninstance \"Prefabs/small.wprefab\"\nend\n").Code() == ErrorCode::InvalidArgument);
}

WASP_TEST(CApiPrefabs) {
    PrefabContent content;
    content.Write("Prefabs/lamp.wprefab", "wasp-scene 2\nobject EmptyObject\n id 1\n name \"Lamp\"\n object MeshObject\n  id 2\n  name \"Bulb\"\n end\nend\n");
    WaspEngineDesc desc{};
    desc.apiVersion = WASP_API_VERSION;
    desc.appName = "CApiPrefabs";
    WaspEngine* engine = nullptr;
    WASP_REQUIRE(wasp_engine_create(&desc, &engine) == WASP_OK);
    const std::string dir = content.root.string();
    WASP_REQUIRE(wasp_resources_set_content_directory(engine, dir.c_str()) == WASP_OK);
    WaspScene* scene = nullptr;
    WASP_REQUIRE(wasp_scene_create(engine, "Main", &scene) == WASP_OK);
    WaspObjectId lamp = WASP_NULL_OBJECT;
    WASP_REQUIRE(wasp_prefab_instantiate(scene, "Prefabs/lamp.wprefab", WASP_NULL_OBJECT, &lamp) == WASP_OK);
    const WaspObjectId bulb = wasp_object_first_child(scene, lamp);
    WASP_CHECK(wasp_prefab_instance_root(scene, bulb) == lamp);
    WaspValue v{};
    v.type = WASP_VALUE_STRING;
    v.as.string.data = "Glow";
    v.as.string.length = 4;
    WASP_CHECK(wasp_object_set(scene, bulb, "name", &v) == WASP_OK);
    WASP_CHECK(wasp_prefab_is_override(scene, bulb, "name") == 1 && wasp_prefab_is_override(scene, bulb, "scale") == 0);
    WASP_CHECK(wasp_prefab_apply(scene, lamp) == WASP_OK);
    WASP_CHECK(wasp_prefab_is_override(scene, bulb, "name") == 0);
    WASP_CHECK(content.Read("Prefabs/lamp.wprefab").find("Glow") != std::string::npos);
    WASP_CHECK(wasp_object_set(scene, bulb, "name", &v) == WASP_OK);
    WASP_CHECK(wasp_prefab_revert(scene, bulb, nullptr) == WASP_OK);
    WASP_CHECK(wasp_prefab_create(scene, lamp, "Prefabs/lamp2.wprefab") == WASP_OK);
    WASP_CHECK(wasp_prefab_create(scene, lamp, "../outside.wprefab") == WASP_ERROR_INVALID_ARGUMENT);
    WASP_CHECK(wasp_prefab_unpack(scene, lamp) == WASP_OK);
    WASP_CHECK(wasp_prefab_instance_root(scene, bulb) == WASP_NULL_OBJECT);
    WASP_CHECK(wasp_prefab_instantiate(scene, "Prefabs/none.wprefab", WASP_NULL_OBJECT, &lamp) == WASP_ERROR_NOT_FOUND);
    WASP_CHECK(wasp_prefab_instantiate(nullptr, "x", WASP_NULL_OBJECT, &lamp) == WASP_ERROR_INVALID_ARGUMENT);
    wasp_engine_destroy(engine);
}
