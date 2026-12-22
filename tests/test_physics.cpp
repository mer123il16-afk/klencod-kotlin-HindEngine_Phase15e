#include <cmath>

#include "TestFramework.h"
#include "hind/Component.h"
#include "hind/Physics.h"
#include "hind/Scene.h"

using namespace hind;

namespace {
Json PJ(const char* t) { Json j; Json::parse(t, j); return j; }
GameObject* addFloor(Scene& s, float y = 0, Vec3 size = {40, 1, 40}) {
    GameObject* g = s.createObject("Floor"); g->transform.position = {0, y, 0};
    g->addComponent<BoxCollider>()->size = size; return g;
}
GameObject* addSphere(Scene& s, Vec3 pos, float r = 0.5f, float mass = 1) {
    GameObject* g = s.createObject("Ball"); g->transform.position = pos;
    g->addComponent<SphereCollider>()->radius = r; g->addComponent<Rigidbody>()->mass = mass; return g;
}
GameObject* addBox(Scene& s, Vec3 pos, Vec3 size = {1, 1, 1}) {
    GameObject* g = s.createObject("Crate"); g->transform.position = pos;
    g->addComponent<BoxCollider>()->size = size; g->addComponent<Rigidbody>(); return g;
}
void run(PhysicsWorld& w, float seconds, float dt = 1.0f / 60) { for (float t = 0; t < seconds - 1e-6f; t += dt) CHECK(w.step(dt)); }
}  // namespace

