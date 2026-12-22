#include <set>

#include "TestFramework.h"
#include "hind/editor/Editor.h"
#include "hind/editor/Layout.h"
#include "hind/editor/SceneViewRender.h"

using namespace hind;

static const float W = 800, H = 600;

static bool near3(const Vec3& a, const Vec3& b, float eps = 1e-3f) {
    return std::fabs(a.x - b.x) < eps && std::fabs(a.y - b.y) < eps && std::fabs(a.z - b.z) < eps;
}

// نقطة على الشاشة تقابل نقطة عالمية
static void toScreen(const Editor& e, const Vec3& p, float& sx, float& sy) {
    bool ok = e.camera.project(p, W, H, sx, sy);
    if (!ok) { sx = sy = -1; }
}

TEST(euler_roundtrip) {
    for (Vec3 e : {Vec3(0, 0, 0), Vec3(30, 45, 60), Vec3(-20, 170, 15), Vec3(80, -100, 5), Vec3(10, 0, 0)}) {
        Quat q = Quat::fromEulerDeg(e);
        Quat q2 = Quat::fromEulerDeg(q.toEulerDeg());
        float dot = std::fabs(q.x * q2.x + q.y * q2.y + q.z * q2.z + q.w * q2.w);
        CHECK_NEAR(dot, 1.0, 1e-4);
    }
    // قفل الجمبل لا ينتج NaN
    Vec3 g = Quat::fromEulerDeg({90, 30, 0}).toEulerDeg();
    CHECK(std::isfinite(g.x + g.y + g.z));
}

TEST(history_create_undo_redo_same_id) {
    Scene s; Editor ed(s);
    CHECK(ed.createObject("A").ok);
    Guid id = ed.primary()->id();
    CHECK(ed.dirty());
    CHECK(ed.undo());
    CHECK_EQ(s.objectCount(), 0u);
    CHECK(ed.primary() == nullptr);  // التحديد نُظّف
    CHECK(ed.redo());
    CHECK(s.findById(id) != nullptr);  // نفس المعرّف بعد إعادة التنفيذ
    CHECK(!ed.redo());
}

TEST(history_dirty_tracking_and_branching) {
    Scene s; Editor ed(s);
    CHECK(!ed.dirty());
    ed.createObject("A");
    ed.history.markClean();
    CHECK(!ed.dirty());
    ed.createObject("B");
    CHECK(ed.dirty());
    ed.undo();
    CHECK(!ed.dirty());  // عدنا لنقطة الحفظ
    ed.undo();
    CHECK(ed.dirty());
    ed.createObject("C");  // فرع جديد يلغي نقطة الحفظ نهائياً
    ed.undo();
    ed.redo();
    CHECK(ed.dirty());
    ed.undo(); ed.undo();
    CHECK(ed.dirty());
}

TEST(history_limit_keeps_working) {
    Scene s;
    CommandStack st(5);
    for (int i = 0; i < 12; ++i) CHECK(st.execute(makeCreateObject("o" + std::to_string(i), Guid()), s));
    CHECK_EQ(st.size(), 5u);
    for (int i = 0; i < 5; ++i) CHECK(st.undo(s));
    CHECK(!st.undo(s));
    CHECK_EQ(s.objectCount(), 7u);
}

TEST(delete_subtree_undo_restores_everything) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    auto* b = s.createObject("B", a);
    s.createObject("C", b);
    auto* d = s.createObject("D", a);
    a->addComponent<Camera>()->fovDeg = 33;
    d->transform.position = {1, 2, 3};
    s.createObject("Other");
    Guid ida = a->id(), idb = b->id(), idd = d->id();
    std::string before = s.toJson().dump();
    ed.select(idb);
    CHECK(ed.deleteSelection().ok);
    CHECK_EQ(s.objectCount(), 3u);
    CHECK(ed.undo());
    CHECK_EQ(s.toJson().dump(), before);  // مطابق تماماً بما فيه الترتيب والمعرّفات
    CHECK(s.findById(idb) != nullptr);
    CHECK(s.findById(ida)->children()[0]->id() == idb && s.findById(ida)->children()[1]->id() == idd);
    CHECK(ed.redo());
    CHECK_EQ(s.objectCount(), 3u);
    CHECK(ed.undo());
    CHECK_EQ(s.toJson().dump(), before);
}

