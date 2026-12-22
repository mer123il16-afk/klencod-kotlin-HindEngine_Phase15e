#include "hind/editor/Editor.h"
#include "hind/Prefab.h"

#include <algorithm>

namespace hind {

void Editor::reset() {
    selection_.clear();
    history.clear();
    gizmo_.end();
}

void Editor::prune() {
    selection_.erase(std::remove_if(selection_.begin(), selection_.end(), [&](const Guid& g) { return !scene_.findById(g); }),
                     selection_.end());
}

GameObject* Editor::primary() const {
    for (size_t i = selection_.size(); i-- > 0;)
        if (auto* g = scene_.findById(selection_[i])) return g;
    return nullptr;
}

bool Editor::isSelected(const Guid& id) const { return std::find(selection_.begin(), selection_.end(), id) != selection_.end(); }

void Editor::select(const Guid& id, bool additive) {
    if (!scene_.findById(id)) return;
    if (!additive) { selection_.assign(1, id); return; }
    auto it = std::find(selection_.begin(), selection_.end(), id);
    if (it != selection_.end()) selection_.erase(it);  // تبديل
    else selection_.push_back(id);
}

Result Editor::run(std::unique_ptr<Command> c) {
    Command* raw = c.get();
    std::vector<Guid> produced;
    if (!history.execute(std::move(c), scene_)) return Result::Fail("تعذّر تنفيذ العملية");
    produced = raw ? history.last()->produced() : std::vector<Guid>();
    if (!produced.empty()) selection_ = produced;
    prune();
    changed();
    return Result::Ok();
}

Result Editor::createObject(const std::string& name, const Guid& parent) {
    if (name.empty() || name.size() > 128) return Result::Fail("اسم الكائن غير صالح");
    return run(makeCreateObject(name, parent));
}

Result Editor::instantiatePrefab(const Json& prefab, const Guid& source, const Guid& parent) {
    Result v = validatePrefab(prefab);
    if (!v) return v;
    return run(makeInstantiatePrefab(prefab, source, parent));
}

Result Editor::createMeshObject(const std::string& name, const Guid& mesh, const Guid& parent) {
    if (name.empty() || name.size() > 128) return Result::Fail("اسم الكائن غير صالح");
    return run(makeCreateMeshObject(name, parent, mesh));
}

Result Editor::deleteSelection() {
    if (selection_.empty()) return Result::Fail("لا يوجد كائن محدد");
    return run(makeDeleteObjects(selection_));
}

Result Editor::duplicateSelection() {
    if (selection_.empty()) return Result::Fail("لا يوجد كائن محدد");
    return run(makeDuplicateObjects(selection_));
}

Result Editor::rename(const Guid& id, const std::string& name) {
    if (name.empty() || name.size() > 128) return Result::Fail("اسم الكائن غير صالح");
    return run(makeRename(id, name));
}

Result Editor::setActive(const Guid& id, bool a) { return run(makeSetActive(id, a)); }

Result Editor::reparent(const Guid& id, const Guid& np, int index) {
    Result r = run(makeReparent(id, np, index));
    if (!r) return Result::Fail("لا يمكن جعل الكائن ابناً لنفسه أو لأحد أبنائه");
    return r;
}

static bool finite3(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::fabs(v.x) < 1e7f && std::fabs(v.y) < 1e7f && std::fabs(v.z) < 1e7f;
}

Result Editor::setTransform(const Guid& id, const Transform& t) {
    GameObject* g = scene_.findById(id);
    if (!g) return Result::Fail("الكائن غير موجود");
    Quat q = t.rotation;
    if (!finite3(t.position) || !finite3(t.scale) || !std::isfinite(q.x + q.y + q.z + q.w))
        return Result::Fail("قيم التحويل غير صالحة");
    Transform fixed = t;
    fixed.rotation = q.normalized();
    return run(makeSetTransform(id, g->transform, fixed));
}

Result Editor::addComponent(const Guid& id, const std::string& type) {
    if (!ComponentRegistry::instance().isRegistered(type)) return Result::Fail("نوع المكوّن غير معروف");
    return run(makeAddComponent(id, type));
}
Result Editor::removeComponent(const Guid& id, size_t index) { return run(makeRemoveComponent(id, index)); }
Result Editor::setComponentData(const Guid& id, size_t index, const Json& data) {
    GameObject* g = scene_.findById(id);
    if (!g || index >= g->components().size()) return Result::Fail("المكوّن غير موجود");
    std::string err;
    Json before = g->components()[index]->serialize();
    auto probe = g->components()[index]->clone();  // نتحقق على نسخة قبل لمس الأصل
    if (!probe->deserialize(data, &err)) return Result::Fail(err);
    return run(makeSetComponentData(id, index, data));
}

bool Editor::undo() {
    gizmo_.end();
    if (!history.undo(scene_)) return false;
    prune(); changed();
    return true;
}
bool Editor::redo() {
    gizmo_.end();
    if (!history.redo(scene_)) return false;
    prune(); changed();
    return true;
}

// ---------------------------------------------------------------- Scene View
Vec3 Editor::worldPosition(const GameObject* go) { return go->worldMatrix().transformPoint({0, 0, 0}); }

void Editor::localBounds(const GameObject* go, Vec3& center, Vec3& half) {
    center = {0, 0, 0};
    half = {0.5f, 0.5f, 0.5f};
    if (auto* b = go->getComponent<BoxCollider>()) {
        center = b->center;
        half = {std::max(b->size.x, 0.01f) * 0.5f, std::max(b->size.y, 0.01f) * 0.5f, std::max(b->size.z, 0.01f) * 0.5f};
    } else if (auto* sp = go->getComponent<SphereCollider>()) {     // الالتقاط بصندوق محيط (تقريبي)
        center = sp->center; half = {sp->radius, sp->radius, sp->radius};
    } else if (auto* cp = go->getComponent<CapsuleCollider>()) {
        center = cp->center; half = {cp->radius, std::max(cp->height * 0.5f, cp->radius), cp->radius};
    }
}

GameObject* Editor::pick(float sx, float sy, float w, float h) const {
    Ray ray = camera.screenRay(sx, sy, w, h);
    GameObject* best = nullptr;
    float bestT = 1e30f;
    for (GameObject* g : scene_.traverse()) {
        if (!g->activeInHierarchy()) continue;
        Mat4 world = g->worldMatrix(), inv;
        if (!world.inverse(inv)) continue;
        Vec3 o = inv.transformPoint(ray.origin), d = inv.transformVector(ray.dir);
        Vec3 c, hx;
        localBounds(g, c, hx);
        float tmin = 0, tmax = 1e30f;
        bool hit = true;
        const float oo[3] = {o.x - c.x, o.y - c.y, o.z - c.z}, dd[3] = {d.x, d.y, d.z}, hh[3] = {hx.x, hx.y, hx.z};
        for (int i = 0; i < 3 && hit; ++i) {
            if (std::fabs(dd[i]) < 1e-9f) { if (std::fabs(oo[i]) > hh[i]) hit = false; continue; }
            float t1 = (-hh[i] - oo[i]) / dd[i], t2 = (hh[i] - oo[i]) / dd[i];
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1); tmax = std::min(tmax, t2);
            if (tmin > tmax) hit = false;
        }
        if (hit && tmin < bestT) { bestT = tmin; best = g; }
    }
    return best;
}

