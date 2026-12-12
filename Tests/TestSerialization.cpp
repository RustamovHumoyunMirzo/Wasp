// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
// Scene text format (ADR 0011): round trips, hierarchy, behaviors, object
// references, error handling and forward compatibility.
#include "TestHelpers.h"

#include <Wasp3D/Serialization/SceneBinary.h>
#include <Wasp3D/Serialization/SceneText.h>

#include <cstdio>
#include <filesystem>
#include <string>

using namespace wasp;

namespace {

struct Follow : Behavior {
    ObjectId target;
    float distance = 2.f;
    std::string label = "follow";
    bool enabled = true;
};

const BehaviorInfo* RegisterFollow(Engine& engine) {
    const BehaviorInfo* info = engine.Behaviors().Find("Follow");
    if (info) return info;
    (void)engine.Behaviors()
        .RegisterNative<Follow>("Follow")
        .Requires(Capability::Transform)
        .Property<&Follow::target>("target")
        .Property<&Follow::distance>("distance")
        .Property<&Follow::label>("label")
        .Property<&Follow::enabled>("enabled")
        .Commit(&info);
    return info;
}

void Set(Scene& scene, ObjectId id, const char* field, const Value& value) {
    const FieldInfo* info = scene.Record(id)->type->FindField(field);
    WASP_CHECK(info && scene.SetField(id, *info, value).IsOk());
}

Value Get(Scene& scene, ObjectId id, const char* field) {
    Value value;
    const FieldInfo* info = scene.Record(id)->type->FindField(field);
    WASP_CHECK(info && scene.GetField(id, *info, value).IsOk());
    return value;
}

std::string Save(const Scene& scene) {
    std::string text;
    WASP_CHECK(SaveSceneText(scene, text).IsOk());
    return text;
}

// Camera "Main" (fov 75, clear color) > MeshObject "Child \"quoted\"" (sphere)
// plus an EmptyObject with a Follow behavior that targets the camera.
void BuildSample(Engine& engine, Scene& scene, ObjectId& camera, ObjectId& mesh, ObjectId& logic) {
    const BehaviorInfo* follow = RegisterFollow(engine);
    WASP_REQUIRE(follow);
    WASP_REQUIRE(scene.Create("Camera", "Main", {}, camera).IsOk());
    Set(scene, camera, "fov", Value::Of(75.f));
    Set(scene, camera, "position", Value::Of(Vec3{0.f, 2.f, -6.f}));
    Set(scene, camera, "clearColor", Value::Of(Color{0.1f, 0.2f, 0.3f, 1.f}));
    WASP_REQUIRE(scene.Create("MeshObject", "Child \"quoted\"\n2nd line", camera, mesh).IsOk());
    Set(scene, mesh, "mesh", Value::Of(std::string("builtin:sphere")));
    Set(scene, mesh, "visible", Value::Of(false));
    WASP_REQUIRE(scene.Create("EmptyObject", "Logic", {}, logic).IsOk());
    WASP_REQUIRE(scene.AddBehavior(logic, *follow).IsOk());
    WASP_CHECK(scene.SetBehaviorProperty(logic, 0, "target", Value::Of(camera)).IsOk());
    WASP_CHECK(scene.SetBehaviorProperty(logic, 0, "distance", Value::Of(3.5f)).IsOk());
    WASP_CHECK(scene.SetBehaviorProperty(logic, 0, "label", Value::Of(std::string("cam # 1"))).IsOk());
}

} // namespace