TEST(delete_multiple_with_nested_and_undo) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    auto* b = s.createObject("B", a);
    auto* c = s.createObject("C");
    s.createObject("D");
    std::string before = s.toJson().dump();
    ed.select(a->id()); ed.select(b->id(), true); ed.select(c->id(), true);  // b داخل a
    CHECK(ed.deleteSelection().ok);
    CHECK_EQ(s.objectCount(), 1u);
    CHECK(ed.undo());
    CHECK_EQ(s.toJson().dump(), before);
}

TEST(delete_requires_selection) {
    Scene s; Editor ed(s);
    s.createObject("A");
    CHECK(!ed.deleteSelection().ok);
    CHECK(!ed.duplicateSelection().ok);
    CHECK(!ed.history.canUndo());
}

TEST(duplicate_undo_redo) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    s.createObject("Kid", a);
    ed.select(a->id());
    CHECK(ed.duplicateSelection().ok);
    CHECK_EQ(s.objectCount(), 4u);
    Guid copyId = ed.primary()->id();
    CHECK(copyId != a->id());
    CHECK(ed.undo());
    CHECK_EQ(s.objectCount(), 2u);
    CHECK(ed.redo());
    CHECK_EQ(s.objectCount(), 4u);
    CHECK(s.findById(copyId) != nullptr);
}

TEST(rename_active_undo) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    CHECK(ed.rename(a->id(), "B").ok);
    CHECK(!ed.rename(a->id(), "").ok);
    CHECK_EQ(a->name(), std::string("B"));
    ed.undo();
    CHECK_EQ(a->name(), std::string("A"));
    CHECK(ed.setActive(a->id(), false).ok);
    CHECK(!a->active());
    ed.undo();
    CHECK(a->active());
}

TEST(reparent_undo_restores_transform_and_index) {
    Scene s; Editor ed(s);
    auto* p = s.createObject("P");
    p->transform.position = {10, 0, 0};
    p->transform.scale = {2, 2, 2};
    auto* c1 = s.createObject("C1");
    auto* c2 = s.createObject("C2");
    c2->transform.position = {1, 1, 1};
    Vec3 w = c2->worldMatrix().transformPoint({0, 0, 0});
    CHECK(ed.reparent(c2->id(), p->id(), 0).ok);
    CHECK(c2->parent() == p);
    CHECK(near3(c2->worldMatrix().transformPoint({0, 0, 0}), w));  // الموضع العالمي محفوظ
    CHECK(ed.undo());
    CHECK(c2->parent() == nullptr);
    CHECK(near3(c2->transform.position, {1, 1, 1}));
    CHECK(s.roots()[2] == c2 && s.roots()[1] == c1);
    CHECK(ed.redo());
    CHECK(c2->parent() == p);
}

TEST(reparent_cycle_rejected_and_not_recorded) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    auto* b = s.createObject("B", a);
    CHECK(!ed.reparent(a->id(), b->id()).ok);
    CHECK(!ed.history.canUndo());
    CHECK(a->parent() == nullptr);
}

