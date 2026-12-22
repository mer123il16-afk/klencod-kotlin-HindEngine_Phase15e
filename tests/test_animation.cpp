#include <cmath>

#include "TestFramework.h"
#include "hind/Animation.h"
#include "hind/Component.h"
#include "hind/Scene.h"

using namespace hind;

namespace {
Json PJ(const std::string& t) { Json j; std::string e; if (!Json::parse(t, j, &e)) throw std::runtime_error("bad json in test: " + e); return j; }

Curve line(std::initializer_list<std::pair<float, float>> k, Interp i = Interp::Linear) {
    Curve c; c.interp = i; for (auto& p : k) c.keys.push_back({p.first, p.second}); return c;
}
AnimationClip moveClip(const std::string& name, float toX, float dur = 1, bool loop = false, const std::string& path = "") {
    AnimationClip c; c.name = name; c.duration = dur; c.loop = loop;
    c.tracks.push_back({path, "position.x", line({{0, 0}, {dur, toX}})});
    return c;
}
}  // namespace

TEST(curve_linear_clamps_and_interpolates) {
    Curve c = line({{0, 0}, {2, 10}});
    CHECK_NEAR(c.evaluate(1), 5, 1e-5); CHECK_NEAR(c.evaluate(-5), 0, 1e-6); CHECK_NEAR(c.evaluate(99), 10, 1e-6);
    CHECK_NEAR(c.evaluate(0.5f), 2.5f, 1e-5);
}
TEST(curve_step_holds_value_until_next_key) {
    Curve c = line({{0, 1}, {1, 5}, {2, 9}}, Interp::Step);
    CHECK_EQ(c.evaluate(0.99f), 1.0f); CHECK_EQ(c.evaluate(1.0f), 5.0f); CHECK_EQ(c.evaluate(1.5f), 5.0f); CHECK_EQ(c.evaluate(2), 9.0f);
}
TEST(curve_smooth_has_flat_ends_and_midpoint) {
    Curve c = line({{0, 0}, {1, 10}}, Interp::Smooth);
    CHECK_NEAR(c.evaluate(0.5f), 5, 1e-5); CHECK(c.evaluate(0.1f) < 1.0f); CHECK(c.evaluate(0.9f) > 9.0f);
}
TEST(curve_single_key_and_empty) {
    CHECK_EQ(line({{3, 7}}).evaluate(0), 7.0f); CHECK_EQ(line({{3, 7}}).evaluate(100), 7.0f);
    Curve e; CHECK_EQ(e.evaluate(1), 0.0f);
}
TEST(curve_multi_segment_binary_search) {
    Curve c = line({{0, 0}, {1, 10}, {2, 0}, {3, 30}});
    CHECK_NEAR(c.evaluate(1.5f), 5, 1e-5); CHECK_NEAR(c.evaluate(2.5f), 15, 1e-4);
}
TEST(clip_json_roundtrip_and_duration_from_keys) {
    AnimationClip c = moveClip("Walk", 4, 2, true, "Body/Arm");
    c.tracks.push_back({"", "active", line({{0, 1}, {1, 0}}, Interp::Step)});
    Json j = c.toJson(); AnimationClip d; std::string err;
    CHECK(AnimationClip::fromJson(j, d, &err));
    CHECK_EQ(d.name, std::string("Walk")); CHECK(d.loop); CHECK_NEAR(d.duration, 2, 1e-6);
    CHECK_EQ(d.tracks.size(), 2u); CHECK_EQ(d.tracks[0].path, std::string("Body/Arm")); CHECK(d.tracks[1].curve.interp == Interp::Step);
    CHECK_EQ(d.tracks[0].curve.keys.size(), 2u);
}
TEST(clip_rejects_bad_documents) {
    AnimationClip d; std::string e;
    CHECK(!AnimationClip::fromJson(PJ(R"({"format":"x","version":1,"tracks":[]})"), d, &e));
    CHECK(!AnimationClip::fromJson(PJ(R"({"format":"hindanim","version":9,"tracks":[]})"), d, &e));
    CHECK(!AnimationClip::fromJson(PJ(R"({"format":"hindanim","version":1,"tracks":[{"path":"","property":"nope.x","keys":[[0,1]]}]})"), d, &e));
    CHECK(!AnimationClip::fromJson(PJ(R"({"format":"hindanim","version":1,"tracks":[{"path":"../x","property":"position.x","keys":[[0,1]]}]})"), d, &e));
    CHECK(!AnimationClip::fromJson(PJ(R"({"format":"hindanim","version":1,"tracks":[{"path":"","property":"position.x","keys":[[1,1],[0,2]]}]})"), d, &e));
    CHECK(!AnimationClip::fromJson(PJ(R"({"format":"hindanim","version":1,"tracks":[{"path":"","property":"position.x","keys":[[0,1],[0,2]]}]})"), d, &e));
    CHECK(!AnimationClip::fromJson(PJ(R"({"format":"hindanim","version":1,"tracks":[{"path":"","property":"position.x","keys":[[-1,1]]}]})"), d, &e));
    CHECK(!AnimationClip::fromJson(PJ(R"({"format":"hindanim","version":1,"tracks":[{"path":"","property":"position.x","keys":[[0,"a"]]}]})"), d, &e));
    CHECK(!AnimationClip::fromJson(PJ(R"({"format":"hindanim","version":1,"tracks":[{"path":"","property":"position.x","keys":[]}]})"), d, &e));
    CHECK(!AnimationClip::fromJson(PJ(R"({"format":"hindanim","version":1,"tracks":[{"path":"","property":"position.x","interp":"cubic","keys":[[0,1]]}]})"), d, &e));
}
TEST(clip_rejects_too_many_keys_or_tracks) {
    std::string keys = "["; for (int i = 0; i < 100001; ++i) keys += (i ? "," : "") + std::string("[") + std::to_string(i) + ",0]"; keys += "]";
    AnimationClip d; std::string e;
    CHECK(!AnimationClip::fromJson(PJ(R"({"format":"hindanim","version":1,"tracks":[{"path":"","property":"position.x","keys":)" + keys + "}]}"), d, &e));
}

