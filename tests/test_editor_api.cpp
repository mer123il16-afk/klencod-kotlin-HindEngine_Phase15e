#include <fstream>
#include "TestFramework.h"
#include "hind/editor/EditorApi.h"

using namespace hind;

static Json call(EditorApi& api, const std::string& cmd, const std::string& args = "") {
    Json out;
    std::string err;
    std::string raw = api.call(cmd, args);
    if (!Json::parse(raw, out, &err)) { std::printf("    bad json from %s: %s\n", cmd.c_str(), raw.c_str()); return Json(); }
    return out;
}
static bool ok(const Json& j) { return j.at("ok").asBool(); }

TEST(api_requires_project) {
    EngineSession s;
    EditorApi api(s);
    CHECK(!ok(call(api, "create", R"({"name":"A"})")));
    CHECK(!ok(call(api, "hierarchy")));
    CHECK(ok(call(api, "status")));
    CHECK(!call(api, "status").at("hasProject").asBool());
}

TEST(api_rejects_bad_input) {
    TempDir d;
    EngineSession s;
    EditorApi api(s);
    CHECK(ok(call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})")));
    CHECK(!ok(call(api, "nonsense")));
    CHECK(!ok(call(api, "create", "{not json")));
    CHECK(!ok(call(api, "select", R"({"id":"zz"})")));
    CHECK(!ok(call(api, "select", R"({"id":"00000000000000000000000000000001"})")));
    CHECK(!ok(call(api, "setTool", R"({"tool":"laser"})")));
    CHECK(!ok(call(api, "setTransform", R"({"id":"abc","position":[1,2,3]})")));
    CHECK(!ok(call(api, "undo")));  // لا شيء للتراجع
    CHECK(!ok(call(api, "layout.setSceneFraction", R"({"value":5})")));
    CHECK(!ok(call(api, "layout.setLanguage", R"({"language":"zz"})")));
    CHECK(!call(api, "create", R"({"name":""})").at("error").asString().empty());
}

TEST(api_full_editing_flow_with_persistence) {
    TempDir d;
    std::string path = (d.path / "p").string();
    std::string camId;
    {
        EngineSession s;
        EditorApi api(s);
        CHECK(ok(call(api, "project.create", R"({"path":")" + path + R"(","name":"Game"})")));
        Json h = call(api, "hierarchy");
        CHECK_EQ(h.at("nodes").size(), 2u);
        CHECK_EQ(h.at("nodes")[0].at("name").asString(), std::string("Main Camera"));
        camId = h.at("nodes")[0].at("id").asString();

        Json c = call(api, "create", R"({"name":"Player"})");
        CHECK(ok(c));
        std::string pid = c.at("id").asString();
        CHECK(call(api, "status").at("dirty").asBool());
        CHECK(ok(call(api, "setTransform", R"({"id":")" + pid + R"(","position":[1,2,3],"rotationEuler":[0,90,0],"scale":[2,2,2]})")));
        Json insp = call(api, "inspector", R"({"id":")" + pid + R"("})");
        CHECK_NEAR(insp.at("transform").at("position")[1].asNumber(), 2, 1e-6);
        CHECK_NEAR(insp.at("transform").at("rotationEuler")[1].asNumber(), 90, 1e-3);
        CHECK(ok(call(api, "addComponent", R"({"id":")" + pid + R"(","type":"Rigidbody"})")));
        CHECK(ok(call(api, "setComponent", R"({"id":")" + pid + R"(","index":0,"data":{"mass":70}})")));
        CHECK(!ok(call(api, "setComponent", R"({"id":")" + pid + R"(","index":0,"data":{"mass":"heavy"}})")));
        CHECK(ok(call(api, "reparent", R"({"id":")" + pid + R"(","parent":")" + camId + R"("})")));
        CHECK_EQ(call(api, "hierarchy").at("nodes")[1].at("depth").asInt(), 1);
        CHECK(ok(call(api, "undo")));  // تراجع عن reparent
        CHECK_EQ(call(api, "hierarchy").at("nodes")[1].at("depth").asInt(), 0);
        CHECK(call(api, "status").at("canRedo").asBool());
        CHECK(ok(call(api, "redo")));
        CHECK(ok(call(api, "project.save")));
        CHECK(!call(api, "status").at("dirty").asBool());
        CHECK(ok(call(api, "layout.setSceneFraction", R"({"value":0.4})")));
        CHECK(ok(call(api, "layout.setLanguage", R"({"language":"en"})")));
        CHECK(ok(call(api, "layout.moveTab", R"({"id":"console","order":0})")));
        CHECK(ok(call(api, "project.close")));
    }
    EngineSession s2;
    EditorApi api2(s2);
    CHECK(ok(call(api2, "project.open", R"({"path":")" + path + R"("})")));
    Json h = call(api2, "hierarchy");
    CHECK_EQ(h.at("nodes").size(), 3u);
    CHECK_EQ(h.at("nodes")[1].at("name").asString(), std::string("Player"));
    CHECK_EQ(h.at("nodes")[1].at("depth").asInt(), 1);  // ابن الكاميرا كما حُفظ
    std::string pid = h.at("nodes")[1].at("id").asString();
    Json insp = call(api2, "inspector", R"({"id":")" + pid + R"("})");
    CHECK_NEAR(insp.at("components")[0].at("data").at("mass").asNumber(), 70, 1e-6);
    Json lay = call(api2, "layout.get").at("layout");
    CHECK_NEAR(lay.at("sceneFraction").asNumber(), 0.4, 1e-6);
    CHECK_EQ(lay.at("language").asString(), std::string("en"));
    CHECK_EQ(lay.at("panels")[0].at("id").asString(), std::string("console"));
    CHECK(!call(api2, "status").at("dirty").asBool());
    CHECK(!call(api2, "status").at("canUndo").asBool());  // تاريخ جديد لكل جلسة
}