WASP_TEST(SceneTextRoundTrip) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* original = engine->CreateScene("Original");
    ObjectId camera, mesh, logic;
    BuildSample(*engine, *original, camera, mesh, logic);

    const std::string text = Save(*original);
    WASP_CHECK(text.find("wasp-scene 1\n") != std::string::npos);
    WASP_CHECK(text.find("fov 75\n") != std::string::npos);          // shortest float form
    WASP_CHECK(text.find("clearColor 0.1 0.2 0.3 1\n") != std::string::npos);
    WASP_CHECK(text.find("name \"Child \\\"quoted\\\"\\n2nd line\"") != std::string::npos);
    WASP_CHECK(text.find("target @1\n") != std::string::npos);       // only the camera gets an id

    Scene* copy = engine->CreateScene("Copy");
    std::vector<ObjectId> roots;
    WASP_REQUIRE(LoadSceneText(*copy, text, {}, &roots).IsOk());
    WASP_CHECK(copy->ObjectCount() == 3);
    WASP_REQUIRE(roots.size() == 2);

    // Same text again: nothing lost, nothing reordered.
    WASP_CHECK(Save(*copy) == text);

    const ObjectId camera2 = roots[0];
    std::string name;
    WASP_CHECK(Get(*copy, camera2, "name").Get(name) && name == "Main");
    float fov = 0.f;
    WASP_CHECK(Get(*copy, camera2, "fov").Get(fov) && fov == 75.f);
    const ObjectId mesh2 = copy->Record(camera2)->firstChild;
    WASP_REQUIRE(mesh2.IsValid());
    WASP_CHECK(Get(*copy, mesh2, "name").Get(name) && name == "Child \"quoted\"\n2nd line");
    bool visible = true;
    WASP_CHECK(Get(*copy, mesh2, "visible").Get(visible) && !visible);

    // The behavior's object reference points at the *new* camera.
    const ObjectId logic2 = roots[1];
    WASP_REQUIRE(copy->BehaviorCount(logic2) == 1);
    Value target;
    WASP_CHECK(copy->GetBehaviorProperty(logic2, 0, "target", target).IsOk());
    ObjectId targetId;
    WASP_CHECK(target.Get(targetId) && targetId == camera2);
    Value label;
    WASP_CHECK(copy->GetBehaviorProperty(logic2, 0, "label", label).IsOk() && label.Get(name) && name == "cam # 1");
}

WASP_TEST(SceneTextLoadsUnderParent) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Scene");
    ObjectId camera, mesh, logic;
    BuildSample(*engine, *scene, camera, mesh, logic);
    const std::string text = Save(*scene);

    ObjectId holder;
    WASP_REQUIRE(scene->Create("EmptyObject", "Instance", {}, holder).IsOk());
    std::vector<ObjectId> roots;
    WASP_REQUIRE(LoadSceneText(*scene, text, holder, &roots).IsOk());
    WASP_CHECK(scene->ObjectCount() == 3 + 1 + 3);
    for (ObjectId root : roots) WASP_CHECK(scene->Record(root)->parent == holder);
}

WASP_TEST(SceneTextErrorsLeaveSceneUnchanged) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    RegisterFollow(*engine);
    Scene* scene = engine->CreateScene("Scene");

    struct Case {
        const char* text;
        ErrorCode code;
        const char* fragment; // expected in the message
    };
    const Case cases[] = {
        {"wasp-scene 1\nobject Camera\nend\nobject NoSuchType\nend\n", ErrorCode::NotFound, "line 4"},
        {"wasp-scene 1\nobject Camera\n", ErrorCode::InvalidArgument, "missing 'end'"},
        {"wasp-scene 1\nobject Camera\n    fov wide\nend\n", ErrorCode::TypeMismatch, "line 3"},
        {"wasp-scene 1\nobject Camera\n    name unquoted\nend\n", ErrorCode::TypeMismatch, "quoted string"},
        {"wasp-scene 99\n", ErrorCode::VersionMismatch, "version 99"},
        {"object Camera\nend\n", ErrorCode::InvalidArgument, "header"},
        {"", ErrorCode::InvalidArgument, "header"},
        {"wasp-scene 1\nend\n", ErrorCode::InvalidArgument, "without an open block"},
        {"wasp-scene 1\nobject Camera\n    behavior Follow\n        target @7\n    end\nend\n", ErrorCode::NotFound, "id 7"},
        {"wasp-scene 1\nobject Camera\n    behavior NoSuchBehavior\n    end\nend\n", ErrorCode::NotFound, "unknown behavior"},
        {"wasp-scene 1\nobject Camera\n    id 1\nend\nobject Camera\n    id 1\nend\n", ErrorCode::AlreadyExists, "twice"},
    };
    for (const Case& c : cases) {
        const Result r = LoadSceneText(*scene, c.text);
        WASP_CHECK(!r.IsOk());
        WASP_CHECK(r.Code() == c.code);
        WASP_CHECK(std::string(r.Message()).find(c.fragment) != std::string::npos);
        engine->Tick(0.f); // flush any deferred destruction
        WASP_CHECK(scene->ObjectCount() == 0);
    }
}

WASP_TEST(SceneTextSkipsUnknownFieldsAndComments) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Scene");
    const char* text =
        "# saved by a newer build\n"
        "wasp-scene 1\n"
        "\n"
        "object Camera          # trailing comment\n"
        "    fieldFromTheFuture 1 2 3\n"
        "    fov 42   # degrees\n"
        "end\n";
    std::vector<ObjectId> roots;
    WASP_REQUIRE(LoadSceneText(*scene, text, {}, &roots).IsOk());
    WASP_REQUIRE(roots.size() == 1);
    float fov = 0.f;
    WASP_CHECK(Get(*scene, roots[0], "fov").Get(fov) && fov == 42.f);
}