static GameObject* tree(Scene& s) {
    GameObject* root = s.createObject("Root"); GameObject* body = s.createObject("Body", root);
    s.createObject("Arm", body); s.createObject("Arm", root);   // اسم مكرر بمستوى آخر
    return root;
}
TEST(clip_apply_position_rotation_scale_active_by_path) {
    Scene s; GameObject* r = tree(s); GameObject* arm = r->children()[0]->children()[0];
    AnimationClip c; c.duration = 1;
    c.tracks.push_back({"Body/Arm", "position.y", line({{0, 0}, {1, 4}})});
    c.tracks.push_back({"Body/Arm", "rotation.y", line({{0, 0}, {1, 90}})});
    c.tracks.push_back({"Body", "scale.x", line({{0, 1}, {1, 3}})});
    c.tracks.push_back({"", "active", line({{0, 1}, {1, 0}}, Interp::Step)});
    AnimationReport rep; applyClip(r, c, 0.5f, 1.0f, rep);
    CHECK_NEAR(arm->transform.position.y, 2, 1e-5);
    Vec3 e = arm->transform.rotation.toEulerDeg(); CHECK_NEAR(e.y, 45, 1e-3);
    CHECK_NEAR(r->children()[0]->transform.scale.x, 2, 1e-5); CHECK(r->active());
    applyClip(r, c, 1.0f, 1.0f, rep); CHECK(!r->active()); CHECK_EQ(rep.missing, 0);
}
TEST(clip_apply_does_not_touch_unanimated_properties) {
    Scene s; GameObject* r = tree(s); r->transform.position = {1, 2, 3}; r->transform.scale = {2, 2, 2};
    AnimationClip c = moveClip("m", 10); AnimationReport rep; applyClip(r, c, 1.0f, 1.0f, rep);
    CHECK_NEAR(r->transform.position.x, 10, 1e-5); CHECK_NEAR(r->transform.position.y, 2, 1e-6); CHECK_NEAR(r->transform.scale.z, 2, 1e-6);
}
TEST(clip_apply_missing_path_counted_not_fatal) {
    Scene s; GameObject* r = tree(s);
    AnimationClip c = moveClip("m", 5, 1, false, "Nope/Child"); AnimationReport rep; applyClip(r, c, 1.0f, 1.0f, rep);
    CHECK_EQ(rep.missing, 1); CHECK_NEAR(r->transform.position.x, 0, 1e-6);
}
TEST(clip_apply_weight_blends_from_current_value) {
    Scene s; GameObject* r = tree(s); r->transform.position.x = 10;
    AnimationClip c = moveClip("m", 20); AnimationReport rep; applyClip(r, c, 1.0f, 0.25f, rep);   // 10→20 بوزن 0.25
    CHECK_NEAR(r->transform.position.x, 12.5f, 1e-4);
}
TEST(clip_time_wrapping_loop_vs_clamp) {
    AnimationClip c = moveClip("m", 10, 2, true);
    CHECK_NEAR(c.wrapTime(2.5f), 0.5f, 1e-5); CHECK_NEAR(c.wrapTime(4.0f), 0.0f, 1e-5); CHECK_NEAR(c.wrapTime(-0.5f), 1.5f, 1e-5);
    c.loop = false; CHECK_NEAR(c.wrapTime(2.5f), 2.0f, 1e-6); CHECK_NEAR(c.wrapTime(-1), 0.0f, 1e-6);
}