TEST(api_touch_editing_via_scene_view) {
    TempDir d;
    EngineSession s;
    EditorApi api(s);
    CHECK(ok(call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})")));
    Json c = call(api, "create", R"({"name":"Box"})");
    std::string id = c.at("id").asString();
    Editor& ed = s.editor();
    ed.camera.yawDeg = 0; ed.camera.pitchDeg = 0; ed.camera.target = {0, 0, 0}; ed.camera.distance = 20;
    // نقرة على المركز تلتقط الصندوق (الكاميرا الافتراضية في المشهد عند z=-10 لكنها خلفنا)
    ed.clearSelection();
    float sx, sy;
    ed.camera.project({0, 0, 0}, 800, 600, sx, sy);
    Json p = call(api, "pick", "{\"x\":" + std::to_string(sx) + ",\"y\":" + std::to_string(sy) + ",\"w\":800,\"h\":600}");
    CHECK(ok(p));
    CHECK(!p.at("id").asString().empty());
    // اللقطة اختارت شيئاً (الصندوق أو الكاميرا الافتراضية)؛ نختار الصندوق صراحة ثم نسحب
    CHECK(ok(call(api, "select", R"({"id":")" + id + R"("})")));
    GizmoFrame f = ed.gizmoFrame(s.scene().findById(Guid{}) ? nullptr : ed.primary());
    float x0, y0, x1, y1;
    ed.camera.project(f.origin + Vec3(f.size * 0.5f, 0, 0), 800, 600, x0, y0);
    ed.camera.project(f.origin + Vec3(f.size * 0.5f + 3, 0, 0), 800, 600, x1, y1);
    CHECK(ok(call(api, "gizmo.begin", "{\"x\":" + std::to_string(x0) + ",\"y\":" + std::to_string(y0) + ",\"w\":800,\"h\":600}")));
    CHECK(ok(call(api, "gizmo.drag", "{\"x\":" + std::to_string(x1) + ",\"y\":" + std::to_string(y1) + ",\"w\":800,\"h\":600}")));
    CHECK(ok(call(api, "gizmo.end")));
    Json insp = call(api, "inspector", R"({"id":")" + id + R"("})");
    CHECK_NEAR(insp.at("transform").at("position")[0].asNumber(), 3, 0.05);
    CHECK_EQ(call(api, "status").at("undoLabel").asString(), std::string("تحويل"));
    CHECK(!ok(call(api, "gizmo.begin", R"({"x":1,"y":1,"w":800,"h":600})")));
    CHECK(call(api, "camera.orbit", R"({"dx":10,"dy":5})").at("ok").asBool());
    CHECK(!api.renderLines(800, 600).empty());
}