TEST(component_commands) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    CHECK(ed.addComponent(a->id(), "Rigidbody").ok);
    CHECK(!ed.addComponent(a->id(), "Nope").ok);
    CHECK(a->getComponent<Rigidbody>() != nullptr);
    Json d = Json::object();
    d.set("mass", Json(50));
    CHECK(ed.setComponentData(a->id(), 0, d).ok);
    CHECK_NEAR(a->getComponent<Rigidbody>()->mass, 50, 1e-6);
    Json bad = Json::object();
    bad.set("mass", Json(-5));
    CHECK(!ed.setComponentData(a->id(), 0, bad).ok);                 // قيمة خارج المجال
    CHECK_NEAR(a->getComponent<Rigidbody>()->mass, 50, 1e-6);         // لم يتغير شيء
    CHECK(!ed.setComponentData(a->id(), 7, d).ok);
    ed.undo();
    CHECK_NEAR(a->getComponent<Rigidbody>()->mass, 1, 1e-6);
    ed.redo();
    CHECK_NEAR(a->getComponent<Rigidbody>()->mass, 50, 1e-6);
    CHECK(ed.removeComponent(a->id(), 0).ok);
    CHECK(a->components().empty());
    ed.undo();
    CHECK_NEAR(a->getComponent<Rigidbody>()->mass, 50, 1e-6);        // الحالة محفوظة
    ed.undo(); ed.undo();
    CHECK(a->components().empty());
}

TEST(set_transform_validation) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    Transform t = a->transform;
    t.position = {std::nanf(""), 0, 0};
    CHECK(!ed.setTransform(a->id(), t).ok);
    t.position = {1e9f, 0, 0};
    CHECK(!ed.setTransform(a->id(), t).ok);
    t.position = {1, 2, 3};
    CHECK(ed.setTransform(a->id(), t).ok);
    ed.undo();
    CHECK(near3(a->transform.position, {0, 0, 0}));
}

TEST(scene_insert_subtree_rejects_existing_ids) {
    Scene s;
    auto* a = s.createObject("A");
    Json sub = s.subtreeToJson(a);
    GameObject* out = nullptr;
    CHECK(!s.insertSubtree(sub, nullptr, 0, out).ok);  // المعرّف موجود
    CHECK_EQ(s.objectCount(), 1u);
}

// ---------------------------------------------------------------- الكاميرا
TEST(camera_project_and_ray_agree) {
    EditorCamera c;
    c.yawDeg = 30; c.pitchDeg = 20; c.distance = 15; c.target = {1, 2, 3};
    Vec3 p(4, 1, -2);
    float sx, sy;
    CHECK(c.project(p, W, H, sx, sy));
    Ray r = c.screenRay(sx, sy, W, H);
    // النقطة تقع على الشعاع
    Vec3 rel = p - r.origin;
    float t = rel.dot(r.dir);
    CHECK(near3(r.origin + r.dir * t, p, 1e-3f));
    // نقطة الهدف في منتصف الشاشة
    c.project(c.target, W, H, sx, sy);
    CHECK_NEAR(sx, W / 2, 0.01); CHECK_NEAR(sy, H / 2, 0.01);
}

TEST(camera_matrices_match_projection) {
    EditorCamera c;
    c.yawDeg = -50; c.pitchDeg = 35; c.distance = 9;
    Vec3 p(2, 1, -1);
    Mat4 v = c.viewMatrix(), pr = c.projectionMatrix(W / H);
    Vec3 pv = v.transformPoint(p);
    float cx = pr.m[0] * pv.x, cy = pr.m[5] * pv.y, cw = -pv.z;
    float sxm = (cx / cw + 1) * 0.5f * W, sym = (1 - cy / cw) * 0.5f * H;
    float sx, sy;
    CHECK(c.project(p, W, H, sx, sy));
    CHECK_NEAR(sx, sxm, 0.05); CHECK_NEAR(sy, sym, 0.05);
}

TEST(camera_limits) {
    EditorCamera c;
    c.orbit(0, 100000);
    CHECK(c.pitchDeg <= 89.0f);
    c.orbit(0, -1000000);
    CHECK(c.pitchDeg >= -89.0f);
    for (int i = 0; i < 100; ++i) c.zoom(10);
    CHECK(c.distance >= 0.2f);
    for (int i = 0; i < 100; ++i) c.zoom(0.1f);
    CHECK(c.distance <= 100000.0f);
    float d = c.distance;
    c.zoom(-5);  // قيمة غير صالحة تُتجاهل
    c.zoom(0);
    CHECK_EQ(c.distance, d);
    EditorCamera c2;
    float sx, sy;
    CHECK(!c2.project(c2.position() - c2.forward() * 3, W, H, sx, sy));  // خلف الكاميرا
}

