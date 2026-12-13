// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// Lua 5.4 scripting (WaspScriptLua, ADR 0026): behaviors declared in scripts,
// the generic reflection binding, properties through the engine, errors, hot
// reload. Shared builds load the plugin from the bin folder; static builds
// link it and register it as an iOS host does.
#include "TestHelpers.h"

#include <Wasp3D/Serialization/SceneText.h>
#include <wasp/wasp_script.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace wasp;
namespace fs = std::filesystem;

#if defined(WASP_STATIC_PLUGINS)
WASP_SCRIPT_PLUGIN_ENTRY(Lua);
#endif

namespace {

std::unique_ptr<Engine> MakeLuaEngine() {
#if defined(WASP_STATIC_PLUGINS)
    auto engine = MakeTestEngine();
    if (engine && !engine->Scripts().RegisterLanguage(*wasp_script_plugin_entry_Lua(WASP_API_VERSION))) return nullptr;
    return engine;
#else
    return MakeTestEngine(".");
#endif
}

// Collects log messages while alive (the sink is process-wide).
struct LogCapture {
    std::mutex mutex;
    std::vector<std::string> lines;
    LogCapture() {
        SetLogSink(&LogCapture::Sink, this);
        SetMinLogLevel(LogLevel::Info);
    }
    ~LogCapture() {
        SetLogSink(nullptr, nullptr);
        SetMinLogLevel(LogLevel::Error); // as Tests/Main.cpp sets it
    }
    static void Sink(void* self, WaspLogLevel, const char* message) {
        auto* capture = static_cast<LogCapture*>(self);
        std::lock_guard lock(capture->mutex);
        capture->lines.emplace_back(message);
    }
    bool Contains(std::string_view text) {
        std::lock_guard lock(mutex);
        for (const std::string& line : lines)
            if (line.find(text) != std::string::npos) return true;
        return false;
    }
    void Clear() {
        std::lock_guard lock(mutex);
        lines.clear();
    }
};

// A scratch folder for script files, removed afterwards.
struct ScriptDir {
    fs::path root;
    explicit ScriptDir(const char* name) : root(fs::current_path() / name) {
        fs::remove_all(root);
        fs::create_directories(root);
    }
    ~ScriptDir() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    std::string Write(const char* name, std::string_view text) const {
        const fs::path path = root / name;
        std::ofstream(path, std::ios::binary) << text;
        return path.generic_string();
    }
};

f32 Float(const Value& v) { return v.Type() == ValueType::Float ? f32(v.as.number) : -999.f; }

const char* kSpinner = R"(
local Spin = wasp.behavior("LuaSpin", {
    requires = "Transform",
    properties = {
        { name = "speed", default = 2.0, tooltip = "Radians per second" },
        { name = "label", default = "spin" },
        { name = "target", type = "object" },
        { name = "tint", default = wasp.color(1, 0.5, 0) },
        { name = "steps", default = 3 },
    },
})

function Spin:onStart()
    self.angle = 0
    self.updates = 0
end

function Spin:onUpdate(dt)
    self.angle = self.angle + self.speed * dt
    self.updates = self.updates + 1
    self.owner.rotation = wasp.quatAxisAngle(wasp.vec3(0, 1, 0), self.angle)
    self.owner.position = self.owner.position + wasp.vec3(1, 0, 0)
    if self.target then self.label = self.target.name end
end
)";

} // namespace

