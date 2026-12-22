#include "TestFramework.h"
#include "hind/Scene.h"

using namespace hind;

TEST(scene_hierarchy_basic) {
    Scene s;
    auto* a = s.createObject("A");
    auto* b = s.createObject("B", a);
    auto* c = s.createObject("C", b);
    CHECK_EQ(s.objectCount(), 3u);
    CHECK_EQ(s.roots().size(), 1u);
    CHECK(c->parent() == b);
    CHECK(s.findByName("C") == c);
    CHECK(s.findById(b->id()) == b);
    auto order = s.traverse();
    CHECK(order[0] == a && order[1] == b && order[2] == c);
}

TEST(scene_destroy_subtree) {
    Scene s;
    auto* a = s.createObject("A");
    auto* b = s.createObject("B", a);
    s.createObject("C", b);
    s.createObject("Other");
    Guid bid = b->id();
    CHECK(s.destroyObject(b));
    CHECK_EQ(s.objectCount(), 2u);
    CHECK(s.findById(bid) == nullptr);
    CHECK(a->children().empty());
    CHECK(!s.destroyObject(nullptr));
}

TEST(scene_reparent_rejects_cycles) {
    Scene s;
    auto* a = s.createObject("A");
    auto* b = s.createObject("B", a);
    auto* c = s.createObject("C", b);
    CHECK(!s.setParent(a, c));
    CHECK(!s.setParent(a, a));
    CHECK(a->parent() == nullptr);
    CHECK(s.setParent(c, nullptr));
    CHECK_EQ(s.roots().size(), 2u);
}

TEST(scene_reparent_keeps_world_position) {
    Scene s;
    auto* p = s.createObject("P");
    p->transform.position = {10, 0, 0};
    p->transform.rotation = Quat::fromEulerDeg({0, 90, 0});
    p->transform.scale = {2, 2, 2};
    auto* c = s.createObject("C");
    c->transform.position = {1, 2, 3};
    Vec3 before = c->worldMatrix().transformPoint({0, 0, 0});
    CHECK(s.setParent(c, p, true));
    Vec3 after = c->worldMatrix().transformPoint({0, 0, 0});
    CHECK_NEAR(before.x, after.x, 1e-4); CHECK_NEAR(before.y, after.y, 1e-4); CHECK_NEAR(before.z, after.z, 1e-4);
}

TEST(scene_world_matrix_chain) {
    Scene s;
    auto* p = s.createObject("P");
    p->transform.position = {5, 0, 0};
    auto* c = s.createObject("C", p);
    c->transform.position = {0, 3, 0};
    Vec3 w = c->worldMatrix().transformPoint({0, 0, 0});
    CHECK_NEAR(w.x, 5, 1e-5); CHECK_NEAR(w.y, 3, 1e-5);
}

TEST(scene_active_in_hierarchy) {
    Scene s;
    auto* p = s.createObject("P");
    auto* c = s.createObject("C", p);
    p->setActive(false);
    CHECK(c->active() && !c->activeInHierarchy());
}

TEST(scene_duplicate_deep_with_new_ids) {
    Scene s;
    auto* a = s.createObject("A");
    auto* cam = a->addComponent<Camera>();
    cam->fovDeg = 75;
    s.createObject("Child", a);
    auto* d = s.duplicate(a);
    CHECK(d != nullptr);
    CHECK_EQ(s.objectCount(), 4u);
    CHECK(d->id() != a->id());
    CHECK_EQ(d->name(), std::string("A (Copy)"));
    CHECK_EQ(d->children().size(), 1u);
    CHECK_NEAR(d->getComponent<Camera>()->fovDeg, 75, 1e-6);
    CHECK(d->getComponent<Camera>() != cam);
    CHECK(d->getComponent<Camera>()->owner() == d);
}

