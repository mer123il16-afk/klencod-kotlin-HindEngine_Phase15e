#include <fstream>

#include "TestFramework.h"
#include "hind/Animation.h"
#include "hind/Component.h"
#include "hind/PlaySession.h"
#include "hind/Project.h"
#include "hind/Scene.h"
#include "hind/Script.h"

using namespace hind;

namespace {
struct World {
    Scene scene; GameObject* ball; GameObject* floor_;
    World() {
        registerBuiltinComponents();
        floor_ = scene.createObject("Floor"); floor_->transform.position = Vec3(0, -0.5f, 0);
        floor_->addComponent<BoxCollider>()->size = Vec3(20, 1, 20);
        ball = scene.createObject("Ball"); ball->transform.position = Vec3(0, 5, 0);
        ball->addComponent<Rigidbody>(); ball->addComponent<BoxCollider>();
    }
};
PlayOptions withScript(const std::string& src) {
    PlayOptions o; o.scripts = [src](const Guid&, std::string& name, std::string& text) { name = "t.lua"; text = src; return true; }; return o;
}
}  // namespace

TEST(play_runs_physics_on_a_copy_and_source_stays_untouched) {
    World w; PlaySession ps; CHECK(ps.state() == PlayState::Stopped);
    CHECK(ps.start(w.scene, PlayOptions()).ok); CHECK(ps.state() == PlayState::Running); CHECK(ps.scene() != nullptr);
    CHECK(ps.scene() != &w.scene); CHECK_EQ(ps.scene()->objectCount(), w.scene.objectCount());
    for (int i = 0; i < 60; ++i) CHECK(ps.step(1.0f / 60));
    GameObject* rb = ps.scene()->findByName("Ball");
    CHECK(rb->transform.position.y < 5.0f); CHECK(rb->transform.position.y > 0.3f);   // سقطت وتوقفت على الأرض
    CHECK_NEAR(w.ball->transform.position.y, 5.0f, 1e-6f);                            // المصدر لم يتغير
    for (int i = 0; i < 240; ++i) ps.step(1.0f / 60);
    CHECK_NEAR(ps.scene()->findByName("Ball")->transform.position.y, 0.5f, 0.1f);    // استقرت فوق الأرض
    CHECK_EQ(ps.frames(), 300u);
}
TEST(play_pause_resume_stop_and_restart) {
    World w; PlaySession ps; CHECK(!ps.step(0.016f));                // لا تشغيل = لا خطوة
    CHECK(ps.start(w.scene, PlayOptions()).ok); CHECK(!ps.start(w.scene, PlayOptions()).ok);   // بدء مزدوج مرفوض
    for (int i = 0; i < 10; ++i) ps.step(1.0f / 60);
    float y = ps.scene()->findByName("Ball")->transform.position.y;
    ps.pause(true); CHECK(ps.state() == PlayState::Paused); CHECK(!ps.step(0.016f));
    CHECK_NEAR(ps.scene()->findByName("Ball")->transform.position.y, y, 1e-9f);
    ps.pause(false); CHECK(ps.step(1.0f / 60)); CHECK(ps.scene()->findByName("Ball")->transform.position.y < y);
    ps.stop(); CHECK(ps.state() == PlayState::Stopped); CHECK(ps.scene() == nullptr); CHECK_EQ(ps.frames(), 0u);
    CHECK(ps.start(w.scene, PlayOptions()).ok); CHECK_NEAR(ps.scene()->findByName("Ball")->transform.position.y, 5.0f, 1e-6f);   // بداية جديدة نظيفة
}
TEST(play_rejects_bad_dt_without_changing_state) {
    World w; PlaySession ps; ps.start(w.scene, PlayOptions());
    CHECK(!ps.step(-1)); CHECK(!ps.step(NAN)); CHECK(!ps.step(5.0f)); CHECK_EQ(ps.frames(), 0u);
    CHECK(ps.step(0.2f)); CHECK_EQ(ps.frames(), 1u);                // dt كبير لكن ضمن الحد يُقسَّم داخلياً
}
TEST(play_scripts_run_and_errors_never_crash) {
    World w; w.ball->addComponent<Script>()->source = Guid::generate();
    PlaySession ps; CHECK(ps.start(w.scene, withScript("local t=0 function update(dt) t=t+dt hind.log('u') end")).ok);
    for (int i = 0; i < 3; ++i) ps.step(0.1f); CHECK_EQ(ps.logs().size(), 3u); CHECK(ps.errors().empty());
    World w2; w2.ball->addComponent<Script>()->source = Guid::generate();
    PlaySession bad; CHECK(bad.start(w2.scene, withScript("function update(dt) error('boom') end")).ok);
    CHECK(bad.step(0.1f)); CHECK(bad.step(0.1f)); CHECK(!bad.errors().empty());
    World w3; w3.ball->addComponent<Script>()->source = Guid::generate();
    PlaySession loop; CHECK(loop.start(w3.scene, withScript("function update(dt) while true do end end")).ok); CHECK(loop.step(0.1f)); CHECK(!loop.errors().empty());
}
TEST(play_missing_script_asset_is_reported_not_fatal) {
    World w; w.ball->addComponent<Script>()->source = Guid::generate();
    PlaySession ps; PlayOptions o; o.scripts = [](const Guid&, std::string&, std::string&) { return false; };
    CHECK(ps.start(w.scene, o).ok); CHECK(!ps.errors().empty()); CHECK(ps.step(0.016f));
    PlaySession none; CHECK(none.start(w.scene, PlayOptions()).ok); CHECK(!none.errors().empty());   // بلا مُحلِّل: تحذير أيضاً
}
TEST(play_trigger_events_reach_scripts) {
    Scene s; registerBuiltinComponents();
    GameObject* zone = s.createObject("Zone"); auto* bc = zone->addComponent<BoxCollider>(); bc->size = Vec3(4, 4, 4); bc->isTrigger = true; zone->addComponent<Script>()->source = Guid::generate();
    GameObject* ball = s.createObject("Ball"); ball->transform.position = Vec3(0, 6, 0); ball->addComponent<Rigidbody>(); ball->addComponent<SphereCollider>();
    PlaySession ps; CHECK(ps.start(s, withScript("function on_trigger_enter(o) hind.log('enter ' .. o:get_name()) end")).ok);
    for (int i = 0; i < 120; ++i) ps.step(1.0f / 60);
    bool seen = false; for (auto& l : ps.logs()) if (l == "enter Ball") seen = true; CHECK(seen);
}
TEST(play_animator_drives_runtime_object_only) {
    Scene s; registerBuiltinComponents(); GameObject* g = s.createObject("Door"); Guid ctrlId = Guid::generate(), clipId = Guid::generate();
    g->addComponent<Animator>()->controller = ctrlId;
    PlayOptions o;
    o.controllers = [&](const Guid& id, AnimatorController& c) { if (!(id == ctrlId)) return false; c.name = "C"; c.states.push_back({"Move", clipId, "", 1}); c.defaultState = "Move"; return true; };
    o.clips = [&](const Guid& id, AnimationClip& c) { if (!(id == clipId)) return false; c.name = "m"; c.duration = 1; c.loop = false; Curve cv; cv.keys.push_back({0, 0}); cv.keys.push_back({1, 10}); c.tracks.push_back({"", "position.x", cv}); return true; };
    PlaySession ps; CHECK(ps.start(s, o).ok); CHECK(ps.errors().empty());
    ps.step(0.5f); CHECK_NEAR(ps.scene()->findByName("Door")->transform.position.x, 5.0f, 0.2f);
    CHECK_NEAR(g->transform.position.x, 0.0f, 1e-9f);
    PlaySession bad; PlayOptions o2; o2.controllers = [](const Guid&, AnimatorController&) { return false; };
    CHECK(bad.start(s, o2).ok); CHECK(!bad.errors().empty()); CHECK(bad.step(0.1f));
}
TEST(play_stats_report_counts) {
    World w; w.ball->addComponent<Script>()->source = Guid::generate();
    PlaySession ps; ps.start(w.scene, withScript("function update(dt) end")); ps.step(0.016f);
    PlayStats st = ps.stats(); CHECK_EQ(st.objects, 2u); CHECK_EQ(st.bodies, 2u); CHECK_EQ(st.scripts, 1u); CHECK(st.lastStepMs >= 0); CHECK_EQ(st.frames, 1u);
}
TEST(play_project_resolvers_load_real_lua_assets) {
    TempDir d; std::unique_ptr<Project> p; registerBuiltinComponents(); CHECK(Project::create(d.path / "g", "G", p).ok);
    { std::ofstream o(d.path / "g/Assets/s.lua"); o << "function update(dt) hind.log('hello') end"; }
    ScanReport sr; p->assets().scan(sr);
    Scene s; GameObject* g = s.createObject("A"); g->addComponent<Script>()->source = p->assets().findByPath("Assets/s.lua")->guid;
    PlaySession ps; CHECK(ps.start(s, projectPlayOptions(*p)).ok); CHECK(ps.errors().empty()); ps.step(0.016f); CHECK_EQ(ps.logs().size(), 1u); CHECK(ps.logs()[0] == "hello");
}