WASP_TEST(LuaBehaviorRunsThroughReflection) {
    auto engine = MakeLuaEngine();
    WASP_REQUIRE(engine);
    bool found = false;
    for (u32 i = 0; i < engine->Scripts().LanguageCount(); ++i) found |= std::string(engine->Scripts().LanguageName(i)) == "Lua";
    WASP_REQUIRE(found);

    ScriptDir dir("wasp_lua_basic");
    WASP_REQUIRE(engine->Scripts().LoadFile(dir.Write("spin.lua", kSpinner)).IsOk());
    const BehaviorInfo* spin = engine->Behaviors().Find("LuaSpin");
    WASP_REQUIRE(spin);
    WASP_CHECK(spin->language == "Lua");

    Scene* scene = engine->CreateScene("Lua");
    MeshObject cube = scene->Create<MeshObject>("Cube");
    Camera camera = scene->Create<Camera>("Eye");
    WASP_REQUIRE(scene->AddBehavior(cube.Id(), *spin).IsOk());

    // Properties: declared defaults, then values set through the engine.
    Value v;
    WASP_REQUIRE(scene->GetBehaviorProperty(cube.Id(), 0, "speed", v).IsOk());
    WASP_CHECK(Float(v) == 2.f);
    WASP_REQUIRE(scene->GetBehaviorProperty(cube.Id(), 0, "steps", v).IsOk());
    WASP_CHECK(v.Type() == ValueType::Int && v.as.integer == 3);
    WASP_REQUIRE(scene->GetBehaviorProperty(cube.Id(), 0, "tint", v).IsOk());
    WASP_CHECK(v.Type() == ValueType::Color && v.as.vec[1] == 0.5f && v.as.vec[3] == 1.f);
    WASP_CHECK(scene->SetBehaviorProperty(cube.Id(), 0, "speed", Value::Of(1)).IsOk()); // int -> float
    WASP_CHECK(scene->SetBehaviorProperty(cube.Id(), 0, "steps", Value::Of(2.5)).Code() == ErrorCode::TypeMismatch);
    WASP_CHECK(scene->SetBehaviorProperty(cube.Id(), 0, "target", Value::Of(camera.Id())).IsOk());

    engine->Tick(0.5f); // angle 0.5
    engine->Tick(0.5f); // angle 1.0
    WASP_CHECK(std::fabs(cube.Rotation().y - std::sin(0.5f)) < 1e-5f && std::fabs(cube.Rotation().w - std::cos(0.5f)) < 1e-5f);
    WASP_CHECK(cube.Position().x == 2.f);
    WASP_REQUIRE(scene->GetBehaviorProperty(cube.Id(), 0, "label", v).IsOk());
    WASP_CHECK(v.Type() == ValueType::String && std::string_view(v.as.string.data, v.as.string.length) == "Eye");
    WASP_REQUIRE(scene->GetBehaviorProperty(cube.Id(), 0, "target", v).IsOk());
    WASP_CHECK(v.Type() == ValueType::Object && ObjectId::Unpack(v.as.object) == camera.Id());

    // Behavior properties are saved with the scene and restored on load.
    std::string text;
    WASP_REQUIRE(SaveSceneText(*scene, text).IsOk());
    WASP_CHECK(text.find("LuaSpin") != std::string::npos);
    Scene* copy = engine->CreateScene("Copy");
    WASP_REQUIRE(LoadSceneText(*copy, text).IsOk());
    ObjectId copied;
    for (ObjectId id = copy->FirstRoot(); id.IsValid(); id = copy->Record(id)->nextSibling)
        if (copy->BehaviorCount(id) == 1) copied = id;
    WASP_REQUIRE(copied.IsValid());
    WASP_REQUIRE(copy->GetBehaviorProperty(copied, 0, "speed", v).IsOk());
    WASP_CHECK(Float(v) == 1.f);
}