// ---------------- Controller
static AnimatorController twoStates() {
    AnimatorController c; c.params = {{"go", ParamType::Bool, 0}, {"speed", ParamType::Float, 0}, {"hit", ParamType::Trigger, 0}, {"n", ParamType::Int, 0}};
    c.states = {{"Idle", Guid(), "idle", 1.0f}, {"Run", Guid(), "run", 1.0f}};
    c.defaultState = "Idle";
    return c;
}
TEST(controller_json_roundtrip_and_validation) {
    AnimatorController c = twoStates();
    Transition t; t.from = "Idle"; t.to = "Run"; t.duration = 0.2f; t.conditions.push_back({"go", CondOp::IsTrue, 0}); c.transitions.push_back(t);
    AnimatorController d; std::string e; CHECK(AnimatorController::fromJson(c.toJson(), d, &e));
    CHECK_EQ(d.states.size(), 2u); CHECK_EQ(d.transitions.size(), 1u); CHECK(d.transitions[0].conditions[0].op == CondOp::IsTrue);
    CHECK_EQ(d.defaultState, std::string("Idle")); CHECK_NEAR(d.transitions[0].duration, 0.2, 1e-6);

    AnimatorController bad = c; bad.defaultState = "Nope"; CHECK(!AnimatorController::fromJson(bad.toJson(), d, &e));
    bad = c; bad.states.push_back({"Idle", Guid(), "", 1}); CHECK(!AnimatorController::fromJson(bad.toJson(), d, &e));       // اسم مكرر
    bad = c; bad.transitions[0].to = "Ghost"; CHECK(!AnimatorController::fromJson(bad.toJson(), d, &e));
    bad = c; bad.transitions[0].conditions[0].param = "ghost"; CHECK(!AnimatorController::fromJson(bad.toJson(), d, &e));
    bad = c; bad.transitions[0].from = "Ghost"; CHECK(!AnimatorController::fromJson(bad.toJson(), d, &e));
    bad = c; bad.transitions[0].duration = -1; CHECK(!AnimatorController::fromJson(bad.toJson(), d, &e));
    bad = c; bad.states.clear(); CHECK(!AnimatorController::fromJson(bad.toJson(), d, &e));
}
TEST(controller_rejects_condition_op_that_does_not_fit_param_type) {
    AnimatorController c = twoStates(); Transition t; t.from = "Idle"; t.to = "Run"; t.conditions.push_back({"go", CondOp::Greater, 1}); c.transitions.push_back(t);
    AnimatorController d; std::string e; CHECK(!AnimatorController::fromJson(c.toJson(), d, &e));
}