TEST(camera_pan_moves_target_with_finger) {
    EditorCamera c;
    Vec3 t0 = c.target;
    c.pan(100, 0, H);  // سحب لليمين يحرك المشهد لليمين => الهدف لليسار
    CHECK((c.target - t0).dot(c.right()) < 0);
}

// ------------------------------------------------------------------- الاختيار
TEST(pick_nearest_and_misses) {
    Scene s; Editor ed(s);
    auto* far = s.createObject("Far");
    far->transform.position = {0, 0, -6};
    auto* near_ = s.createObject("Near");
    near_->transform.position = {0, 0, 6};
    ed.camera.yawDeg = 0; ed.camera.pitchDeg = 0; ed.camera.distance = 20;  // الكاميرا على +Z تنظر إلى -Z
    float sx, sy;
    toScreen(ed, {0, 0, 0}, sx, sy);
    GameObject* hit = ed.pick(sx, sy, W, H);
    CHECK(hit == near_);  // الأقرب للكاميرا
    near_->setActive(false);
    CHECK(ed.pick(sx, sy, W, H) == far);
    CHECK(ed.pick(5, 5, W, H) == nullptr);  // زاوية الشاشة
}

TEST(pick_respects_scale_and_collider) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    a->transform.scale = {4, 4, 4};
    ed.camera.yawDeg = 0; ed.camera.pitchDeg = 0; ed.camera.distance = 20;
    float sx, sy;
    toScreen(ed, {1.8f, 0, 0}, sx, sy);
    CHECK(ed.pick(sx, sy, W, H) == a);          // داخل المكعب بعد التكبير (نصف العرض 2)
    toScreen(ed, {2.6f, 0, 0}, sx, sy);
    CHECK(ed.pick(sx, sy, W, H) == nullptr);
    a->addComponent<BoxCollider>()->size = {0.2f, 0.2f, 0.2f};  // المصادم يحدد الحدود
    toScreen(ed, {1.8f, 0, 0}, sx, sy);
    CHECK(ed.pick(sx, sy, W, H) == nullptr);
}

TEST(pick_uses_sphere_and_capsule_collider_bounds) {
    registerBuiltinComponents(); Scene s; Editor ed(s);
    auto* a = s.createObject("A"); a->addComponent<SphereCollider>()->radius = 3;
    ed.camera.yawDeg = 0; ed.camera.pitchDeg = 0; ed.camera.distance = 20;
    float sx, sy;
    toScreen(ed, {2.5f, 0, 0}, sx, sy); CHECK(ed.pick(sx, sy, W, H) == a);
    toScreen(ed, {3.6f, 0, 0}, sx, sy); CHECK(ed.pick(sx, sy, W, H) == nullptr);
    s.destroyObject(a);
    auto* c = s.createObject("C"); auto* cc = c->addComponent<CapsuleCollider>(); cc->radius = 0.5f; cc->height = 6;
    toScreen(ed, {0, 2.8f, 0}, sx, sy); CHECK(ed.pick(sx, sy, W, H) == c);
    toScreen(ed, {0, 3.6f, 0}, sx, sy); CHECK(ed.pick(sx, sy, W, H) == nullptr);
    toScreen(ed, {1.2f, 0, 0}, sx, sy); CHECK(ed.pick(sx, sy, W, H) == nullptr);
}

// --------------------------------------------------------------------- Gizmo
static void dragFromTo(Editor& ed, const Vec3& from, const Vec3& to) {
    float x0, y0, x1, y1;
    toScreen(ed, from, x0, y0);
    toScreen(ed, to, x1, y1);
    CHECK(ed.gizmoBegin(x0, y0, W, H));
    ed.gizmoDrag(x1, y1, W, H);
    ed.gizmoEnd();
}

