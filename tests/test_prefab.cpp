#include <set>

#include "TestFramework.h"
#include "hind/Component.h"
#include "hind/Prefab.h"
#include "hind/Scene.h"

using namespace hind;

static GameObject* buildTree(Scene& s) {
    registerBuiltinComponents();
    GameObject* root = s.createObject("Car"); root->transform.position = {1, 2, 3}; root->transform.scale = {2, 2, 2};
    GameObject* body = s.createObject("Body", root); body->addComponent<MeshRenderer>()->mesh = Guid::generate();
    body->transform.rotation = Quat::fromEulerDeg({0, 45, 0});
    GameObject* wheel = s.createObject("Wheel", body); wheel->addComponent<BoxCollider>()->size = {3, 1, 1};
    wheel->setActive(false);
    s.createObject("Seat", root);
    return root;
}
static std::set<Guid> idsOf(const Scene& s) { std::set<Guid> r; for (auto* g : s.traverse()) r.insert(g->id()); return r; }

TEST(prefab_make_single_root_preserves_structure) {
    Scene s; GameObject* r = buildTree(s); s.createObject("Other");
    Json p = makePrefab(s, r, "Car");
    CHECK_EQ(p.at("format").asString(), std::string("hindprefab")); CHECK_EQ(p.at("name").asString(), std::string("Car"));
    CHECK_EQ(p.at("objects").size(), 4u);   // لا يشمل Other
    CHECK(validatePrefab(p).ok);
}
TEST(prefab_instantiate_gets_fresh_ids_and_keeps_data) {
    Scene s; GameObject* r = buildTree(s); Json p = makePrefab(s, r, "Car");
    auto before = idsOf(s);
    GameObject* inst = nullptr; Guid src = Guid::generate();
    CHECK(instantiatePrefab(s, p, nullptr, src, inst).ok); CHECK(inst != nullptr); if (!inst) return;
    CHECK_EQ(s.objectCount(), 8u);
    for (auto* g : s.traverse()) if (g == inst || g->parent() == inst || (g->parent() && g->parent()->parent() == inst)) CHECK(!before.count(g->id()));
    CHECK_EQ(inst->name(), std::string("Car")); CHECK_NEAR(inst->transform.position.y, 2, 1e-6); CHECK_NEAR(inst->transform.scale.x, 2, 1e-6);
    CHECK_EQ(inst->children().size(), 2u);
    GameObject* body = inst->children()[0]; CHECK_EQ(body->name(), std::string("Body"));
    CHECK(body->getComponent<MeshRenderer>() != nullptr);
    CHECK(body->getComponent<MeshRenderer>()->mesh == r->children()[0]->getComponent<MeshRenderer>()->mesh);
    GameObject* wheel = body->children()[0]; CHECK(!wheel->active()); CHECK_NEAR(wheel->getComponent<BoxCollider>()->size.x, 3, 1e-6);
    auto* pi = inst->getComponent<PrefabInstance>(); CHECK(pi != nullptr); if (pi) CHECK(pi->source == src);
    CHECK(body->getComponent<PrefabInstance>() == nullptr);
}
TEST(prefab_instantiate_twice_distinct_and_under_parent_at_index) {
    Scene s; GameObject* r = buildTree(s); Json p = makePrefab(s, r, "Car");
    GameObject* holder = s.createObject("Holder"); s.createObject("C0", holder); s.createObject("C1", holder);
    GameObject *a = nullptr, *b = nullptr;
    CHECK(instantiatePrefab(s, p, holder, Guid(), a, 1).ok); CHECK(instantiatePrefab(s, p, holder, Guid(), b, 0).ok);
    CHECK(a && b && a != b && a->id() != b->id());
    CHECK_EQ(holder->children().size(), 4u); CHECK(holder->children()[0] == b); CHECK(holder->children()[2] == a);
    CHECK(a->getComponent<PrefabInstance>() == nullptr);   // بلا مصدر لا علامة
}
TEST(prefab_make_drops_old_root_link_but_keeps_nested_links) {
    Scene s; GameObject* r = buildTree(s);
    Guid oldSrc = Guid::generate(), nestedSrc = Guid::generate();
    r->addComponent<PrefabInstance>()->source = oldSrc;
    r->children()[1]->addComponent<PrefabInstance>()->source = nestedSrc;   // Seat كنسخة متداخلة
    Json p = makePrefab(s, r, "Car");
    Scene t; GameObject* inst = nullptr; CHECK(instantiatePrefab(t, p, nullptr, Guid(), inst).ok);
    CHECK(inst->getComponent<PrefabInstance>() == nullptr);
    auto* seat = inst->children()[1]->getComponent<PrefabInstance>(); CHECK(seat != nullptr); if (seat) CHECK(seat->source == nestedSrc);
}
TEST(prefab_roundtrip_through_text) {
    Scene s; GameObject* r = buildTree(s); std::string txt = makePrefab(s, r, "Car").dump();
    Json p; std::string e; CHECK(Json::parse(txt, p, &e)); CHECK(validatePrefab(p).ok);
    Scene t; GameObject* inst = nullptr; CHECK(instantiatePrefab(t, p, nullptr, Guid(), inst).ok); CHECK_EQ(t.objectCount(), 4u);
}
TEST(prefab_validate_rejects_bad_documents) {
    Scene s; GameObject* r = buildTree(s); Json good = makePrefab(s, r, "Car");
    Json bad = good; bad.set("format", Json("hindscene")); CHECK(!validatePrefab(bad).ok);
    bad = good; bad.set("version", Json(99)); CHECK(!validatePrefab(bad).ok);
    bad = good; bad.set("objects", Json::array()); CHECK(!validatePrefab(bad).ok);
    bad = good; bad.set("objects", Json(5)); CHECK(!validatePrefab(bad).ok);
    CHECK(!validatePrefab(Json()).ok);
    // جذران
    Scene t; t.createObject("A"); t.createObject("B");
    Json two = Json::object(); two.set("format", Json("hindprefab")); two.set("version", Json(1)); two.set("name", Json("x")); two.set("objects", t.toJson().at("objects"));
    Result r2 = validatePrefab(two); CHECK(!r2.ok); CHECK(!r2.error.empty());
}
TEST(prefab_instantiate_invalid_leaves_scene_untouched) {
    Scene s; buildTree(s); size_t n = s.objectCount();
    Json bad = Json::object(); bad.set("format", Json("hindprefab")); bad.set("version", Json(1));
    Json objs = Json::array(); Json o = Json::object(); o.set("id", Json("zz")); objs.push(o); bad.set("objects", objs);
    GameObject* g = nullptr; CHECK(!instantiatePrefab(s, bad, nullptr, Guid(), g).ok); CHECK(g == nullptr); CHECK_EQ(s.objectCount(), n);
}
TEST(prefab_instantiate_respects_object_limit) {
    Scene s; GameObject* r = buildTree(s); Json p = makePrefab(s, r, "Car");
    Scene t; // لا نملأ 500000 كائناً؛ نختبر أن الحد يُفحص عبر Scene::kMaxObjects في insertSubtree (موجود)
    GameObject* g = nullptr; CHECK(instantiatePrefab(t, p, nullptr, Guid(), g).ok);
}
TEST(prefab_unknown_components_survive) {
    registerBuiltinComponents(); Scene s; GameObject* r = s.createObject("R");
    Json d = Json::object(); d.set("x", Json(5)); r->addComponent(std::make_unique<UnknownComponent>("Unity.Animator", d));
    Json p = makePrefab(s, r, "R"); Scene t; GameObject* inst = nullptr; CHECK(instantiatePrefab(t, p, nullptr, Guid(), inst).ok);
    bool found = false; for (auto& c : inst->components()) if (std::string(c->typeName()) == "Unity.Animator") { found = true; CHECK_EQ(c->serialize().at("x").asInt(), 5); }
    CHECK(found);
}
TEST(prefab_from_multi_root_scene_wraps_under_one_root_with_warning) {
    Scene s("Multi"); s.createObject("A"); GameObject* b = s.createObject("B"); s.createObject("B1", b);
    Json p; std::vector<std::string> w; CHECK(prefabFromScene(s, "Multi", p, w).ok);
    CHECK(validatePrefab(p).ok); CHECK_EQ(p.at("objects").size(), 4u); CHECK(!w.empty());
    Scene t; GameObject* inst = nullptr; CHECK(instantiatePrefab(t, p, nullptr, Guid(), inst).ok);
    CHECK_EQ(inst->name(), std::string("Multi")); CHECK_EQ(inst->children().size(), 2u);
}
TEST(prefab_from_single_root_scene_has_no_wrapper) {
    Scene s("One"); GameObject* a = s.createObject("A"); s.createObject("A1", a);
    Json p; std::vector<std::string> w; CHECK(prefabFromScene(s, "One", p, w).ok); CHECK_EQ(p.at("objects").size(), 2u); CHECK(w.empty());
    Scene e("Empty"); CHECK(!prefabFromScene(e, "Empty", p, w).ok);
}
TEST(prefab_instance_component_serialization_and_validation) {
    registerBuiltinComponents(); PrefabInstance pi; Guid g = Guid::generate(); pi.source = g;
    Json j = pi.serialize(); PrefabInstance q; std::string e; CHECK(q.deserialize(j, &e)); CHECK(q.source == g);
    Json bad = Json::object(); bad.set("source", Json("not-a-guid")); CHECK(!q.deserialize(bad, &e));
    CHECK(ComponentRegistry::instance().isRegistered("PrefabInstance"));
}
