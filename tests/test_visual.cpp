#include "TestFramework.h"
#include "hind/Component.h"
#include "hind/Scene.h"
#include "hind/Script.h"
#include "hind/VisualScript.h"

using namespace hind;

namespace {
Json VJ(const std::string& t) { Json j; std::string e; if (!Json::parse(t, j, &e)) throw std::runtime_error("bad json: " + e); return j; }
struct VFx {
    Scene scene; GameObject* go; ScriptEngine eng;
    VFx() : go(nullptr), eng(scene) { registerBuiltinComponents(); go = scene.createObject("Hero"); }
    Result run(const std::string& graph, std::string* lua = nullptr) {
        std::string code; std::vector<std::string> w;
        Result r = generateLuaFromGraph(VJ(graph), code, w);
        if (lua) *lua = code;
        if (!r) return r;
        return eng.attach(go, "graph.lua", code);
    }
};
}  // namespace

TEST(visual_update_moves_by_variable_times_dt) {
    VFx f; CHECK(f.run(R"({"format":"hindvisual","version":1,"variables":[{"name":"speed","value":4}],
      "events":[{"event":"update","actions":[{"type":"translate","x":{"op":"mul","a":{"var":"speed"},"b":{"call":"dt"}},"y":0,"z":0}]}]})").ok);
    f.eng.update(0.5f); f.eng.update(0.5f); CHECK_NEAR(f.go->transform.position.x, 4.0f, 1e-4); CHECK(f.eng.errors().empty());
}
TEST(visual_if_else_set_var_repeat_log) {
    VFx f; CHECK(f.run(R"({"format":"hindvisual","version":1,"variables":[{"name":"n","value":0}],
      "events":[{"event":"start","actions":[
        {"type":"repeat","count":5,"actions":[{"type":"set_var","name":"n","value":{"op":"add","a":{"var":"n"},"b":2}}]},
        {"type":"if","cond":{"op":"gt","a":{"var":"n"},"b":8},"then":[{"type":"log","value":"big"}],"else":[{"type":"log","value":"small"}]},
        {"type":"log","value":{"var":"n"}}]}]})").ok);
    f.eng.update(0.1f); CHECK_EQ(f.eng.logs().size(), 2u); CHECK(f.eng.logs()[0] == "big"); CHECK(f.eng.logs()[1] == "10");
}
TEST(visual_properties_rotate_active_and_trigger_event) {
    VFx f; GameObject* z = f.scene.createObject("Zone");
    CHECK(f.run(R"({"format":"hindvisual","version":1,"events":[
      {"event":"start","actions":[{"type":"set_position","x":1,"y":2,"z":3},{"type":"rotate","x":0,"y":90,"z":0}]},
      {"event":"trigger_enter","actions":[{"type":"log","value":{"prop":"other.name"}},{"type":"set_active","value":false}]}]})").ok);
    f.eng.update(0.1f); CHECK_NEAR(f.go->transform.position.z, 3, 1e-5); CHECK_NEAR(f.go->transform.rotation.toEulerDeg().y, 90, 1e-3);
    f.eng.notifyTrigger(f.go->id(), z->id(), TriggerEvent::Enter); CHECK(f.eng.logs()[0] == "Zone"); CHECK(!f.go->active());
}
TEST(visual_string_literals_cannot_inject_code) {
    VFx f; std::string evil = "x\\\") os.execute('boom') --";
    CHECK(f.run(std::string(R"({"format":"hindvisual","version":1,"events":[{"event":"start","actions":[{"type":"log","value":")") + evil + R"("}]}]})").ok);
    f.eng.update(0.1f); CHECK_EQ(f.eng.logs().size(), 1u); CHECK(f.eng.logs()[0] == "x\") os.execute('boom') --"); CHECK(f.eng.errors().empty());
}
TEST(visual_rejects_bad_names_types_ops_and_shapes) {
    std::string code; std::vector<std::string> w;
    auto bad = [&](const char* g) { return !generateLuaFromGraph(VJ(g), code, w).ok; };
    CHECK(bad(R"({"format":"x","version":1,"events":[]})")); CHECK(bad(R"({"format":"hindvisual","version":2,"events":[]})"));
    CHECK(bad(R"({"format":"hindvisual","version":1,"variables":[{"name":"a;b","value":1}],"events":[]})"));
    CHECK(bad(R"({"format":"hindvisual","version":1,"variables":[{"name":"end","value":1}],"events":[]})"));
    CHECK(bad(R"({"format":"hindvisual","version":1,"variables":[{"name":"a","value":1},{"name":"a","value":2}],"events":[]})"));
    CHECK(bad(R"({"format":"hindvisual","version":1,"events":[{"event":"explode","actions":[]}]})"));
    CHECK(bad(R"({"format":"hindvisual","version":1,"events":[{"event":"start","actions":[{"type":"hack"}]}]})"));
    CHECK(bad(R"({"format":"hindvisual","version":1,"events":[{"event":"start","actions":[{"type":"log","value":{"op":"pow","a":1,"b":2}}]}]})"));
    CHECK(bad(R"({"format":"hindvisual","version":1,"events":[{"event":"start","actions":[{"type":"set_var","name":"nope","value":1}]}]})"));
    CHECK(bad(R"({"format":"hindvisual","version":1,"events":[{"event":"start","actions":[{"type":"log","value":{"var":"nope"}}]}]})"));
    CHECK(bad(R"({"format":"hindvisual","version":1,"events":[{"event":"start","actions":[{"type":"repeat","count":100000,"actions":[]}]}]})"));
    CHECK(bad(R"({"format":"hindvisual","version":1,"events":[{"event":"start","actions":[{"type":"log","value":{"prop":"hack.x"}}]}]})"));
    CHECK(bad(R"({"format":"hindvisual","version":1,"events":[{"event":"start","actions":[{"type":"translate","x":1}]}]})"));   // y,z مفقودان
}
TEST(visual_depth_and_size_limits) {
    std::string code; std::vector<std::string> w; std::string nest = R"({"type":"log","value":1})";
    for (int i = 0; i < 18; ++i) nest = R"({"type":"if","cond":true,"then":[)" + nest + "]}";
    CHECK(!generateLuaFromGraph(VJ(R"({"format":"hindvisual","version":1,"events":[{"event":"start","actions":[)" + nest + "]}]}"), code, w).ok);
    std::string many; for (int i = 0; i < 6000; ++i) many += (i ? "," : "") + std::string(R"({"type":"log","value":1})");
    CHECK(!generateLuaFromGraph(VJ(R"({"format":"hindvisual","version":1,"events":[{"event":"start","actions":[)" + many + "]}]}"), code, w).ok);
}
TEST(visual_generation_is_deterministic_and_safe_to_load) {
    std::string a, b; std::vector<std::string> w;
    std::string g = R"({"format":"hindvisual","version":1,"variables":[{"name":"s","value":"hi"},{"name":"f","value":false}],"events":[{"event":"update","actions":[{"type":"log","value":{"op":"and","a":{"var":"f"},"b":true}}]}]})";
    CHECK(generateLuaFromGraph(VJ(g), a, w).ok); CHECK(generateLuaFromGraph(VJ(g), b, w).ok); CHECK(a == b);
}