TEST(scene_json_roundtrip) {
    Scene s("Level1");
    auto* a = s.createObject("Player");
    a->transform.position = {1.5f, 2.25f, -3};
    a->transform.rotation = Quat::fromEulerDeg({10, 20, 30});
    auto* l = a->addComponent<Light>();
    l->kind = Light::Kind::Spot; l->intensity = 2.5f; l->color = {1, 0.5f, 0.25f};
    auto* rb = a->addComponent<Rigidbody>();
    rb->mass = 80;
    a->addComponent<BoxCollider>()->size = {1, 2, 1};
    auto* mr = a->addComponent<MeshRenderer>();
    mr->mesh = Guid::generate();
    auto* child = s.createObject("Gun", a);
    child->setActive(false);

    Scene t;
    Result r = t.fromJson(s.toJson());
    CHECK(r.ok);
    CHECK_EQ(t.name(), std::string("Level1"));
    CHECK_EQ(t.objectCount(), 2u);
    auto* p = t.findByName("Player");
    CHECK(p != nullptr);
    CHECK(p->id() == a->id());
    CHECK_NEAR(p->transform.position.y, 2.25, 1e-6);
    CHECK_EQ(p->getComponent<Light>()->kind == Light::Kind::Spot, true);
    CHECK_NEAR(p->getComponent<Rigidbody>()->mass, 80, 1e-6);
    CHECK(p->getComponent<MeshRenderer>()->mesh == mr->mesh);
    auto* g = t.findByName("Gun");
    CHECK(g && g->parent() == p && !g->active());
    CHECK_EQ(s.toJson().dump(), t.toJson().dump());  // ثبات التسلسل
}

TEST(scene_unknown_components_preserved) {
    Json doc;
    std::string err;
    std::string id = Guid::generate().toString();
    std::string txt = R"({"format":"hindscene","version":1,"name":"X","objects":[{"id":")" + id +
                      R"(","name":"O","active":true,"parent":"","transform":{"position":[0,0,0],"rotation":[0,0,0,1],"scale":[1,1,1]},)"
                      R"("components":[{"type":"FutureThing","data":{"k":[1,2,3]}}]}]})";
    CHECK(Json::parse(txt, doc, &err));
    Scene s;
    CHECK(s.fromJson(doc).ok);
    Json out = s.toJson();
    CHECK_EQ(out.at("objects")[0].at("components")[0].at("type").asString(), std::string("FutureThing"));
    CHECK_EQ(out.at("objects")[0].at("components")[0].at("data").dump(), std::string(R"({"k":[1,2,3]})"));
}

static std::string sceneWith(const std::string& objects, int version = 1) {
    return R"({"format":"hindscene","version":)" + std::to_string(version) + R"(,"name":"X","objects":[)" + objects + "]}";
}
static std::string obj(const std::string& id, const std::string& parent, const std::string& extra = "") {
    return R"({"id":")" + id + R"(","name":"n","active":true,"parent":")" + parent +
           R"(","transform":{"position":[0,0,0],"rotation":[0,0,0,1],"scale":[1,1,1]})" + extra + "}";
}

TEST(scene_rejects_invalid_documents) {
    std::string a = Guid::generate().toString(), b = Guid::generate().toString();
    struct Case { std::string txt; const char* why; };
    std::vector<Case> cases = {
        {sceneWith(obj(a, "") + "," + obj(a, "")), "duplicate id"},
        {sceneWith(obj(a, b)), "missing parent"},
        {sceneWith(obj(a, b) + "," + obj(b, a)), "cycle"},
        {sceneWith(obj("zz", "")), "bad id"},
        {sceneWith(obj(a, ""), 99), "future version"},
        {sceneWith(obj(a, "", R"(,"components":[{"type":"Camera","data":{"fov":500}}])")), "fov out of range"},
        {sceneWith(obj(a, "", R"(,"components":[{"type":"BoxCollider","data":{"size":[-1,1,1]}}])")), "negative size"},
        {R"({"format":"other"})", "wrong format"},
    };
    for (auto& c : cases) {
        Json doc;
        CHECK(Json::parse(c.txt, doc));
        Scene s;
        s.createObject("keep");
        Result r = s.fromJson(doc);
        if (r.ok) std::printf("    accepted invalid scene: %s\n", c.why);
        CHECK(!r.ok);
        CHECK(!r.error.empty());
        CHECK_EQ(s.objectCount(), 1u);  // لم يتغير المشهد الأصلي
    }
}