void Editor::focusSelection() {
    GameObject* g = primary();
    if (!g) { camera.focus({0, 0, 0}, 5); return; }
    Vec3 c, h;
    localBounds(g, c, h);
    Vec3 s = g->transform.scale;
    camera.focus(g->worldMatrix().transformPoint(c), std::max({h.x * std::fabs(s.x), h.y * std::fabs(s.y), h.z * std::fabs(s.z)}) * 1.7f);
}

GizmoFrame Editor::gizmoFrame(const GameObject* go) const {
    GizmoFrame f;
    f.origin = worldPosition(go);
    Quat wr;
    {
        Vec3 p, s;
        go->worldMatrix().decompose(p, wr, s);
    }
    bool local = tool == Tool::Scale;
    f.axes[0] = local ? wr.rotate({1, 0, 0}) : Vec3(1, 0, 0);
    f.axes[1] = local ? wr.rotate({0, 1, 0}) : Vec3(0, 1, 0);
    f.axes[2] = local ? wr.rotate({0, 0, 1}) : Vec3(0, 0, 1);
    float dist = (f.origin - camera.position()).length();
    f.size = std::max(dist * 0.2f, 0.05f);
    return f;
}

bool Editor::gizmoBegin(float sx, float sy, float w, float h) {
    GameObject* g = primary();
    if (!g || tool == Tool::None) return false;
    GizmoFrame f = gizmoFrame(g);
    Ray ray = camera.screenRay(sx, sy, w, h);
    Axis a = Gizmo::hitTest(tool, f, ray, f.size * 0.12f);
    if (a == Axis::None || !gizmo_.begin(tool, a, f, ray)) return false;
    dragId_ = g->id();
    dragStart_ = g->transform;
    return true;
}