TEST(api_assets_and_console) {
    TempDir d;
    EngineSession s;
    EditorApi api(s);
    CHECK(ok(call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})")));
    std::ofstream(d.path / "p/Assets/Textures/t.png") << "x";
    Json r = call(api, "project.scan");
    CHECK(ok(r));
    CHECK_EQ(r.at("summary").asString().find("جديد: 1") != std::string::npos, true);
    Json l = call(api, "assets.list", R"({"type":"Texture"})");
    CHECK_EQ(l.at("assets").size(), 1u);
    CHECK_EQ(l.at("assets")[0].at("path").asString(), std::string("Assets/Textures/t.png"));
    CHECK(call(api, "console").at("entries").size() > 0);
    CHECK(ok(call(api, "console.clear")));
    CHECK_EQ(call(api, "console").at("entries").size(), 0u);
}

TEST(session_recovered_scene_is_dirty) {
    TempDir d;
    std::string path = (d.path / "p").string();
    {
        EngineSession s;
        CHECK(s.createProject(path, "G").ok);
        CHECK(s.editor().createObject("Unsaved").ok);
        s.closeProject();
        std::ofstream(d.path / "p/Library/session.lock") << "999999999";
    }
    EngineSession s2;
    CHECK(s2.openProject(path).ok);
    CHECK(s2.dirty());  // المستعاد لم يُحفظ بعد
    CHECK(s2.save().ok);
    CHECK(!s2.dirty());
}

#include "hind/Component.h"
#include "hind/render/Builtin.h"
TEST(api_create_primitive_is_one_undo_step_with_mesh_renderer) {
    TempDir d; EngineSession s; EditorApi api(s);
    CHECK(ok(call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})")));
    size_t before = s.scene().objectCount();
    Json r = call(api, "create", R"({"name":"My Sphere","primitive":"sphere"})");
    CHECK(ok(r));
    CHECK_EQ(s.scene().objectCount(), before + 1);
    GameObject* g = s.scene().findByName("My Sphere");
    CHECK(g != nullptr);
    if (g) {
        auto* mr = g->getComponent<MeshRenderer>();
        CHECK(mr != nullptr);
        if (mr) { BuiltinMesh k; CHECK(isBuiltinMeshGuid(mr->mesh, &k)); CHECK(k == BuiltinMesh::Sphere); }
        CHECK_EQ(r.at("id").asString(), g->id().toString());
    }
    CHECK(ok(call(api, "undo")));
    CHECK_EQ(s.scene().objectCount(), before);       // خطوة تراجع واحدة تزيل الكائن بمكوّنه
    CHECK(ok(call(api, "redo")));
    CHECK(s.scene().findByName("My Sphere") != nullptr);
    CHECK(s.scene().findByName("My Sphere")->getComponent<MeshRenderer>() != nullptr);
}
TEST(api_create_primitive_rejects_unknown_kind) {
    TempDir d; EngineSession s; EditorApi api(s);
    CHECK(ok(call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})")));
    size_t before = s.scene().objectCount();
    Json r = call(api, "create", R"({"name":"X","primitive":"teapot"})");
    CHECK(!ok(r)); CHECK(!r.at("error").asString().empty());
    CHECK_EQ(s.scene().objectCount(), before);
}