WASP_TEST(SceneFileRoundTrip) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Scene");
    ObjectId camera, mesh, logic;
    BuildSample(*engine, *scene, camera, mesh, logic);

    std::error_code ec;
    const std::filesystem::path path = std::filesystem::temp_directory_path(ec) / "wasp_test_scene.wscene";
    WASP_REQUIRE(!ec);
    const std::string utf8 = path.string();
    WASP_REQUIRE(SaveSceneFile(*scene, utf8.c_str()).IsOk());
    WASP_CHECK(!std::filesystem::exists(utf8 + ".tmp", ec));

    Scene* loaded = engine->CreateScene("Loaded");
    WASP_CHECK(LoadSceneFile(*loaded, utf8.c_str()).IsOk());
    WASP_CHECK(Save(*loaded) == Save(*scene));
    std::filesystem::remove(path, ec);

    WASP_CHECK(LoadSceneFile(*loaded, (utf8 + ".missing").c_str()).Code() == ErrorCode::NotFound);
}

// ---- binary format (ADR 0012) ------------------------------------------------

WASP_TEST(SceneBinaryRoundTrip) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* original = engine->CreateScene("Original");
    ObjectId camera, mesh, logic;
    BuildSample(*engine, *original, camera, mesh, logic);

    std::vector<u8> data;
    WASP_REQUIRE(SaveSceneBinary(*original, data).IsOk());
    WASP_CHECK(IsSceneBinary(data));

    Scene* copy = engine->CreateScene("Copy");
    std::vector<ObjectId> roots;
    WASP_REQUIRE(LoadSceneBinary(*copy, data, {}, &roots).IsOk());
    WASP_CHECK(roots.size() == 2);
    // Both formats describe the same scene: compare through the text form.
    WASP_CHECK(Save(*copy) == Save(*original));

    // Deterministic: saving the loaded copy gives the same bytes.
    std::vector<u8> again;
    WASP_REQUIRE(SaveSceneBinary(*copy, again).IsOk());
    WASP_CHECK(again == data);
}

WASP_TEST(SceneBinaryRejectsDamagedData) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* source = engine->CreateScene("Source");
    ObjectId camera, mesh, logic;
    BuildSample(*engine, *source, camera, mesh, logic);
    std::vector<u8> data;
    WASP_REQUIRE(SaveSceneBinary(*source, data).IsOk());

    Scene* target = engine->CreateScene("Target");
    // Every truncation fails cleanly and leaves nothing behind.
    for (usize size = 0; size < data.size(); ++size) {
        const Result r = LoadSceneBinary(*target, std::span<const u8>(data.data(), size));
        WASP_CHECK(!r.IsOk());
        engine->Tick(0.f);
        WASP_CHECK(target->ObjectCount() == 0);
    }
    // Flipped bytes must never crash; most fail, the rest load valid data.
    for (usize i = 0; i < data.size(); ++i) {
        std::vector<u8> damaged = data;
        damaged[i] = u8(damaged[i] ^ 0xA5);
        if (!LoadSceneBinary(*target, damaged).IsOk()) WASP_CHECK(target->ObjectCount() == 0);
        for (ObjectId root = target->FirstRoot(); root.IsValid(); root = target->FirstRoot()) {
            target->Destroy(root);
            engine->Tick(0.f);
        }
    }
    std::vector<u8> future = data;
    future[4] = 99; // version
    const Result r = LoadSceneBinary(*target, future);
    WASP_CHECK(r.Code() == ErrorCode::VersionMismatch);
}

WASP_TEST(SceneFileReadsBothFormats) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Scene");
    ObjectId camera, mesh, logic;
    BuildSample(*engine, *scene, camera, mesh, logic);
    std::error_code ec;
    const std::string path = (std::filesystem::temp_directory_path(ec) / "wasp_test_scene.wsceneb").string();
    WASP_REQUIRE(SaveSceneBinaryFile(*scene, path.c_str()).IsOk());
    Scene* loaded = engine->CreateScene("Loaded");
    WASP_CHECK(LoadSceneFile(*loaded, path.c_str()).IsOk()); // detected by magic
    WASP_CHECK(Save(*loaded) == Save(*scene));
    std::filesystem::remove(path, ec);
}
