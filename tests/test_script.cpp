#include <cmath>
#include <fstream>

#include "TestFramework.h"
#include "hind/Component.h"
#include "hind/Physics.h"
#include "hind/Project.h"
#include "hind/Scene.h"
#include "hind/Script.h"

using namespace hind;

namespace {
struct SFx {
    Scene scene; GameObject* go; ScriptEngine eng;
    SFx() : go(nullptr), eng(scene) { registerBuiltinComponents(); go = scene.createObject("Hero"); }
    Result add(const std::string& src, const char* name = "hero.lua") { return eng.attach(go, name, src); }
    bool hasError(const std::string& needle) const {
        for (auto& e : eng.errors()) if (e.message.find(needle) != std::string::npos) return true;
        return false;
    }
};
}  // namespace

TEST(script_update_moves_object_and_dt_is_passed) {
    SFx f; CHECK(f.add("function update(dt) local x,y,z = self:get_position(); self:set_position(x + dt, y + 1, z) end").ok);
    CHECK(f.eng.update(0.5f)); CHECK(f.eng.update(0.5f));
    CHECK_NEAR(f.go->transform.position.x, 1.0f, 1e-5); CHECK_NEAR(f.go->transform.position.y, 2.0f, 1e-5);
    CHECK(f.eng.errors().empty());
}
TEST(script_start_runs_once_before_first_update) {
    SFx f; CHECK(f.add("n = 0\nfunction start() hind.log('start') ; n = n + 100 end\nfunction update(dt) n = n + 1; hind.log('u'..n) end").ok);
    f.eng.update(0.1f); f.eng.update(0.1f);
    CHECK_EQ(f.eng.logs().size(), 3u); CHECK(f.eng.logs()[0].find("start") != std::string::npos);
    CHECK(f.eng.logs()[1].find("u101") != std::string::npos); CHECK(f.eng.logs()[2].find("u102") != std::string::npos);
}
TEST(script_syntax_error_rejected_with_line_and_not_attached) {
    SFx f; Result r = f.add("function update(dt)\n  local x = = 1\nend");
    CHECK(!r.ok); CHECK(r.error.find("hero.lua") != std::string::npos); CHECK(r.error.find(":2:") != std::string::npos);
    CHECK_EQ(f.eng.scriptCount(), 0u);
}
TEST(script_toplevel_runtime_error_rejected) {
    SFx f; CHECK(!f.add("local t = nil; t.x = 1").ok); CHECK_EQ(f.eng.scriptCount(), 0u);
}
TEST(script_runtime_error_disables_only_that_script) {
    SFx f; GameObject* other = f.scene.createObject("Other");
    CHECK(f.add("function update(dt) error('boom') end", "bad.lua").ok);
    CHECK(f.eng.attach(other, "good.lua", "function update(dt) local x,y,z = self:get_position(); self:set_position(x+1,y,z) end").ok);
    f.eng.update(0.1f); f.eng.update(0.1f);
    CHECK_NEAR(other->transform.position.x, 2.0f, 1e-5);
    CHECK_EQ(f.eng.errors().size(), 1u); CHECK(f.hasError("boom")); CHECK(f.eng.errors()[0].script == "bad.lua");
    CHECK_EQ(f.eng.activeScriptCount(), 1u);
}
TEST(script_infinite_loop_is_aborted_and_engine_survives) {
    SFx f; GameObject* other = f.scene.createObject("Other");
    CHECK(f.add("function update(dt) while true do end end", "loop.lua").ok);
    CHECK(f.eng.attach(other, "good.lua", "function update(dt) self:set_position(5,0,0) end").ok);
    CHECK(f.eng.update(0.1f));
    CHECK(f.hasError("حد التعليمات")); CHECK_NEAR(other->transform.position.x, 5.0f, 1e-5);
}
TEST(script_infinite_loop_inside_coroutine_is_aborted) {
    SFx f; CHECK(f.add("function update(dt) local co = coroutine.wrap(function() while true do end end); co() end").ok);
    CHECK(f.eng.update(0.1f)); CHECK(f.hasError("حد التعليمات"));
}
TEST(script_memory_bomb_is_contained) {
    SFx f; CHECK(f.add("function update(dt) local t = {} for i = 1, 1e9 do t[i] = {i} end end").ok);
    CHECK(f.eng.update(0.1f)); CHECK(!f.eng.errors().empty());
    SFx g; CHECK(g.add("function update(dt) local s = string.rep('x', 2^31) end").ok); CHECK(g.eng.update(0.1f)); CHECK(!g.eng.errors().empty());
}
TEST(script_toplevel_infinite_loop_rejected_on_attach) {
    SFx f; Result r = f.add("while true do end"); CHECK(!r.ok); CHECK(r.error.find("حد التعليمات") != std::string::npos);
}
TEST(script_sandbox_has_no_dangerous_globals) {
    SFx f;
    CHECK(f.add(R"(
      local bad = {}
      for _, n in ipairs({"os","io","package","debug","require","dofile","loadfile","loadstring","rawgetmetatable"}) do
        if _G and _G[n] ~= nil then bad[#bad+1] = n end
        if rawget(_ENV, n) ~= nil then bad[#bad+1] = n end
      end
      if string.dump ~= nil then bad[#bad+1] = "string.dump" end
      if collectgarbage("collect") ~= 0 and false then end
      hind.log("bad=" .. table.concat(bad, ","))
    )").ok);
    CHECK_EQ(f.eng.logs().size(), 1u); CHECK(f.eng.logs()[0].find("bad=") != std::string::npos);
    CHECK(f.eng.logs()[0].find("bad=" ) + 4 == f.eng.logs()[0].size() || f.eng.logs()[0].back() == '=');
}
TEST(script_load_is_text_only_and_sandboxed) {
    SFx f;
    CHECK(f.add(R"(
      local f = load("return 1 + 2"); hind.log("a=" .. tostring(f and f()))
      local g, err = load("\27Lua\0\0\0"); hind.log("b=" .. tostring(g))
      local h = load("return os"); hind.log("c=" .. tostring(h and h()))
      local k, e2 = load(function() return nil end); hind.log("d=" .. tostring(k))
    )").ok);
    auto& L = f.eng.logs(); CHECK_EQ(L.size(), 4u);
    CHECK(L[0].find("a=3") != std::string::npos); CHECK(L[1].find("b=nil") != std::string::npos);
    CHECK(L[2].find("c=nil") != std::string::npos); CHECK(L[3].find("d=nil") != std::string::npos);
}
TEST(script_cannot_touch_string_metatable) {
    SFx f; CHECK(f.add("hind.log('m=' .. tostring(getmetatable('')))").ok);
    CHECK(f.eng.logs()[0].find("m=nil") != std::string::npos);
}
TEST(script_globals_isolated_between_scripts_and_libs_not_shared) {
    SFx f; GameObject* o = f.scene.createObject("O");
    CHECK(f.add("counter = 5; string.custom = 1; math.pi = 3").ok);
    CHECK(f.eng.attach(o, "b.lua", "hind.log('c=' .. tostring(counter) .. ' s=' .. tostring(string.custom) .. ' pi=' .. tostring(math.pi > 3.14))").ok);
    CHECK(f.eng.logs()[0].find("c=nil s=nil pi=true") != std::string::npos);
}
TEST(script_object_api_rotation_scale_active_name) {
    SFx f;
    CHECK(f.add(R"(
      self:set_rotation(0, 90, 0); self:set_scale(2, 3, 4); self:set_active(false)
      local rx, ry, rz = self:get_rotation(); hind.log(self:get_name() .. ' ' .. string.format('%.1f', ry) .. ' ' .. tostring(self:is_active()))
    )").ok);
    CHECK_NEAR(f.go->transform.scale.z, 4, 1e-6); CHECK(!f.go->active());
    CHECK(f.eng.logs()[0].find("Hero 90.0 false") != std::string::npos);
}
TEST(script_find_and_equality_and_children) {
    SFx f; GameObject* t = f.scene.createObject("Target"); f.scene.createObject("Kid", t);
    CHECK(f.add(R"(
      local t = hind.find("Target"); local none = hind.find("Nope")
      hind.log('f=' .. tostring(t ~= nil) .. ' n=' .. tostring(none) .. ' eq=' .. tostring(t == hind.find("Target")) .. ' self=' .. tostring(t == self))
      local k = t:find_child("Kid"); hind.log('k=' .. tostring(k and k:get_name()))
      k:set_position(1, 2, 3)
    )").ok);
    CHECK(f.eng.logs()[0].find("f=true n=nil eq=true self=false") != std::string::npos); CHECK(f.eng.logs()[1].find("k=Kid") != std::string::npos);
    CHECK_NEAR(t->children()[0]->transform.position.z, 3, 1e-6);
}
TEST(script_destroyed_object_access_is_error_not_crash) {
    SFx f; GameObject* t = f.scene.createObject("Victim");
    CHECK(f.add("local v = hind.find('Victim'); function update(dt) v:set_position(1,1,1) end").ok);
    f.scene.destroyObject(t); CHECK(f.eng.update(0.1f)); CHECK(!f.eng.errors().empty());
}
TEST(script_for_destroyed_owner_is_skipped_silently) {
    SFx f; GameObject* o = f.scene.createObject("Temp");
    CHECK(f.eng.attach(o, "t.lua", "function update(dt) hind.log('tick') end").ok);
    f.scene.destroyObject(o); CHECK(f.eng.update(0.1f)); CHECK(f.eng.errors().empty()); CHECK_EQ(f.eng.logs().size(), 0u);
}
TEST(script_set_position_rejects_non_finite_and_bad_types) {
    SFx f; CHECK(f.add("function update(dt) self:set_position(0/0, 0, 0) end").ok); f.eng.update(0.1f);
    CHECK(!f.eng.errors().empty()); CHECK(std::isfinite(f.go->transform.position.x)); CHECK_EQ(f.go->transform.position.x, 0.0f);
    SFx g; CHECK(g.add("function update(dt) self:set_position('a', 0, 0) end").ok); g.eng.update(0.1f); CHECK(!g.eng.errors().empty());
}
TEST(script_log_limits_line_count_and_length) {
    ScriptLimits lim; lim.maxLogLines = 5; Scene s; ScriptEngine e(s, nullptr, lim); GameObject* g = s.createObject("G");
    CHECK(e.attach(g, "l.lua", "for i = 1, 100 do hind.log(i) end hind.log(string.rep('x', 100000))").ok);
    CHECK(e.logs().size() <= 6u); for (auto& l : e.logs()) CHECK(l.size() < 5000u);
}
TEST(script_time_and_random_are_deterministic) {
    auto run = [] {
        SFx f; f.add("function update(dt) hind.log(string.format('%.3f %.6f %d', hind.time(), hind.random(), math.random(1, 1000))) end");
        f.eng.update(0.25f); f.eng.update(0.25f); return f.eng.logs();
    };
    auto a = run(), b = run(); CHECK_EQ(a.size(), 2u); CHECK(a == b); CHECK(a[1].find("0.500") == 0);
}
TEST(script_raycast_uses_physics_world) {
    Scene s; GameObject* wall = s.createObject("Wall"); wall->transform.position = {0, 0, 10}; wall->addComponent<BoxCollider>()->size = {4, 4, 2};
    GameObject* g = s.createObject("Hero"); PhysicsWorld w; w.build(s); ScriptEngine e(s, &w);
    CHECK(e.attach(g, "r.lua", R"(
      local h = hind.raycast(0,0,0, 0,0,1, 100); hind.log(string.format('%s %.2f %.1f', h.object:get_name(), h.distance, h.nz))
      hind.log(tostring(hind.raycast(0,0,0, 0,1,0, 100)))
    )").ok);
    CHECK(e.logs()[0].find("Wall 9.00 -1.0") != std::string::npos); CHECK(e.logs()[1].find("nil") != std::string::npos);
    Scene s2; ScriptEngine e2(s2); GameObject* g2 = s2.createObject("H"); CHECK(e2.attach(g2, "r.lua", "hind.log(tostring(hind.raycast(0,0,0,0,0,1,10)))").ok);
    CHECK(e2.logs()[0].find("nil") != std::string::npos);   // بلا فيزياء: لا إصابة وليس خطأ
}
TEST(script_trigger_callbacks_receive_other_object) {
    SFx f; GameObject* zone = f.scene.createObject("Zone");
    CHECK(f.add("function on_trigger_enter(o) hind.log('enter ' .. o:get_name()) end\nfunction on_trigger_exit(o) hind.log('exit ' .. o:get_name()) end").ok);
    f.eng.notifyTrigger(f.go->id(), zone->id(), TriggerEvent::Enter); f.eng.notifyTrigger(zone->id(), f.go->id(), TriggerEvent::Exit);
    CHECK_EQ(f.eng.logs().size(), 2u); CHECK(f.eng.logs()[0].find("enter Zone") != std::string::npos); CHECK(f.eng.logs()[1].find("exit Zone") != std::string::npos);
}
TEST(script_oversized_source_and_bad_names_rejected) {
    SFx f; CHECK(!f.add(std::string(2 << 20, ' ')).ok);
    CHECK(!f.eng.attach(nullptr, "x.lua", "").ok); CHECK(!f.add("", "").ok);
    CHECK(f.add("-- ok", "fine.lua").ok);
}
TEST(script_pcall_error_handling_inside_script_works) {
    SFx f; CHECK(f.add("local ok, e = pcall(function() error('inner') end); hind.log(tostring(ok) .. ' ' .. tostring(e))").ok);
    CHECK(f.eng.logs()[0].find("false") == 0 && f.eng.logs()[0].find("inner") != std::string::npos);
}
TEST(script_stack_overflow_is_error_not_crash) {
    SFx f; CHECK(f.add("local function r(n) return 1 + r(n + 1) end; function update(dt) r(1) end").ok); CHECK(f.eng.update(0.1f)); CHECK(!f.eng.errors().empty());
}

TEST(script_component_serialization) {
    registerBuiltinComponents(); Script a; a.source = Guid::generate(); a.enabled = false;
    Script b; std::string e; CHECK(b.deserialize(a.serialize(), &e)); CHECK(b.source == a.source); CHECK(!b.enabled);
    Json bad = Json::object(); bad.set("source", Json("zz")); CHECK(!b.deserialize(bad, &e));
    CHECK(ComponentRegistry::instance().create("Script") != nullptr);
}
TEST(script_attach_scene_loads_lua_assets_from_project_and_reports_missing) {
    TempDir d; std::unique_ptr<Project> p; registerBuiltinComponents(); CHECK(Project::create(d.path / "g", "G", p).ok);
    { std::ofstream o(d.path / "g/Assets/spin.lua"); o << "function update(dt) local x,y,z = self:get_position(); self:set_position(x+1,y,z) end"; }
    { std::ofstream o(d.path / "g/Assets/broken.lua"); o << "function ("; }
    ScanReport sr; p->assets().scan(sr);
    Scene s; GameObject* a = s.createObject("A"); GameObject* b = s.createObject("B"); GameObject* c = s.createObject("C"); GameObject* dd = s.createObject("D");
    a->addComponent<Script>()->source = p->assets().findByPath("Assets/spin.lua")->guid;
    b->addComponent<Script>()->source = p->assets().findByPath("Assets/broken.lua")->guid;
    c->addComponent<Script>()->source = Guid::generate();
    auto* off = dd->addComponent<Script>(); off->source = p->assets().findByPath("Assets/spin.lua")->guid; off->enabled = false;
    ScriptEngine e(s); int n = e.attachSceneScripts(*p);
    CHECK_EQ(n, 1); CHECK_EQ(e.errors().size(), 2u); e.update(1.0f);
    CHECK_NEAR(a->transform.position.x, 1.0f, 1e-5); CHECK_NEAR(dd->transform.position.x, 0.0f, 1e-6);
}
TEST(script_cannot_swallow_timeout_with_pcall_or_resume) {
    SFx f; CHECK(f.add("function update(dt) while true do pcall(function() while true do end end) end end", "p.lua").ok);
    CHECK(f.eng.update(0.1f)); CHECK(f.hasError("حد التعليمات"));
    SFx g; CHECK(g.add("function update(dt) while true do local co = coroutine.create(function() while true do end end); coroutine.resume(co) end end").ok);
    CHECK(g.eng.update(0.1f)); CHECK(g.hasError("حد التعليمات"));
    SFx h; CHECK(h.add("function update(dt) while true do xpcall(function() while true do end end, function(m) return m end) end end").ok);
    CHECK(h.eng.update(0.1f)); CHECK(h.hasError("حد التعليمات"));
}
TEST(script_engine_instances_are_independent) {
    Scene s1, s2; ScriptEngine a(s1), b(s2); GameObject* g1 = s1.createObject("A"); GameObject* g2 = s2.createObject("A");
    CHECK(a.attach(g1, "x.lua", "n = (n or 0) + 1; hind.log(n)").ok); CHECK(b.attach(g2, "x.lua", "hind.log(tostring(n))").ok);
    CHECK(a.logs()[0] == "1"); CHECK(b.logs()[0] == "nil");
}