TEST(gizmo_move_along_x) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    ed.select(a->id());
    ed.tool = Tool::Move;
    GizmoFrame f = ed.gizmoFrame(a);
    dragFromTo(ed, f.origin + Vec3(f.size * 0.5f, 0, 0), f.origin + Vec3(f.size * 0.5f + 2, 0, 0));
    CHECK_NEAR(a->transform.position.x, 2, 0.01);
    CHECK_NEAR(a->transform.position.y, 0, 1e-3);
    CHECK_NEAR(a->transform.position.z, 0, 1e-3);
    CHECK(ed.history.canUndo());
    ed.undo();
    CHECK(near3(a->transform.position, {0, 0, 0}));
    ed.redo();
    CHECK_NEAR(a->transform.position.x, 2, 0.01);
}

TEST(gizmo_move_snap) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    ed.select(a->id());
    ed.snapEnabled = true; ed.moveSnap = 0.5f;
    GizmoFrame f = ed.gizmoFrame(a);
    dragFromTo(ed, f.origin + Vec3(0, f.size * 0.5f, 0), f.origin + Vec3(0, f.size * 0.5f + 1.3f, 0));
    CHECK_NEAR(a->transform.position.y, 1.5, 1e-3);
}

TEST(gizmo_miss_does_not_start) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    ed.select(a->id());
    CHECK(!ed.gizmoBegin(2, 2, W, H));
    ed.gizmoDrag(100, 100, W, H);  // سحب بلا بدء لا يفعل شيئاً
    ed.gizmoEnd();
    CHECK(!ed.history.canUndo());
    ed.clearSelection();
    CHECK(!ed.gizmoBegin(W / 2, H / 2, W, H));
}

TEST(gizmo_drag_without_change_records_nothing) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    ed.select(a->id());
    GizmoFrame f = ed.gizmoFrame(a);
    float x, y;
    toScreen(ed, f.origin + Vec3(f.size * 0.5f, 0, 0), x, y);
    CHECK(ed.gizmoBegin(x, y, W, H));
    ed.gizmoEnd();
    CHECK(!ed.history.canUndo());
}

TEST(gizmo_move_child_of_rotated_parent_uses_world_axis) {
    Scene s; Editor ed(s);
    auto* p = s.createObject("P");
    p->transform.rotation = Quat::fromEulerDeg({0, 90, 0});
    p->transform.position = {5, 0, 0};
    auto* c = s.createObject("C", p);
    ed.select(c->id());
    Vec3 w0 = Editor::worldPosition(c);
    GizmoFrame f = ed.gizmoFrame(c);
    dragFromTo(ed, f.origin + Vec3(f.size * 0.5f, 0, 0), f.origin + Vec3(f.size * 0.5f + 2, 0, 0));
    Vec3 w1 = Editor::worldPosition(c);
    CHECK_NEAR(w1.x - w0.x, 2, 0.02);   // تحرك 2 وحدة على محور X العالمي رغم دوران الأب
    CHECK_NEAR(w1.y - w0.y, 0, 1e-3);
    CHECK_NEAR(w1.z - w0.z, 0, 1e-3);
}

TEST(gizmo_rotate_about_y) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    ed.select(a->id());
    ed.tool = Tool::Rotate;
    GizmoFrame f = ed.gizmoFrame(a);
    // نقطتان على حلقة Y (في المستوى XZ): الزاوية 0° والزاوية 90°
    Vec3 p0 = f.origin + Vec3(f.size, 0, 0), p1 = f.origin + Vec3(0, 0, -f.size);
    ed.camera.pitchDeg = 60;  // نرى المستوى XZ بوضوح
    f = ed.gizmoFrame(a);
    p0 = f.origin + Vec3(f.size, 0, 0); p1 = f.origin + Vec3(0, 0, -f.size);
    dragFromTo(ed, p0, p1);
    Vec3 e = a->transform.rotation.toEulerDeg();
    CHECK_NEAR(std::fabs(e.y), 90, 0.5);
    CHECK_NEAR(e.x, 0, 0.5); CHECK_NEAR(e.z, 0, 0.5);
    ed.undo();
    CHECK(near3(a->transform.rotation.toEulerDeg(), {0, 0, 0}, 0.01f));
}