// ---------------------------------------------------------------- Prefab عبر الواجهة
#include "hind/Prefab.h"
namespace {
struct PFx {
    TempDir d; EngineSession s; EditorApi api{s};
    PFx() { call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})"); registerBuiltinComponents(); }
    GameObject* tree() {   // Car > {Body, Seat}
        GameObject* r = s.scene().createObject("Car"); r->transform.position = {1, 0, 0};
        s.scene().createObject("Body", r)->addComponent<MeshRenderer>()->mesh = Guid::generate();
        s.scene().createObject("Seat", r);
        return r;
    }
    Json create(GameObject* g, const std::string& name = "") {
        Json a = Json::object(); a.set("id", Json(g->id().toString())); if (!name.empty()) a.set("name", Json(name));
        return call(api, "prefab.create", a.dump());
    }
};
}  // namespace
TEST(api_prefab_create_writes_asset_links_source_and_rejects_overwrite_and_bad_names) {
    PFx f; GameObject* car = f.tree();
    Json r = f.create(car, "Car"); CHECK(ok(r));
    CHECK(std::filesystem::exists(f.d.path / "p/Assets/Prefabs/Car.hprefab"));
    auto* rec = f.s.project()->assets().findByPath("Assets/Prefabs/Car.hprefab");
    CHECK(rec != nullptr); if (rec) { CHECK(rec->type == AssetType::Prefab); CHECK_EQ(r.at("guid").asString(), rec->guid.toString()); }
    auto* pi = car->getComponent<PrefabInstance>(); CHECK(pi != nullptr); if (pi && rec) CHECK(pi->source == rec->guid);
    CHECK(!ok(f.create(car, "Car")));                       // لا استبدال صامت
    for (const char* bad : {"../x", "a/b", ".hidden", "a\\b"}) CHECK(!ok(f.create(f.s.scene().createObject("T"), bad)));
    CHECK(!ok(call(f.api, "prefab.create", R"({"id":"00000000000000000000000000000001"})")));
}
TEST(api_prefab_instantiate_by_guid_and_path_with_undo) {
    PFx f; GameObject* car = f.tree(); Json c = f.create(car, "Car"); CHECK(ok(c));
    size_t n = f.s.scene().objectCount();
    Json a = Json::object(); a.set("asset", Json(c.at("guid").asString()));
    Json r = call(f.api, "prefab.instantiate", a.dump()); CHECK(ok(r));
    CHECK_EQ(f.s.scene().objectCount(), n + 3);
    GameObject* inst = f.s.scene().findById([&] { Guid g; Guid::parse(r.at("id").asString(), g); return g; }());
    CHECK(inst != nullptr); if (inst) { CHECK(inst != car); CHECK(inst->getComponent<PrefabInstance>() != nullptr); CHECK_EQ(inst->children().size(), 2u); }
    CHECK(ok(call(f.api, "undo"))); CHECK_EQ(f.s.scene().objectCount(), n);
    CHECK(ok(call(f.api, "redo"))); CHECK_EQ(f.s.scene().objectCount(), n + 3);
    CHECK(ok(call(f.api, "prefab.instantiate", R"({"asset":"Assets/Prefabs/Car.hprefab"})"))); CHECK_EQ(f.s.scene().objectCount(), n + 6);
    CHECK(!ok(call(f.api, "prefab.instantiate", R"({"asset":"Assets/Prefabs/Nope.hprefab"})")));
    CHECK(!ok(call(f.api, "prefab.instantiate", R"({"asset":"../../etc/passwd"})")));
    CHECK(!ok(call(f.api, "prefab.instantiate", R"({})")));
}
TEST(api_prefab_instantiate_corrupt_asset_fails_cleanly) {
    PFx f; { std::ofstream o(f.d.path / "p/Assets/Bad.hprefab"); o << "{not json"; }
    { std::ofstream o(f.d.path / "p/Assets/Empty.hprefab"); o << R"({"format":"hindprefab","version":1,"objects":[]})"; }
    size_t n = f.s.scene().objectCount();
    CHECK(!ok(call(f.api, "prefab.instantiate", R"({"asset":"Assets/Bad.hprefab"})")));
    CHECK(!ok(call(f.api, "prefab.instantiate", R"({"asset":"Assets/Empty.hprefab"})")));
    CHECK_EQ(f.s.scene().objectCount(), n);
}
TEST(api_prefab_instantiate_under_parent) {
    PFx f; GameObject* car = f.tree(); CHECK(ok(f.create(car, "Car")));
    GameObject* h = f.s.scene().createObject("Holder");
    Json a = Json::object(); a.set("asset", Json("Assets/Prefabs/Car.hprefab")); a.set("parent", Json(h->id().toString()));
    CHECK(ok(call(f.api, "prefab.instantiate", a.dump()))); CHECK_EQ(h->children().size(), 1u);
    a.set("parent", Json("zz")); CHECK(!ok(call(f.api, "prefab.instantiate", a.dump())));
}
TEST(api_prefab_unpack_removes_link_only) {
    PFx f; GameObject* car = f.tree(); CHECK(ok(f.create(car, "Car")));
    Json a = Json::object(); a.set("id", Json(car->id().toString()));
    CHECK(ok(call(f.api, "prefab.unpack", a.dump()))); CHECK(car->getComponent<PrefabInstance>() == nullptr); CHECK_EQ(car->children().size(), 2u);
    CHECK(!ok(call(f.api, "prefab.unpack", a.dump())));       // لم يعد نسخة
    CHECK(ok(call(f.api, "undo"))); CHECK(car->getComponent<PrefabInstance>() != nullptr);
}
TEST(api_prefab_apply_updates_asset_and_new_instances_see_it) {
    PFx f; GameObject* car = f.tree(); CHECK(ok(f.create(car, "Car")));
    car->children()[1]->transform.position = {9, 8, 7};                    // تعديل على Seat
    Json a = Json::object(); a.set("id", Json(car->id().toString()));
    CHECK(ok(call(f.api, "prefab.apply", a.dump())));
    Json r = call(f.api, "prefab.instantiate", R"({"asset":"Assets/Prefabs/Car.hprefab"})"); CHECK(ok(r));
    Guid g; Guid::parse(r.at("id").asString(), g); GameObject* inst = f.s.scene().findById(g);
    CHECK(inst != nullptr); if (inst) CHECK_NEAR(inst->children()[1]->transform.position.x, 9, 1e-6);
    GameObject* plain = f.s.scene().createObject("Plain"); Json b = Json::object(); b.set("id", Json(plain->id().toString()));
    CHECK(!ok(call(f.api, "prefab.apply", b.dump())));                      // ليس نسخة
    std::filesystem::remove(f.d.path / "p/Assets/Prefabs/Car.hprefab");
    CHECK(!ok(call(f.api, "prefab.apply", a.dump())));                      // الأصل حُذف: لا نعيد إنشاءه صامتاً
}
TEST(api_prefab_requires_project) {
    EngineSession s; EditorApi api(s);
    CHECK(!ok(call(api, "prefab.create", R"({"id":"00000000000000000000000000000001"})")));
    CHECK(!ok(call(api, "prefab.instantiate", R"({"asset":"x"})")));
}