static Quat parentWorldRot(const GameObject* go) {
    if (!go->parent()) return Quat();
    Vec3 p, s; Quat r;
    go->parent()->worldMatrix().decompose(p, r, s);
    return r;
}

void Editor::gizmoDrag(float sx, float sy, float w, float h) {
    if (!gizmo_.active()) return;
    GameObject* g = scene_.findById(dragId_);
    if (!g) { gizmo_.end(); return; }
    Ray ray = camera.screenRay(sx, sy, w, h);
    float v;
    if (!gizmo_.update(ray, v)) return;
    int ai = static_cast<int>(gizmo_.axis());
    const GizmoFrame& f = gizmo_.frame();

    // نعيد الحساب من البداية في كل مرة حتى لا يتراكم الخطأ
    g->transform = dragStart_;
    if (gizmo_.tool() == Tool::Move) {
        if (snapEnabled && moveSnap > 0) v = std::round(v / moveSnap) * moveSnap;
        Vec3 wp = f.origin + f.axes[ai] * v;
        if (g->parent()) {
            Mat4 inv;
            if (g->parent()->worldMatrix().inverse(inv)) wp = inv.transformPoint(wp);
        }
        g->transform.position = wp;
    } else if (gizmo_.tool() == Tool::Rotate) {
        if (snapEnabled && rotateSnap > 0) v = std::round(v / rotateSnap) * rotateSnap;
        Quat startWorld = parentWorldRot(g) * dragStart_.rotation;
        Quat newWorld = Quat::fromAxisAngle(f.axes[ai], v * kDeg2Rad) * startWorld;
        g->transform.rotation = (parentWorldRot(g).inverse() * newWorld).normalized();
    } else if (gizmo_.tool() == Tool::Scale) {
        if (snapEnabled && scaleSnap > 0) v = std::max(std::round(v / scaleSnap) * scaleSnap, scaleSnap);
        float* comp = ai == 0 ? &g->transform.scale.x : (ai == 1 ? &g->transform.scale.y : &g->transform.scale.z);
        *comp *= v;
    }
}

void Editor::gizmoEnd() {
    if (!gizmo_.active()) return;
    gizmo_.end();
    GameObject* g = scene_.findById(dragId_);
    if (!g) return;
    Transform after = g->transform;
    bool same = after.position == dragStart_.position && after.rotation == dragStart_.rotation && after.scale == dragStart_.scale;
    if (same) return;
    history.pushDone(makeSetTransform(dragId_, dragStart_, after));  // التحويل مطبّق بالفعل
    changed();
}

}  // namespace hind