struct AnimFx {
    Scene scene; GameObject* root; AnimatorController ctrl; std::map<std::string, AnimationClip> clips; AnimatorRuntime rt;
    AnimFx() {
        root = scene.createObject("Root");
        clips["idle"] = moveClip("idle", 0, 1, true);
        clips["run"] = moveClip("run", 10, 1, true);
        clips["run"].tracks[0].curve = line({{0, 100}, {1, 100}});   // Run: x ثابت 100
        clips["idle"].tracks[0].curve = line({{0, 0}, {1, 0}});      // Idle: x ثابت 0
        ctrl = twoStates();
    }
    void start() {
        rt.init(ctrl, [this](const AnimState& s) -> const AnimationClip* { auto it = clips.find(s.clipName); return it == clips.end() ? nullptr : &it->second; });
    }
    void upd(float dt) { CHECK(rt.update(dt)); AnimationReport r; rt.apply(root, r); }
};
TEST(animator_starts_in_default_state_and_plays_clip) {
    AnimFx f; f.start(); f.upd(0.1f);
    CHECK_EQ(f.rt.currentState(), std::string("Idle")); CHECK_NEAR(f.root->transform.position.x, 0, 1e-5); CHECK(!f.rt.inTransition());
}
TEST(animator_bool_transition_blends_over_duration) {
    AnimFx f; Transition t; t.from = "Idle"; t.to = "Run"; t.duration = 1.0f; t.conditions.push_back({"go", CondOp::IsTrue, 0}); f.ctrl.transitions.push_back(t);
    f.start(); f.upd(0.1f); CHECK_EQ(f.rt.currentState(), std::string("Idle"));
    CHECK(f.rt.setBool("go", true)); f.upd(0.0f + 1e-4f); CHECK(f.rt.inTransition());
    f.upd(0.5f); CHECK_NEAR(f.root->transform.position.x, 50, 2.0);            // منتصف المزج بين 0 و100
    f.upd(0.6f); CHECK(!f.rt.inTransition()); CHECK_EQ(f.rt.currentState(), std::string("Run")); CHECK_NEAR(f.root->transform.position.x, 100, 1e-3);
}
TEST(animator_zero_duration_transition_is_immediate) {
    AnimFx f; Transition t; t.from = "Idle"; t.to = "Run"; t.duration = 0; t.conditions.push_back({"go", CondOp::IsTrue, 0}); f.ctrl.transitions.push_back(t);
    f.start(); f.rt.setBool("go", true); f.upd(0.01f);
    CHECK_EQ(f.rt.currentState(), std::string("Run")); CHECK_NEAR(f.root->transform.position.x, 100, 1e-3);
}
TEST(animator_trigger_consumed_once) {
    AnimFx f; Transition a; a.from = "Idle"; a.to = "Run"; a.duration = 0; a.conditions.push_back({"hit", CondOp::Trigger, 0}); f.ctrl.transitions.push_back(a);
    Transition b; b.from = "Run"; b.to = "Idle"; b.duration = 0; b.hasExitTime = true; b.exitTime = 0.5f; f.ctrl.transitions.push_back(b);
    f.start(); f.rt.setTrigger("hit"); f.upd(0.01f); CHECK_EQ(f.rt.currentState(), std::string("Run"));
    f.upd(0.2f); CHECK_EQ(f.rt.currentState(), std::string("Run"));       // لم يبلغ exitTime
    f.upd(0.4f); CHECK_EQ(f.rt.currentState(), std::string("Idle"));      // بلغ 0.5 → رجوع
    f.upd(0.1f); CHECK_EQ(f.rt.currentState(), std::string("Idle"));      // لا إعادة تفعيل للـTrigger
}
TEST(animator_any_state_transition_and_numeric_conditions) {
    AnimFx f; Transition t; t.from = "Any"; t.to = "Run"; t.duration = 0;
    t.conditions.push_back({"speed", CondOp::Greater, 2}); t.conditions.push_back({"n", CondOp::Equals, 3}); f.ctrl.transitions.push_back(t);
    f.start(); f.rt.setFloat("speed", 3); f.upd(0.01f); CHECK_EQ(f.rt.currentState(), std::string("Idle"));   // n لم يتحقق
    f.rt.setInt("n", 3); f.upd(0.01f); CHECK_EQ(f.rt.currentState(), std::string("Run"));
}
TEST(animator_any_state_does_not_retrigger_into_same_state) {
    AnimFx f; Transition t; t.from = "Any"; t.to = "Run"; t.duration = 0.5f; t.conditions.push_back({"go", CondOp::IsTrue, 0}); f.ctrl.transitions.push_back(t);
    f.start(); f.rt.setBool("go", true); f.upd(0.01f); f.upd(0.6f);
    CHECK_EQ(f.rt.currentState(), std::string("Run")); CHECK(!f.rt.inTransition()); f.upd(0.1f); CHECK(!f.rt.inTransition());
}
TEST(animator_param_type_and_unknown_checks) {
    AnimFx f; f.start();
    CHECK(!f.rt.setBool("nope", true)); CHECK(!f.rt.setFloat("go", 1)); CHECK(!f.rt.setTrigger("speed")); CHECK(!f.rt.setInt("speed", 1));
    CHECK(!f.rt.setFloat("speed", NAN)); CHECK(f.rt.setFloat("speed", 1.5f)); CHECK_NEAR(f.rt.getFloat("speed"), 1.5f, 1e-6);
}
TEST(animator_speed_scales_time_and_invalid_dt_rejected) {
    AnimFx f; f.clips["idle"].tracks[0].curve = line({{0, 0}, {1, 10}}); f.ctrl.states[0].speed = 2.0f; f.start();
    f.upd(0.25f); CHECK_NEAR(f.root->transform.position.x, 5, 1e-4);
    CHECK(!f.rt.update(-1)); CHECK(!f.rt.update(NAN)); CHECK(!f.rt.update(100));
}
TEST(animator_missing_clip_is_reported_not_fatal) {
    AnimFx f; f.clips.erase("idle"); f.start(); AnimationReport r; CHECK(f.rt.update(0.1f)); f.rt.apply(f.root, r);
    CHECK_EQ(r.missingClips, 1);
}
TEST(animator_nonlooping_clip_reports_finished_normalized_time) {
    AnimFx f; f.clips["idle"].loop = false; f.start(); f.upd(0.5f); CHECK_NEAR(f.rt.normalizedTime(), 0.5f, 1e-4);
    f.upd(2.0f); CHECK_NEAR(f.rt.normalizedTime(), 1.0f, 1e-4);
}
TEST(animator_is_deterministic) {
    auto run = [] { AnimFx f; Transition t; t.from = "Idle"; t.to = "Run"; t.duration = 0.3f; t.conditions.push_back({"go", CondOp::IsTrue, 0}); f.ctrl.transitions.push_back(t);
        f.start(); f.rt.setBool("go", true); for (int i = 0; i < 30; ++i) f.upd(1.0f / 60); return f.root->transform.position.x; };
    CHECK_EQ(run(), run());
}
TEST(animator_component_serialization) {
    registerBuiltinComponents(); Animator a; a.controller = Guid::generate(); a.speed = 2.0f; a.enabled = false;
    Animator b; std::string e; CHECK(b.deserialize(a.serialize(), &e)); CHECK(b.controller == a.controller); CHECK_EQ(b.speed, 2.0f); CHECK(!b.enabled);
    CHECK(!b.deserialize(PJ(R"({"speed":-1})"), &e)); CHECK(ComponentRegistry::instance().create("Animator") != nullptr);
}