WASP_TEST(LuaBindingApi) {
    auto engine = MakeLuaEngine();
    WASP_REQUIRE(engine);
    ScriptDir dir("wasp_lua_api");
    // Everything a script can reach, checked from inside the script; failures
    // become errors that name the line.
    const char* script = R"(
local Probe = wasp.behavior("LuaProbe", { requires = { "Logic" } })
function Probe:onStart()
    local o = self.owner
    assert(o:isAlive() and o:typeName() == "EmptyObject" and o:isA("EmptyObject"))
    assert(o.name == "Root")
    o.name = "Renamed"
    assert(o.name == "Renamed")
    assert(tostring(o) == 'EmptyObject("Renamed")')
    local child = self.scene:create("MeshObject", "Child", o)
    assert(child:parent() == o and #o:children() == 1)
    child.color = { 1, 0, 0 }            -- plain tables work where a color is expected
    assert(child.color.r == 1 and child.color.a == 1)
    child.visible = false
    assert(child.visible == false)
    local cam = self.scene:create("Camera", "Cam")
    cam:setPerspective(1.0, 0.5, 50)    -- reflected method
    assert(math.abs(cam.fov - 1.0) < 1e-6 and cam.near == 0.5)
    assert(self.scene:find("Cam") == cam and self.scene:find("nobody") == nil)
    local ok, err = pcall(function() return o.noSuchField end)
    assert(not ok and err:find("has no field or method 'noSuchField'"), err)
    ok, err = pcall(function() child.visible = 3 end)
    assert(not ok and err:find("expected a boolean"), err)
    ok, err = pcall(function() cam:setPerspective(1) end)
    assert(not ok and err:find("expects 3 argument"), err)
    -- Value types
    local v = wasp.vec3(1, 2, 3) + wasp.vec3(1, 1, 1) * 2
    assert(v == wasp.vec3(3, 4, 5) and v:dot(wasp.vec3(1, 0, 0)) == 3)
    assert(wasp.vec3(1, 0, 0):cross(wasp.vec3(0, 1, 0)) == wasp.vec3(0, 0, 1))
    local r = wasp.quatAxisAngle(wasp.vec3(0, 0, 1), math.pi / 2) * wasp.vec3(1, 0, 0)
    assert(math.abs(r.x) < 1e-6 and math.abs(r.y - 1) < 1e-6)
    -- Behaviors on other objects: the Lua instance comes back
    local helper = child:addBehavior("LuaHelper")
    assert(helper and helper.value == 7 and child:behavior("LuaHelper") == helper)
    child:destroy()
    probeDone = true
end
function Probe:onUpdate()
    probeAliveAfterDestroy = #self.owner:children()
end

local Helper = wasp.behavior("LuaHelper", { properties = { value = 7 } })
)";
    WASP_REQUIRE(engine->Scripts().LoadFile(dir.Write("api.lua", script)).IsOk());
    Scene* scene = engine->CreateScene("Api");
    EmptyObject root = scene->Create<EmptyObject>("Root");
    LogCapture log;
    WASP_REQUIRE(scene->AddBehavior(root.Id(), *engine->Behaviors().Find("LuaProbe")).IsOk());
    engine->Tick(0.016f);
    engine->Tick(0.016f);
    WASP_CHECK(!log.Contains("Lua:"));
    WASP_CHECK(root.Name() == "Renamed");
    WASP_CHECK(!scene->Record(root.Id())->firstChild.IsValid()); // the child was destroyed

    // Capabilities: LuaProbe requires Logic, which MeshObject lacks.
    MeshObject mesh = scene->Create<MeshObject>("Mesh");
    WASP_CHECK(scene->AddBehavior(mesh.Id(), *engine->Behaviors().Find("LuaProbe")).Code() == ErrorCode::IncompatibleBehavior);
}