TEST(gizmo_rotate_snap) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    ed.select(a->id());
    ed.tool = Tool::Rotate;
    ed.snapEnabled = true; ed.rotateSnap = 45;
    ed.camera.pitchDeg = 60;
    GizmoFrame f = ed.gizmoFrame(a);
    Vec3 p0 = f.origin + Vec3(f.size, 0, 0);
    float a1 = 50 * kDeg2Rad;  // 50° تُقرَّب إلى 45°
    Vec3 p1 = f.origin + Vec3(std::cos(a1), 0, -std::sin(a1)) * f.size;
    dragFromTo(ed, p0, p1);
    CHECK_NEAR(std::fabs(a->transform.rotation.toEulerDeg().y), 45, 0.5);
}

TEST(gizmo_scale_x) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    ed.select(a->id());
    ed.tool = Tool::Scale;
    GizmoFrame f = ed.gizmoFrame(a);
    dragFromTo(ed, f.origin + Vec3(f.size, 0, 0), f.origin + Vec3(f.size * 2, 0, 0));
    CHECK_NEAR(a->transform.scale.x, 2, 0.02);
    CHECK_NEAR(a->transform.scale.y, 1, 1e-4);
    CHECK_NEAR(a->transform.scale.z, 1, 1e-4);
    ed.undo();
    CHECK_NEAR(a->transform.scale.x, 1, 1e-4);
}

TEST(gizmo_scale_never_flips_or_zero) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    ed.select(a->id());
    ed.tool = Tool::Scale;
    GizmoFrame f = ed.gizmoFrame(a);
    dragFromTo(ed, f.origin + Vec3(f.size, 0, 0), f.origin + Vec3(f.size * 0.001f, 0, 0));
    CHECK(a->transform.scale.x > 0);
}

TEST(undo_during_drag_cancels_gizmo) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    ed.select(a->id());
    ed.rename(a->id(), "B");
    GizmoFrame f = ed.gizmoFrame(a);
    float x, y;
    toScreen(ed, f.origin + Vec3(f.size * 0.5f, 0, 0), x, y);
    CHECK(ed.gizmoBegin(x, y, W, H));
    ed.undo();
    CHECK(!ed.gizmoActive());
}

// ----------------------------------------------------------- رسم Scene View
TEST(render_lines_basic) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    auto lines = buildSceneViewLines(ed, W, H);
    size_t grid = 0, obj = 0, sel = 0, gz = 0;
    for (auto& l : lines) {
        CHECK(std::isfinite(l.x1 + l.y1 + l.x2 + l.y2));
        if (l.color == LineColor::Grid || l.color == LineColor::GridMajor) ++grid;
        if (l.color == LineColor::Object) ++obj;
        if (l.color == LineColor::Selected) ++sel;
        if (l.color == LineColor::GizmoX || l.color == LineColor::GizmoY || l.color == LineColor::GizmoZ) ++gz;
    }
    CHECK(grid > 40);
    CHECK_EQ(obj, 12u);  // 12 حرفاً لمكعب
    CHECK_EQ(sel, 0u);
    CHECK_EQ(gz, 0u);    // لا تحديد => لا مقابض
    ed.select(a->id());
    lines = buildSceneViewLines(ed, W, H);
    sel = 0; gz = 0;
    for (auto& l : lines) { if (l.color == LineColor::Selected) ++sel; if (l.color == LineColor::GizmoX) ++gz; }
    CHECK_EQ(sel, 12u);
    CHECK(gz > 0);
    CHECK_EQ(flattenLines(lines).size(), lines.size() * 5);
}