// ---------------- المرحلة 7: الفيزياء عبر الـAPI
TEST(api_physics_raycast_hit_miss_and_invalid) {
    PFx f; GameObject* fl = f.s.scene().createObject("Floor"); fl->addComponent<BoxCollider>()->size = {10, 1, 10};
    Json r = call(f.api, "physics.raycast", R"({"origin":[0,5,0],"direction":[0,-1,0]})");
    CHECK(ok(r)); CHECK(r.at("hit").asBool());
    CHECK_EQ(r.at("id").asString(), fl->id().toString()); CHECK_NEAR(r.at("distance").asNumber(), 4.5, 1e-3);
    CHECK_NEAR(r.at("normal").items()[1].asNumber(), 1.0, 1e-3);
    Json m = call(f.api, "physics.raycast", R"({"origin":[0,5,0],"direction":[0,1,0]})");
    CHECK(ok(m)); CHECK(!m.at("hit").asBool());
    Json far = call(f.api, "physics.raycast", R"({"origin":[0,5,0],"direction":[0,-1,0],"maxDistance":2})");
    CHECK(ok(far)); CHECK(!far.at("hit").asBool());
    CHECK(!ok(call(f.api, "physics.raycast", R"({"origin":[0,5],"direction":[0,-1,0]})")));
    CHECK(!ok(call(f.api, "physics.raycast", R"({"origin":[0,5,0],"direction":[0,0,0]})")));
    CHECK(!ok(call(f.api, "physics.raycast", R"({})")));
}
TEST(api_physics_simulate_returns_states_and_leaves_scene_untouched) {
    PFx f; GameObject* fl = f.s.scene().createObject("Floor"); fl->transform.position = {0, 0, 0}; fl->addComponent<BoxCollider>()->size = {20, 1, 20};
    GameObject* b = f.s.scene().createObject("Ball"); b->transform.position = {0, 5, 0};
    b->addComponent<SphereCollider>(); b->addComponent<Rigidbody>();
    Json r = call(f.api, "physics.simulate", R"({"seconds":4})");
    CHECK(ok(r)); CHECK(r.at("steps").asInt() > 100);
    bool found = false;
    for (auto& o : r.at("bodies").items()) if (o.at("id").asString() == b->id().toString()) {
        found = true; CHECK_NEAR(o.at("position").items()[1].asNumber(), 1.0, 0.03);   // استقرت فوق الأرض
    }
    CHECK(found);
    CHECK_EQ(b->transform.position.y, 5.0f);   // المشهد لم يتغير
    CHECK(!ok(call(f.api, "physics.simulate", R"({"seconds":0})")));
    CHECK(!ok(call(f.api, "physics.simulate", R"({"seconds":1000})")));
    CHECK(!ok(call(f.api, "physics.simulate", R"({"seconds":1,"dt":0})")));
    CHECK(!ok(call(f.api, "physics.simulate", R"({"seconds":1,"dt":5})")));
    CHECK(!ok(call(f.api, "physics.simulate", R"({})")));
}
TEST(api_physics_simulate_reports_trigger_events) {
    PFx f; GameObject* z = f.s.scene().createObject("Zone"); z->transform.position = {0, 3, 0};
    auto* t = z->addComponent<BoxCollider>(); t->size = {4, 2, 4}; t->isTrigger = true;
    GameObject* b = f.s.scene().createObject("Ball"); b->transform.position = {0, 8, 0};
    b->addComponent<SphereCollider>(); b->addComponent<Rigidbody>();
    Json r = call(f.api, "physics.simulate", R"({"seconds":2})");
    CHECK(ok(r)); int enter = 0, exitc = 0;
    for (auto& e : r.at("events").items()) { if (e.at("kind").asString() == "enter") ++enter; if (e.at("kind").asString() == "exit") ++exitc; }
    CHECK_EQ(enter, 1); CHECK_EQ(exitc, 1);
}