WASP_TEST(LuaErrorsAreReported) {
    auto engine = MakeLuaEngine();
    WASP_REQUIRE(engine);
    ScriptDir dir("wasp_lua_errors");
    LogCapture log;
    // Syntax error: the load fails and the log names file and line.
    WASP_CHECK(!engine->Scripts().LoadFile(dir.Write("syntax.lua", "local x = \nfunction(")).IsOk());
    WASP_CHECK(log.Contains("syntax.lua:2"));
    // Declaration errors.
    WASP_CHECK(!engine->Scripts().LoadFile(dir.Write("caps.lua", "wasp.behavior('BadCaps', { requires = 'Flying' })")).IsOk());
    WASP_CHECK(log.Contains("unknown capability 'Flying'"));
    WASP_CHECK(engine->Behaviors().Find("BadCaps") == nullptr);
    WASP_CHECK(!engine->Scripts().LoadFile(dir.Write("prop.lua", "wasp.behavior('BadProp', { properties = { { name = 'x' } } })")).IsOk());
    WASP_CHECK(log.Contains("property 'x' needs a type or a default"));
    WASP_CHECK(engine->Scripts().LoadFile(dir.Write("a.lua", "wasp.behavior('Twice')")).IsOk());
    WASP_CHECK(!engine->Scripts().LoadFile(dir.Write("b.lua", "wasp.behavior('Twice')")).IsOk());
    WASP_CHECK(log.Contains("already defined in"));
    WASP_CHECK(!engine->Scripts().LoadFile((dir.root / "missing.lua").generic_string()).IsOk());

    // A runtime error stops that instance (logged once, with a traceback); others run on.
    WASP_REQUIRE(engine->Scripts().LoadFile(dir.Write("boom.lua", R"(
local Boom = wasp.behavior("LuaBoom")
function Boom:onUpdate() count = (count or 0) + 1; error("boom") end
)")).IsOk());
    Scene* scene = engine->CreateScene("Errors");
    EmptyObject a = scene->Create<EmptyObject>("A");
    WASP_REQUIRE(scene->AddBehavior(a.Id(), *engine->Behaviors().Find("LuaBoom")).IsOk());
    log.Clear();
    for (int i = 0; i < 3; ++i) engine->Tick(0.01f);
    WASP_CHECK(log.Contains("boom.lua:3: boom") && log.Contains("LuaBoom.onUpdate on 'A'") && log.Contains("stack traceback"));
    WASP_CHECK(log.Contains("stopped after an error"));
}

WASP_TEST(LuaHotReload) {
    auto engine = MakeLuaEngine();
    WASP_REQUIRE(engine);
    ScriptDir dir("wasp_lua_reload");
    const std::string path = dir.Write("counter.lua", R"(
local Counter = wasp.behavior("LuaCounter", { properties = { step = 1 } })
function Counter:onUpdate() self.owner.position = self.owner.position + wasp.vec3(self.step, 0, 0) end
)");
    WASP_REQUIRE(engine->Scripts().LoadFile(path).IsOk());
    Scene* scene = engine->CreateScene("Reload");
    EmptyObject e = scene->Create<EmptyObject>("E");
    WASP_REQUIRE(scene->AddBehavior(e.Id(), *engine->Behaviors().Find("LuaCounter")).IsOk());
    WASP_REQUIRE(scene->SetBehaviorProperty(e.Id(), 0, "step", Value::Of(2)).IsOk());
    engine->Tick(0.1f);
    WASP_CHECK(e.Position().x == 2.f);

    // New code (another size, so the change is seen even within one second):
    // the running instance keeps its state (step = 2) and gets the new method.
    LogCapture log;
    dir.Write("counter.lua", R"(
local Counter = wasp.behavior("LuaCounter", { properties = { step = 1 } })
function Counter:onUpdate() self.owner.position = self.owner.position + wasp.vec3(0, self.step * 10, 0) end
)");
    engine->Tick(0.6f); // polls (every 0.5 s), reloads, then the next tick runs the new code
    engine->Tick(0.1f);
    WASP_CHECK(log.Contains("reloaded") && log.Contains("counter.lua"));
    WASP_CHECK(e.Position().y >= 20.f);

    // A broken edit keeps the old code; fixing it resumes a stopped instance.
    dir.Write("counter.lua", R"(
local Counter = wasp.behavior("LuaCounter", { properties = { step = 1 } })
function Counter:onUpdate() error("broken edit") end
)");
    engine->Tick(0.6f);
    engine->Tick(0.1f);
    WASP_CHECK(log.Contains("stopped after an error"));
    const f32 stoppedAt = e.Position().z;
    dir.Write("counter.lua", R"(
local Counter = wasp.behavior("LuaCounter", { properties = { step = 1 } })
function Counter:onUpdate() self.owner.position = self.owner.position + wasp.vec3(0, 0, 1) end
-- fixed
)");
    engine->Tick(0.6f);
    engine->Tick(0.1f);
    WASP_CHECK(e.Position().z > stoppedAt);
}