TEST(render_hides_inactive_and_handles_degenerate) {
    Scene s; Editor ed(s);
    auto* a = s.createObject("A");
    a->setActive(false);
    size_t obj = 0;
    for (auto& l : buildSceneViewLines(ed, W, H)) if (l.color == LineColor::Object) ++obj;
    CHECK_EQ(obj, 0u);
    CHECK(buildSceneViewLines(ed, 0, 0).empty());
    // الكاميرا داخل مجسم كبير: القص يمنع NaN وأعطاب الإسقاط
    a->setActive(true);
    a->transform.scale = {100, 100, 100};
    for (auto& l : buildSceneViewLines(ed, W, H)) CHECK(std::isfinite(l.x1 + l.y1 + l.x2 + l.y2));
}

TEST(render_gizmo_shapes_per_tool) {
    Scene s; Editor ed(s);
    ed.select(s.createObject("A")->id());
    size_t counts[3];
    int i = 0;
    for (Tool t : {Tool::Move, Tool::Rotate, Tool::Scale}) {
        ed.tool = t;
        size_t n = 0;
        for (auto& l : buildSceneViewLines(ed, W, H))
            if (l.color == LineColor::GizmoX || l.color == LineColor::GizmoY || l.color == LineColor::GizmoZ) ++n;
        counts[i++] = n;
    }
    CHECK(counts[1] > counts[0]);  // الدوائر أكثر خطوطاً من الأسهم
    CHECK(counts[0] > 0 && counts[2] > 0);
}

TEST(render_icons_for_camera_and_light) {
    Scene s; Editor ed(s);
    s.createObject("Cam")->addComponent<Camera>();
    size_t icons = 0;
    for (auto& l : buildSceneViewLines(ed, W, H)) if (l.color == LineColor::Icon) ++icons;
    CHECK_EQ(icons, 3u);
}

// -------------------------------------------------------------------- التخطيط
TEST(layout_defaults_and_validation) {
    EditorLayout l = EditorLayout::defaults();
    CHECK_EQ(l.panels.size(), 4u);
    CHECK(l.setSceneFraction(0.6f).ok);
    CHECK(!l.setSceneFraction(0.1f).ok);
    CHECK(!l.setSceneFraction(std::nanf("")).ok);
    CHECK_NEAR(l.sceneFraction, 0.6, 1e-6);
    CHECK(!l.setLanguage("fr").ok);
    CHECK(l.setLanguage("en").ok);
    CHECK(!l.setVisible("bogus", true).ok);
    for (const char* id : {"hierarchy", "inspector", "project"}) CHECK(l.setVisible(id, false).ok);
    CHECK(!l.setVisible("console", false).ok);  // آخر لوحة
    CHECK_EQ(l.activePanel, std::string("console"));
    CHECK(!l.setActive("hierarchy").ok);        // مخفية
}

TEST(layout_move_and_roundtrip) {
    EditorLayout l = EditorLayout::defaults();
    CHECK(l.moveTab("console", 0).ok);
    CHECK_EQ(l.panels[0].id, std::string("console"));
    l.setLanguage("en"); l.darkTheme = false; l.setSceneFraction(0.4f); l.setVisible("project", false);
    EditorLayout r;
    CHECK(EditorLayout::fromJson(l.toJson(), r).ok);
    CHECK_EQ(r.toJson().dump(), l.toJson().dump());
}

TEST(layout_tolerates_garbage) {
    Json j;
    std::string txt = R"({"format":"hindlayout","version":1,"sceneFraction":99,"language":"xx","panels":[
        {"id":"console","visible":true},{"id":"unknown","visible":true},{"id":"console","visible":false}],"activePanel":"zzz"})";
    CHECK(Json::parse(txt, j));
    EditorLayout l;
    CHECK(EditorLayout::fromJson(j, l).ok);
    CHECK_EQ(l.panels.size(), 4u);                 // المجهول سقط والناقص أُضيف
    CHECK_EQ(l.panels[0].id, std::string("console"));
    CHECK(l.panels[0].visible);                     // المكرر تجاهلناه
    CHECK_NEAR(l.sceneFraction, 0.55, 1e-6);        // خارج المجال => افتراضي
    CHECK_EQ(l.language, std::string("ar"));
    CHECK(!EditorLayout::fromJson(Json(5), l).ok);
}