TEST(phys_sphere_collider_serialization_and_validation) {
    registerBuiltinComponents();
    SphereCollider c; c.center = {1, 2, 3}; c.radius = 2.5f; c.isTrigger = true;
    SphereCollider d; std::string err;
    CHECK(d.deserialize(c.serialize(), &err));
    CHECK_EQ(d.radius, 2.5f); CHECK(d.isTrigger); CHECK(d.center == Vec3(1, 2, 3));
    CHECK(!d.deserialize(PJ(R"({"radius":0})"), &err));
    CHECK(!d.deserialize(PJ(R"({"radius":-1})"), &err));
    CHECK_EQ(d.radius, 2.5f);   // فشل التحليل لا يغيّر الحالة
}
TEST(phys_capsule_collider_serialization_and_validation) {
    registerBuiltinComponents();
    CapsuleCollider c; c.radius = 0.4f; c.height = 2.0f; CapsuleCollider d; std::string err;
    CHECK(d.deserialize(c.serialize(), &err)); CHECK_EQ(d.radius, 0.4f); CHECK_EQ(d.height, 2.0f);
    CHECK(!d.deserialize(PJ(R"({"radius":0.5,"height":0.5})"), &err));  // الارتفاع < 2*radius
    Scene s; GameObject* g = s.createObject("C"); g->addComponent<CapsuleCollider>();
    CHECK(ComponentRegistry::instance().create("SphereCollider") != nullptr);
    CHECK(ComponentRegistry::instance().create("CapsuleCollider") != nullptr);
}
TEST(phys_free_fall_matches_gravity) {
    Scene s; GameObject* b = addSphere(s, {0, 100, 0}); PhysicsWorld w; w.build(s);
    run(w, 1.0f); w.writeBack();
    CHECK_NEAR(b->transform.position.y, 100 - 0.5f * 9.81f, 0.12f);
}
TEST(phys_no_gravity_and_kinematic_do_not_fall) {
    Scene s; GameObject* a = addSphere(s, {0, 10, 0}); a->getComponent<Rigidbody>()->useGravity = false;
    GameObject* k = addSphere(s, {3, 10, 0}); k->getComponent<Rigidbody>()->isKinematic = true;
    PhysicsWorld w; w.build(s); run(w, 1.0f); w.writeBack();
    CHECK_EQ(a->transform.position.y, 10.0f); CHECK_EQ(k->transform.position.y, 10.0f);
}
TEST(phys_initial_velocity_moves_body) {
    Scene s; GameObject* a = addSphere(s, {0, 10, 0}); a->getComponent<Rigidbody>()->useGravity = false;
    PhysicsWorld w; w.build(s); w.setVelocity(a->id(), {2, 0, 0}); run(w, 1.0f); w.writeBack();
    CHECK_NEAR(a->transform.position.x, 2.0f, 0.02f);
}
TEST(phys_sphere_rests_on_floor) {
    Scene s; addFloor(s); GameObject* b = addSphere(s, {0, 3, 0}); PhysicsWorld w; w.build(s);
    run(w, 4.0f); w.writeBack();
    CHECK_NEAR(b->transform.position.y, 1.0f, 0.02f);   // سطح الأرض 0.5 + نصف القطر 0.5
    CHECK(std::fabs(w.velocityOf(b->id()).y) < 0.2f);
}
TEST(phys_box_rests_on_floor) {
    Scene s; addFloor(s); GameObject* b = addBox(s, {0, 4, 0}); PhysicsWorld w; w.build(s);
    run(w, 4.0f); w.writeBack();
    CHECK_NEAR(b->transform.position.y, 1.0f, 0.02f);
}
TEST(phys_capsule_stands_on_floor) {
    Scene s; addFloor(s); GameObject* g = s.createObject("Cap"); g->transform.position = {0, 4, 0};
    auto* c = g->addComponent<CapsuleCollider>(); c->radius = 0.5f; c->height = 2.0f; g->addComponent<Rigidbody>();
    PhysicsWorld w; w.build(s); run(w, 4.0f); w.writeBack();
    CHECK_NEAR(g->transform.position.y, 1.5f, 0.03f);   // 0.5 + height/2
}
TEST(phys_stack_of_boxes_stays_stacked) {
    Scene s; addFloor(s); GameObject* a = addBox(s, {0, 1.0f, 0}); GameObject* b = addBox(s, {0, 2.2f, 0});
    PhysicsWorld w; w.build(s); run(w, 4.0f); w.writeBack();
    CHECK_NEAR(a->transform.position.y, 1.0f, 0.05f); CHECK_NEAR(b->transform.position.y, 2.0f, 0.06f);
    CHECK_NEAR(b->transform.position.x, 0.0f, 0.05f);
}
TEST(phys_restitution_bounces) {
    Scene s; addFloor(s); GameObject* b = addSphere(s, {0, 6, 0});
    PhysicsSettings st; st.restitution = 0.5f; PhysicsWorld w(st); w.build(s);
    float impact = 0, rebound = 0; bool hit = false;
    for (int i = 0; i < 600 && !rebound; ++i) {
        float before = w.velocityOf(b->id()).y; w.step(1.0f / 60); float after = w.velocityOf(b->id()).y;
        if (!hit && before < -5 && after > before + 1) { hit = true; impact = -before; rebound = after; }
    }
    CHECK(hit); CHECK_NEAR(rebound, 0.5f * impact, 0.12f * impact);
}
TEST(phys_zero_restitution_does_not_bounce) {
    Scene s; addFloor(s); GameObject* b = addSphere(s, {0, 6, 0}); PhysicsWorld w; w.build(s);
    float maxUp = 0; for (int i = 0; i < 300; ++i) { w.step(1.0f / 60); maxUp = std::max(maxUp, w.velocityOf(b->id()).y); }
    CHECK(maxUp < 0.5f);
}
TEST(phys_equal_mass_head_on_exchanges_velocity) {
    Scene s; GameObject* a = addSphere(s, {-2, 10, 0}); GameObject* b = addSphere(s, {2, 10, 0});
    a->getComponent<Rigidbody>()->useGravity = false; b->getComponent<Rigidbody>()->useGravity = false;
    PhysicsSettings st; st.restitution = 1.0f; PhysicsWorld w(st); w.build(s);
    w.setVelocity(a->id(), {5, 0, 0}); w.setVelocity(b->id(), {-5, 0, 0}); run(w, 1.0f);
    CHECK_NEAR(w.velocityOf(a->id()).x, -5.0f, 0.3f); CHECK_NEAR(w.velocityOf(b->id()).x, 5.0f, 0.3f);
}
TEST(phys_momentum_conserved_with_unequal_masses) {
    Scene s; GameObject* a = addSphere(s, {-2, 10, 0}, 0.5f, 4); GameObject* b = addSphere(s, {2, 10, 0}, 0.5f, 1);
    a->getComponent<Rigidbody>()->useGravity = false; b->getComponent<Rigidbody>()->useGravity = false;
    PhysicsWorld w; w.build(s); w.setVelocity(a->id(), {5, 0, 0}); run(w, 1.5f);
    float p = 4 * w.velocityOf(a->id()).x + 1 * w.velocityOf(b->id()).x;
    CHECK_NEAR(p, 20.0f, 0.2f);
    CHECK_NEAR(w.velocityOf(a->id()).x, 4.0f, 0.1f); CHECK_NEAR(w.velocityOf(b->id()).x, 4.0f, 0.1f);   // اصطدام غير مرن تماماً (ارتداد 0)
}
TEST(phys_heavy_body_barely_pushed_by_light_one) {
    Scene s; GameObject* h = addSphere(s, {0, 10, 0}, 0.5f, 1000); GameObject* l = addSphere(s, {2, 10, 0}, 0.5f, 1);
    h->getComponent<Rigidbody>()->useGravity = false; l->getComponent<Rigidbody>()->useGravity = false;
    PhysicsWorld w; w.build(s); w.setVelocity(l->id(), {-5, 0, 0}); run(w, 1.0f);
    CHECK(std::fabs(w.velocityOf(h->id()).x) < 0.05f);
}
TEST(phys_friction_stops_sliding_box) {
    Scene s; addFloor(s); GameObject* b = addBox(s, {0, 1.0f, 0}); PhysicsWorld w; w.build(s);
    w.setVelocity(b->id(), {4, 0, 0}); run(w, 3.0f);
    CHECK(std::fabs(w.velocityOf(b->id()).x) < 0.05f);
}
TEST(phys_zero_friction_keeps_sliding) {
    Scene s; addFloor(s); GameObject* b = addBox(s, {0, 1.0f, 0});
    PhysicsSettings st; st.friction = 0; PhysicsWorld w(st); w.build(s);
    w.setVelocity(b->id(), {4, 0, 0}); run(w, 2.0f);
    CHECK(w.velocityOf(b->id()).x > 3.8f);
}
TEST(phys_fast_sphere_does_not_tunnel_thin_floor) {
    Scene s; addFloor(s, 0, {40, 0.1f, 40}); GameObject* b = addSphere(s, {0, 5, 0}, 0.2f); PhysicsWorld w; w.build(s);
    w.setVelocity(b->id(), {0, -60, 0}); run(w, 1.0f); w.writeBack();
    CHECK(b->transform.position.y > 0.0f);
}
TEST(phys_trigger_reports_enter_stay_exit_without_blocking) {
    Scene s; GameObject* z = s.createObject("Zone"); z->transform.position = {0, 5, 0};
    auto* tc = z->addComponent<BoxCollider>(); tc->size = {4, 4, 4}; tc->isTrigger = true;
    GameObject* b = addSphere(s, {0, 10, 0}); PhysicsWorld w; w.build(s);
    int enter = 0, stay = 0, exit = 0; float minY = 1e9f;
    for (int i = 0; i < 180; ++i) {
        w.step(1.0f / 60);
        for (auto& e : w.events()) {
            if (e.kind == TriggerEvent::Enter) ++enter; else if (e.kind == TriggerEvent::Stay) ++stay; else ++exit;
            CHECK((e.a == z->id() && e.b == b->id()) || (e.a == b->id() && e.b == z->id()));
        }
        minY = std::min(minY, w.positionOf(b->id()).y);
    }
    CHECK_EQ(enter, 1); CHECK_EQ(exit, 1); CHECK(stay > 5); CHECK(minY < 2.0f);   // سقطت عبر المنطقة
}
TEST(phys_inactive_objects_are_ignored) {
    Scene s; addFloor(s)->setActive(false); GameObject* b = addSphere(s, {0, 3, 0}); PhysicsWorld w; w.build(s);
    run(w, 2.0f); w.writeBack(); CHECK(b->transform.position.y < 0.0f);
}
TEST(phys_writeback_respects_parent_transform) {
    Scene s; GameObject* p = s.createObject("P"); p->transform.position = {10, 0, 0}; p->transform.scale = {2, 2, 2};
    GameObject* b = s.createObject("Child", p); b->transform.position = {0, 5, 0};
    b->addComponent<SphereCollider>(); b->addComponent<Rigidbody>()->useGravity = false;
    PhysicsWorld w; w.build(s); w.setVelocity(b->id(), {0, -4, 0}); run(w, 0.5f); w.writeBack();
    // العالم: y من 10 إلى 8 → محلياً (÷2): من 5 إلى 4
    CHECK_NEAR(b->transform.position.y, 4.0f, 0.05f); CHECK_NEAR(b->transform.position.x, 0.0f, 1e-3f);
}
TEST(phys_build_does_not_modify_scene_and_step_alone_neither) {
    Scene s; GameObject* b = addSphere(s, {0, 10, 0}); PhysicsWorld w; w.build(s); run(w, 1.0f);
    CHECK_EQ(b->transform.position.y, 10.0f); CHECK(w.positionOf(b->id()).y < 10.0f);
}
TEST(phys_deterministic) {
    auto sim = [] {
        Scene s; addFloor(s); addBox(s, {0.2f, 2, 0}); addBox(s, {0, 4, 0.1f}); GameObject* b = addSphere(s, {0.1f, 7, 0});
        PhysicsWorld w; w.build(s); run(w, 3.0f); return w.positionOf(b->id());
    };
    Vec3 a = sim(), b = sim(); CHECK(a == b);
}
TEST(phys_invalid_dt_rejected_and_state_unchanged) {
    Scene s; GameObject* b = addSphere(s, {0, 10, 0}); PhysicsWorld w; w.build(s);
    CHECK(!w.step(0)); CHECK(!w.step(-1)); CHECK(!w.step(NAN)); CHECK(!w.step(5.0f));
    CHECK_EQ(w.positionOf(b->id()).y, 10.0f);
}
TEST(phys_never_produces_nan_with_extreme_mass_ratio) {
    Scene s; addFloor(s); GameObject* a = addBox(s, {0, 1.0f, 0}); a->getComponent<Rigidbody>()->mass = 1e6f;
    GameObject* b = addBox(s, {0, 2.3f, 0}); b->getComponent<Rigidbody>()->mass = 0.0001f;
    PhysicsWorld w; w.build(s); run(w, 3.0f);
    Vec3 p = w.positionOf(b->id()); CHECK(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z));
}
TEST(phys_overlapping_start_separates) {
    Scene s; GameObject* a = addSphere(s, {0, 10, 0}); GameObject* b = addSphere(s, {0.3f, 10, 0});
    a->getComponent<Rigidbody>()->useGravity = false; b->getComponent<Rigidbody>()->useGravity = false;
    PhysicsWorld w; w.build(s); run(w, 1.0f);
    CHECK((w.positionOf(b->id()) - w.positionOf(a->id())).length() > 0.95f);
}
TEST(phys_raycast_hits_sphere_box_capsule_with_normals) {
    Scene s; GameObject* sp = s.createObject("S"); sp->transform.position = {0, 0, 10}; sp->addComponent<SphereCollider>()->radius = 1;
    GameObject* bx = s.createObject("B"); bx->transform.position = {5, 0, 10}; bx->addComponent<BoxCollider>()->size = {2, 2, 2};
    GameObject* cp = s.createObject("C"); cp->transform.position = {-5, 0, 10};
    auto* cc = cp->addComponent<CapsuleCollider>(); cc->radius = 0.5f; cc->height = 4;
    PhysicsWorld w; w.build(s); RaycastHit h;
    CHECK(w.raycast({0, 0, 0}, {0, 0, 1}, 100, h)); CHECK(h.object == sp); CHECK_NEAR(h.distance, 9.0f, 1e-3f);
    CHECK_NEAR(h.normal.z, -1.0f, 1e-3f); CHECK_NEAR(h.point.z, 9.0f, 1e-3f);
    CHECK(w.raycast({5, 0, 0}, {0, 0, 1}, 100, h)); CHECK(h.object == bx); CHECK_NEAR(h.distance, 9.0f, 1e-3f); CHECK_NEAR(h.normal.z, -1.0f, 1e-3f);
    CHECK(w.raycast({-5, 1.5f, 0}, {0, 0, 1}, 100, h)); CHECK(h.object == cp); CHECK_NEAR(h.distance, 9.5f, 1e-3f);
    CHECK(w.raycast({-5, 5, 10}, {0, -1, 0}, 100, h)); CHECK(h.object == cp); CHECK_NEAR(h.distance, 3.0f, 1e-3f);   // قمة الكبسولة عند y=2
}
TEST(phys_raycast_nearest_miss_and_limits) {
    Scene s; GameObject* n = s.createObject("Near"); n->transform.position = {0, 0, 5}; n->addComponent<SphereCollider>();
    GameObject* f = s.createObject("Far"); f->transform.position = {0, 0, 9}; f->addComponent<SphereCollider>();
    PhysicsWorld w; w.build(s); RaycastHit h;
    CHECK(w.raycast({0, 0, 0}, {0, 0, 2}, 100, h)); CHECK(h.object == n);      // الاتجاه غير الموحَّد يُطبَّع
    CHECK(!w.raycast({0, 0, 0}, {0, 0, 1}, 3, h));                              // أبعد من المسافة القصوى
    CHECK(!w.raycast({0, 5, 0}, {0, 0, 1}, 100, h));                            // خطأ
    CHECK(!w.raycast({0, 0, 0}, {0, 0, 0}, 100, h));                            // اتجاه صفري
    CHECK(!w.raycast({0, 0, 20}, {0, 0, 1}, 100, h));                           // خلف الأجسام
}
TEST(phys_raycast_ignores_triggers_by_default) {
    Scene s; GameObject* z = s.createObject("Z"); z->transform.position = {0, 0, 5};
    z->addComponent<SphereCollider>()->isTrigger = true;
    PhysicsWorld w; w.build(s); RaycastHit h;
    CHECK(!w.raycast({0, 0, 0}, {0, 0, 1}, 100, h)); CHECK(w.raycast({0, 0, 0}, {0, 0, 1}, 100, h, true));
}
TEST(phys_raycast_rotated_and_scaled_box) {
    Scene s; GameObject* b = s.createObject("B"); b->transform.position = {0, 0, 10}; b->transform.scale = {4, 1, 1};
    b->transform.rotation = Quat::fromEulerDeg({0, 90, 0}); b->addComponent<BoxCollider>()->size = {1, 1, 1};
    PhysicsWorld w; w.build(s); RaycastHit h;
    CHECK(w.raycast({0, 0, 0}, {0, 0, 1}, 100, h)); CHECK_NEAR(h.distance, 8.0f, 1e-3f);   // بعد التدوير 90° يصبح عمقه 4 → نصفه 2
}
TEST(phys_box_rotated_45_rests_flat_on_floor_contact) {
    Scene s; addFloor(s); GameObject* b = addBox(s, {0, 3, 0}); b->transform.rotation = Quat::fromEulerDeg({0, 45, 0});
    PhysicsWorld w; w.build(s); run(w, 3.0f); w.writeBack();
    CHECK_NEAR(b->transform.position.y, 1.0f, 0.03f);
}