// ---------------- المرحلة 8: الأنيميشن عبر الـAPI
TEST(api_animation_create_clip_sample_and_reject_bad) {
    PFx f;
    Json r = call(f.api, "animation.createClip", R"({"name":"Slide","loop":true,"tracks":[{"path":"","property":"position.x","keys":[[0,0],[2,10]]}]})");
    CHECK(ok(r)); CHECK_EQ(r.at("path").asString(), std::string("Assets/Animations/Slide.hanim"));
    Json s = call(f.api, "animation.sample", R"({"clip":"Assets/Animations/Slide.hanim","time":1})");
    CHECK(ok(s)); CHECK_EQ(s.at("values").size(), 1u); CHECK_NEAR(s.at("values")[0].at("value").asNumber(), 5, 1e-4);
    CHECK_EQ(s.at("values")[0].at("property").asString(), std::string("position.x"));
    Json s3 = call(f.api, "animation.sample", std::string(R"({"clip":")") + r.at("guid").asString() + R"(","time":3})");
    CHECK(ok(s3)); CHECK_NEAR(s3.at("values")[0].at("value").asNumber(), 10.0 * 0.5, 1e-4);   // loop: 3 mod 2 = 1 → 5
    CHECK(!ok(call(f.api, "animation.createClip", R"({"name":"Slide","tracks":[{"path":"","property":"position.x","keys":[[0,0]]}]})")));        // لا استبدال
    CHECK(!ok(call(f.api, "animation.createClip", R"({"name":"../Evil","tracks":[{"path":"","property":"position.x","keys":[[0,0]]}]})")));
    CHECK(!ok(call(f.api, "animation.createClip", R"({"name":"Bad","tracks":[{"path":"","property":"nope","keys":[[0,0]]}]})")));
    CHECK(!ok(call(f.api, "animation.createClip", R"({"tracks":[]})")));
    CHECK(!ok(call(f.api, "animation.sample", R"({"clip":"Assets/Animations/Nope.hanim","time":1})")));
    CHECK(!ok(call(f.api, "animation.sample", R"({"clip":"Assets/Animations/Slide.hanim","time":"x"})")));
}
TEST(api_animation_create_controller_validates) {
    PFx f;
    Json r = call(f.api, "animation.createController", R"({"name":"Hero","defaultState":"Idle","parameters":[{"name":"go","type":"bool","default":0}],
        "states":[{"name":"Idle","clipName":"idle"},{"name":"Run","clipName":"run"}],
        "transitions":[{"from":"Idle","to":"Run","duration":0.2,"conditions":[{"param":"go","op":"true","value":0}]}]})");
    CHECK(ok(r)); CHECK_EQ(r.at("path").asString(), std::string("Assets/Animations/Hero.hctrl"));
    CHECK(!ok(call(f.api, "animation.createController", R"({"name":"Hero","defaultState":"Idle","states":[{"name":"Idle"}]})")));   // موجود
    CHECK(!ok(call(f.api, "animation.createController", R"({"name":"Bad","defaultState":"Nope","states":[{"name":"Idle"}]})")));
    CHECK(!ok(call(f.api, "animation.createController", R"({"name":"Bad2","defaultState":"Idle","states":[{"name":"Idle"}],
        "transitions":[{"from":"Idle","to":"Idle","conditions":[{"param":"zzz","op":"true"}]}]})")));
}

// ---------------- المرحلة 12: Play عبر الـAPI
TEST(api_play_start_step_snapshot_stop_leaves_editor_scene_untouched) {
    PFx f; GameObject* fl = f.s.scene().createObject("Floor"); fl->transform.position = {0, -0.5f, 0}; fl->addComponent<BoxCollider>()->size = {20, 1, 20};
    GameObject* b = f.s.scene().createObject("Ball"); b->transform.position = {0, 5, 0}; b->addComponent<BoxCollider>(); b->addComponent<Rigidbody>();
    CHECK(!ok(call(f.api, "play.step", R"({"dt":0.016})")));                         // لا جلسة
    Json st = call(f.api, "play.status", "{}"); CHECK(ok(st)); CHECK_EQ(st.at("state").asString(), std::string("stopped"));
    CHECK(ok(call(f.api, "play.start", "{}"))); CHECK(!ok(call(f.api, "play.start", "{}")));   // بدء مزدوج
    for (int i = 0; i < 30; ++i) CHECK(ok(call(f.api, "play.step", R"({"dt":0.0166667})")));
    Json snap = call(f.api, "play.snapshot", "{}"); CHECK(ok(snap)); bool found = false;
    for (auto& o : snap.at("objects").items()) if (o.at("name").asString() == "Ball") { found = true; CHECK(o.at("position").items()[1].asNumber() < 5.0); }
    CHECK(found); CHECK_EQ(b->transform.position.y, 5.0f);
    CHECK(ok(call(f.api, "play.pause", R"({"paused":true})"))); CHECK(!ok(call(f.api, "play.step", R"({"dt":0.016})")));
    CHECK_EQ(call(f.api, "play.status", "{}").at("state").asString(), std::string("paused"));
    CHECK(ok(call(f.api, "play.stop", "{}"))); CHECK_EQ(call(f.api, "play.status", "{}").at("state").asString(), std::string("stopped"));
    CHECK(!ok(call(f.api, "play.snapshot", "{}"))); CHECK_EQ(b->transform.position.y, 5.0f);
    CHECK(!ok(call(f.api, "play.step", R"({"dt":-1})")));
}

// ---------------- المراحل 13–15: قوالب وتصدير وProfiler عبر الـAPI
TEST(api_template_list_and_export_game_never_claims_apk) {
    PFx f; Json t = call(f.api, "template.list", "{}"); CHECK(ok(t)); CHECK(t.at("templates").size() >= 3u);
    Json r = call(f.api, "export.game", R"({"name":"v1","package":"com.hind.test"})");
    if (f.s.project()) { CHECK(ok(r)); CHECK_EQ(r.at("apkBuilt").asBool(true), false); CHECK(r.at("notes").size() >= 1u); }
    else CHECK(!ok(r));
    CHECK(!ok(call(f.api, "export.game", R"({"name":"../x","package":"com.hind.test"})")));
    CHECK(!ok(call(f.api, "export.game", R"({"name":"a/b","package":"com.hind.test"})")));
    CHECK(!ok(call(f.api, "export.game", R"({"name":"v2","package":"bad"})")));
}

TEST(api_play_scene_is_rendered_and_moves_while_editor_scene_stays) {
    PFx f; GameObject* fl = f.s.scene().createObject("Floor"); fl->transform.position = {0, -0.5f, 0}; fl->addComponent<BoxCollider>()->size = {20, 1, 20};
    GameObject* b = f.s.scene().createObject("Ball"); b->transform.position = {0, 5, 0}; b->addComponent<BoxCollider>(); b->addComponent<Rigidbody>();
    CHECK(f.api.playScene() == nullptr);
    std::vector<float> before = f.api.renderLines(800, 600);
    CHECK(ok(call(f.api, "play.start", "{}"))); CHECK(f.api.playScene() != nullptr);
    std::vector<float> a = f.api.renderLines(800, 600); CHECK(!a.empty());
    for (int i = 0; i < 30; ++i) call(f.api, "play.step", R"({"dt":0.0166667})");
    std::vector<float> c = f.api.renderLines(800, 600); CHECK(a != c);              // الكرة تحركت فتغيّر الرسم
    call(f.api, "play.stop", "{}"); CHECK(f.api.playScene() == nullptr);
    CHECK(f.api.renderLines(800, 600) == before); CHECK_EQ(b->transform.position.y, 5.0f);
}
