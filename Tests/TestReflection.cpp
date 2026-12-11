// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "TestHelpers.h"

using namespace wasp;

WASP_TEST(BuiltinTypesAreRegistered) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    const TypeRegistry& types = engine->Types();
    for (const char* name : {"Object", "EmptyObject", "Camera", "MeshObject", "AudioEmitter", "GuiElement", "GuiText", "Button"})
        WASP_CHECK(types.Find(name) != nullptr);
    WASP_CHECK(types.Find("Object")->IsAbstract());
    WASP_CHECK(types.Find("GuiElement")->IsAbstract());
    WASP_CHECK(!types.Find("Camera")->IsAbstract());
}

WASP_TEST(FieldsAreInheritedBaseFirst) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    const TypeInfo* button = engine->Types().Find("Button");
    WASP_REQUIRE(button);
    WASP_CHECK(button->Fields()[0]->name == "name");           // from Object
    WASP_CHECK(button->FindField("size") != nullptr);           // from GuiElement
    WASP_CHECK(button->FindField("text") != nullptr);           // from GuiText
    WASP_CHECK(button->FindField("interactable") != nullptr);   // own
    WASP_CHECK(button->FindField("fov") == nullptr);            // Camera's, not Button's
    WASP_CHECK(button->FindMethod("click") != nullptr);
}

WASP_TEST(CapabilitiesAccumulateDownTheHierarchy) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    const TypeInfo* button = engine->Types().Find("Button");
    WASP_CHECK(HasCapabilities(button->Caps(), Capability::Transform | Capability::Gui | Capability::Text | Capability::Interactive));
    WASP_CHECK(!HasCapabilities(button->Caps(), Capability::Audio));
    WASP_CHECK(HasCapabilities(engine->Types().Find("EmptyObject")->Caps(), Capability::Logic));
    WASP_CHECK(!HasCapabilities(engine->Types().Find("Camera")->Caps(), Capability::Logic));
}

WASP_TEST(FieldRangesClampAndTypesConvert) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Test");
    Camera cam = scene->Create<Camera>("Cam");
    WASP_REQUIRE(cam.IsValid());

    WASP_CHECK(cam.Set("fov", Value::Of(500.0)).IsOk());
    WASP_CHECK(cam.Native().fovDegrees == 179.f);       // clamped to range
    WASP_CHECK(cam.Set("fov", Value::Of(int64_t{90})).IsOk()); // int -> float allowed
    WASP_CHECK(cam.Native().fovDegrees == 90.f);
    WASP_CHECK(cam.Set("fov", Value::Of(true)).Code() == ErrorCode::TypeMismatch);
    WASP_CHECK(cam.Set("nope", Value::Of(1.0)).Code() == ErrorCode::NotFound);

    Value v;
    WASP_CHECK(cam.Get("name", v).IsOk());
    std::string_view name;
    WASP_CHECK(v.Get(name) && name == "Cam");
}

WASP_TEST(ReadOnlyFieldsRejectWrites) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Test");
    AudioEmitter audio = scene->Create<AudioEmitter>("Audio");
    WASP_CHECK(audio.Set("playing", Value::Of(true)).Code() == ErrorCode::ReadOnly);
}

WASP_TEST(MethodsBindToNativeApi) {
    auto engine = MakeTestEngine();
    WASP_REQUIRE(engine);
    Scene* scene = engine->CreateScene("Test");
    AudioEmitter audio = scene->Create<AudioEmitter>("Audio");
    Value ret;
    WASP_CHECK(audio.Call("play", {}, ret).IsOk());
    WASP_CHECK(audio.IsPlaying());
    WASP_CHECK(audio.Call("isPlaying", {}, ret).IsOk());
    bool playing = false;
    WASP_CHECK(ret.Get(playing) && playing);

    Camera cam = scene->Create<Camera>("Cam");
    const Value args[] = {Value::Of(45.0), Value::Of(0.5), Value::Of(200.0)};
    WASP_CHECK(cam.Call("setPerspective", args, ret).IsOk());
    WASP_CHECK(cam.Native().fovDegrees == 45.f && cam.Native().farPlane == 200.f);
    WASP_CHECK(cam.Call("setPerspective", std::span(args, 2), ret).Code() == ErrorCode::InvalidArgument);

    // Inherited method dispatch: GuiText data is a prefix of Button data.
    Button button = scene->Create<Button>("Ok");
    WASP_CHECK(button.Call("click", {}, ret).IsOk());
    WASP_CHECK(button.Native().clickCount == 1);
}

namespace {
struct BadData {
    int x = 0;
};
} // namespace

WASP_TEST(RegistryRejectsBadRegistrations) {
    TypeRegistry types;
    types.Register<>("Base");
    types.Register<BadData>("Child", "Missing"); // unknown parent
    WASP_CHECK(!types.Finalize().IsOk());
}
