#include "hind/Physics.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "hind/Component.h"
#include "hind/GameObject.h"

namespace hind {
namespace {

enum class ShapeType { Sphere, Box, Capsule };

struct Shape {                 // بيانات ثابتة نسبة لأصل الجسم (بإحداثيات العالم، الدوران ثابت)
    ShapeType type = ShapeType::Sphere;
    Vec3 offset{0, 0, 0};
    float radius = 0.5f;
    Vec3 half{0.5f, 0.5f, 0.5f};
    float halfSeg = 0;         // نصف طول قطعة الكبسولة
    bool trigger = false;
};

struct Body {
    GameObject* obj = nullptr;
    Guid id;
    Vec3 pos, vel;
    Quat rot{0, 0, 0, 1};
    float invMass = 0;
    bool dynamic = false, kinematic = false, gravity = true;
    float drag = 0;
    Mat4 parentInv;            // عكس مصفوفة الأب لكتابة الإحداثيات المحلية
    std::vector<Shape> shapes;
};

struct WShape {
    ShapeType t; Vec3 c; float r; Vec3 half; Quat q; Vec3 axis; float hs;
};

inline float hf(const Vec3& v, int i) { return i == 0 ? v.x : (i == 1 ? v.y : v.z); }
inline Vec3 unitAxis(int i) { return i == 0 ? Vec3(1, 0, 0) : (i == 1 ? Vec3(0, 1, 0) : Vec3(0, 0, 1)); }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline bool finite3(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

WShape worldShape(const Body& b, const Shape& s) {
    WShape w; w.t = s.type; w.c = b.pos + s.offset; w.r = s.radius; w.half = s.half; w.q = b.rot;
    w.axis = b.rot.rotate({0, 1, 0}); w.hs = s.halfSeg;
    return w;
}

float boundRadius(const WShape& s) {
    switch (s.t) {
        case ShapeType::Sphere: return s.r;
        case ShapeType::Box: return s.half.length();
        default: return s.hs + s.r;
    }
}

Vec3 closestOnBox(const WShape& B, const Vec3& p, bool* inside = nullptr) {
    Vec3 l = B.q.inverse().rotate(p - B.c);
    Vec3 c(clampf(l.x, -B.half.x, B.half.x), clampf(l.y, -B.half.y, B.half.y), clampf(l.z, -B.half.z, B.half.z));
    if (inside) *inside = (c.x == l.x && c.y == l.y && c.z == l.z);
    return B.c + B.q.rotate(c);
}

Vec3 closestOnSeg(const Vec3& p0, const Vec3& p1, const Vec3& q) {
    Vec3 d = p1 - p0; float l2 = d.dot(d);
    if (l2 < 1e-12f) return p0;
    return p0 + d * clampf((q - p0).dot(d) / l2, 0, 1);
}

void closestSegSeg(const Vec3& p1, const Vec3& q1, const Vec3& p2, const Vec3& q2, Vec3& c1, Vec3& c2) {
    Vec3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
    float a = d1.dot(d1), e = d2.dot(d2), f = d2.dot(r), s = 0, t = 0;
    const float eps = 1e-9f;
    if (a <= eps && e <= eps) { c1 = p1; c2 = p2; return; }
    if (a <= eps) { t = clampf(f / e, 0, 1); }
    else {
        float c = d1.dot(r);
        if (e <= eps) { s = clampf(-c / a, 0, 1); }
        else {
            float b = d1.dot(d2), denom = a * e - b * b;
            s = denom > eps ? clampf((b * f - c * e) / denom, 0, 1) : 0;
            t = (b * s + f) / e;
            if (t < 0) { t = 0; s = clampf(-c / a, 0, 1); }
            else if (t > 1) { t = 1; s = clampf((b - c) / a, 0, 1); }
        }
    }
    c1 = p1 + d1 * s; c2 = p2 + d2 * t;
}

// كل دوال التصادم تعيد n من A نحو B وعمق الاختراق.
bool sphereSphere(const Vec3& ca, float ra, const Vec3& cb, float rb, Vec3& n, float& depth) {
    Vec3 d = cb - ca; float dist = d.length(), rs = ra + rb;
    if (dist >= rs) return false;
    n = dist > 1e-6f ? d * (1.0f / dist) : Vec3(0, 1, 0);
    depth = rs - dist;
    return true;
}

bool sphereBox(const Vec3& sc, float r, const WShape& B, Vec3& n, float& depth) {
    bool inside = false;
    Vec3 q = closestOnBox(B, sc, &inside);
    if (!inside) {
        Vec3 d = sc - q; float dist = d.length();
        if (dist >= r) return false;
        n = dist > 1e-6f ? d * (-1.0f / dist) : Vec3(0, -1, 0);   // من الكرة نحو الصندوق
        depth = r - dist;
        return true;
    }
    Vec3 l = B.q.inverse().rotate(sc - B.c);
    int bi = 0; float bd = 1e30f;
    for (int i = 0; i < 3; ++i) { float d = hf(B.half, i) - std::fabs(hf(l, i)); if (d < bd) { bd = d; bi = i; } }
    float sgn = hf(l, bi) >= 0 ? 1.0f : -1.0f;
    Vec3 outN = B.q.rotate(unitAxis(bi)) * sgn;    // من الصندوق نحو الكرة
    n = outN * -1.0f; depth = bd + r;
    return true;
}

bool boxBox(const WShape& A, const WShape& B, Vec3& n, float& depth) {
    Vec3 ax[3], bx[3];
    for (int i = 0; i < 3; ++i) { ax[i] = A.q.rotate(unitAxis(i)); bx[i] = B.q.rotate(unitAxis(i)); }
    Vec3 d = B.c - A.c;
    float bestEff = 1e30f, bestOv = 0; Vec3 bestN;
    auto test = [&](Vec3 axis, bool edge) -> bool {
        float len = axis.length(); if (len < 1e-6f) return true;
        axis = axis * (1.0f / len);
        float ra = 0, rb = 0;
        for (int i = 0; i < 3; ++i) { ra += hf(A.half, i) * std::fabs(ax[i].dot(axis)); rb += hf(B.half, i) * std::fabs(bx[i].dot(axis)); }
        float dd = d.dot(axis), ov = ra + rb - std::fabs(dd);
        if (ov <= 0) return false;
        float eff = edge ? ov + 0.002f : ov;     // تفضيل محاور الوجوه عند التقارب
        if (eff < bestEff) { bestEff = eff; bestOv = ov; bestN = dd < 0 ? axis * -1.0f : axis; }
        return true;
    };
    for (int i = 0; i < 3; ++i) if (!test(ax[i], false)) return false;
    for (int i = 0; i < 3; ++i) if (!test(bx[i], false)) return false;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) if (!test(ax[i].cross(bx[j]), true)) return false;
    n = bestN; depth = bestOv;
    return true;
}

Vec3 capsuleBoxPoint(const WShape& C, const WShape& B) {
    Vec3 p0 = C.c - C.axis * C.hs, p1 = C.c + C.axis * C.hs, q = B.c, p = C.c;
    for (int i = 0; i < 6; ++i) { p = closestOnSeg(p0, p1, q); q = closestOnBox(B, p); }
    return p;
}

bool collide(const WShape& A, const WShape& B, Vec3& n, float& depth) {
    using T = ShapeType;
    if (A.t == T::Sphere && B.t == T::Sphere) return sphereSphere(A.c, A.r, B.c, B.r, n, depth);
    if (A.t == T::Sphere && B.t == T::Box) return sphereBox(A.c, A.r, B, n, depth);
    if (A.t == T::Box && B.t == T::Sphere) { bool h = sphereBox(B.c, B.r, A, n, depth); n = n * -1.0f; return h; }
    if (A.t == T::Box && B.t == T::Box) return boxBox(A, B, n, depth);
    if (A.t == T::Capsule && B.t == T::Sphere) {
        Vec3 p = closestOnSeg(A.c - A.axis * A.hs, A.c + A.axis * A.hs, B.c);
        return sphereSphere(p, A.r, B.c, B.r, n, depth);
    }
    if (A.t == T::Sphere && B.t == T::Capsule) { bool h = collide(B, A, n, depth); n = n * -1.0f; return h; }
    if (A.t == T::Capsule && B.t == T::Capsule) {
        Vec3 c1, c2;
        closestSegSeg(A.c - A.axis * A.hs, A.c + A.axis * A.hs, B.c - B.axis * B.hs, B.c + B.axis * B.hs, c1, c2);
        return sphereSphere(c1, A.r, c2, B.r, n, depth);
    }
    if (A.t == T::Capsule && B.t == T::Box) return sphereBox(capsuleBoxPoint(A, B), A.r, B, n, depth);
    if (A.t == T::Box && B.t == T::Capsule) { bool h = collide(B, A, n, depth); n = n * -1.0f; return h; }
    return false;
}

bool raySphere(const Vec3& o, const Vec3& d, const Vec3& c, float r, float& t) {
    Vec3 m = o - c; float b = m.dot(d), cc = m.dot(m) - r * r;
    if (cc > 0 && b > 0) return false;
    float disc = b * b - cc; if (disc < 0) return false;
    float s = -b - std::sqrt(disc);
    if (s < 0) return false;    // بدأ الشعاع داخل الشكل
    t = s; return true;
}

}  // namespace

struct PhysicsWorld::Impl {
    std::vector<Body> bodies;
    std::map<Guid, size_t> index;
    std::set<std::pair<int, int>> prevTriggers;
    float minDim = 0.5f;

    struct Contact { int a, b, sa, sb; Vec3 n; float depth, bias, accN, accT; Vec3 t; };

    int substepsFor(float dt, const Vec3& g) const {
        float maxSpeed = 0;
        for (auto& b : bodies) if (b.dynamic || b.kinematic) maxSpeed = std::max(maxSpeed, b.vel.length() + g.length() * dt);
        float n = std::ceil(maxSpeed * dt / (0.5f * minDim));
        if (!(n >= 1)) n = 1;
        return static_cast<int>(std::min(n, 64.0f));
    }

    void gather(std::vector<Contact>& out, bool triggersOnly, std::set<std::pair<int, int>>* trig) const {
        for (size_t i = 0; i < bodies.size(); ++i)
            for (size_t j = i + 1; j < bodies.size(); ++j) {
                const Body& A = bodies[i]; const Body& B = bodies[j];
                bool movingA = A.dynamic || A.kinematic, movingB = B.dynamic || B.kinematic;
                if (!movingA && !movingB) continue;
                if (!triggersOnly && A.invMass == 0 && B.invMass == 0) continue;
                for (size_t sa = 0; sa < A.shapes.size(); ++sa)
                    for (size_t sb = 0; sb < B.shapes.size(); ++sb) {
                        bool isTrig = A.shapes[sa].trigger || B.shapes[sb].trigger;
                        if (isTrig != triggersOnly) continue;
                        WShape wa = worldShape(A, A.shapes[sa]), wb = worldShape(B, B.shapes[sb]);
                        if ((wa.c - wb.c).length() > boundRadius(wa) + boundRadius(wb)) continue;
                        Vec3 n; float depth;
                        if (!collide(wa, wb, n, depth)) continue;
                        if (triggersOnly) { trig->insert({static_cast<int>(i), static_cast<int>(j)}); continue; }
                        Contact c{static_cast<int>(i), static_cast<int>(j), static_cast<int>(sa), static_cast<int>(sb), n, depth, 0, 0, 0, Vec3()};
                        out.push_back(c);
                    }
            }
    }

    void substep(float h, const PhysicsSettings& st) {
        for (auto& b : bodies) {
            if (b.dynamic) {
                if (b.gravity) b.vel = b.vel + st.gravity * h;
                if (b.drag > 0) b.vel = b.vel * (1.0f / (1.0f + b.drag * h));
            }
            if (b.dynamic || b.kinematic) b.pos = b.pos + b.vel * h;
        }
        std::vector<Contact> cs;
        gather(cs, false, nullptr);
        const float restThreshold = 1.0f;
        for (auto& c : cs) {
            Body& A = bodies[c.a]; Body& B = bodies[c.b];
            Vec3 rv = B.vel - A.vel; float vn = rv.dot(c.n);
            c.bias = (vn < -restThreshold) ? -st.restitution * vn : 0;
            Vec3 tv = rv - c.n * vn; float tl = tv.length();
            c.t = tl > 1e-6f ? tv * (1.0f / tl) : Vec3();
        }
        for (int it = 0; it < st.solverIterations; ++it)
            for (auto& c : cs) {
                Body& A = bodies[c.a]; Body& B = bodies[c.b];
                float im = A.invMass + B.invMass; if (im <= 0) continue;
                float vn = (B.vel - A.vel).dot(c.n);
                float dj = (c.bias - vn) / im, old = c.accN;
                c.accN = std::max(0.0f, old + dj); dj = c.accN - old;
                A.vel = A.vel - c.n * (dj * A.invMass); B.vel = B.vel + c.n * (dj * B.invMass);
                if (st.friction > 0 && (c.t.x != 0 || c.t.y != 0 || c.t.z != 0)) {
                    float vt = (B.vel - A.vel).dot(c.t);
                    float djt = -vt / im, oldT = c.accT, maxF = st.friction * c.accN;
                    c.accT = clampf(oldT + djt, -maxF, maxF); djt = c.accT - oldT;
                    A.vel = A.vel - c.t * (djt * A.invMass); B.vel = B.vel + c.t * (djt * B.invMass);
                }
            }
        // تصحيح موضعي مع إعادة حساب الاختراق (4 تمريرات)
        const float slop = 0.005f;
        for (int it = 0; it < 4; ++it)
            for (auto& c : cs) {
                Body& A = bodies[c.a]; Body& B = bodies[c.b];
                float im = A.invMass + B.invMass; if (im <= 0) continue;
                Vec3 n; float depth;
                if (!collide(worldShape(A, A.shapes[c.sa]), worldShape(B, B.shapes[c.sb]), n, depth)) continue;
                float corr = std::max(depth - slop, 0.0f) * 0.8f / im;
                A.pos = A.pos - n * (corr * A.invMass); B.pos = B.pos + n * (corr * B.invMass);
            }
    }
};

PhysicsWorld::PhysicsWorld(PhysicsSettings s) : impl_(new Impl), settings_(s) {}
PhysicsWorld::~PhysicsWorld() = default;

void PhysicsWorld::build(Scene& scene) {
    impl_->bodies.clear(); impl_->index.clear(); impl_->prevTriggers.clear(); events_.clear();
    float minDim = 1e30f;
    for (GameObject* g : scene.traverse()) {
        if (!g->activeInHierarchy()) continue;
        auto* box = g->getComponent<BoxCollider>(); auto* sph = g->getComponent<SphereCollider>();
        auto* cap = g->getComponent<CapsuleCollider>(); auto* rb = g->getComponent<Rigidbody>();
        if (!box && !sph && !cap && !rb) continue;
        Mat4 M = g->worldMatrix(); Vec3 wp, ws; Quat wr; M.decompose(wp, wr, ws);
        ws = {std::fabs(ws.x), std::fabs(ws.y), std::fabs(ws.z)};
        Body b; b.obj = g; b.id = g->id(); b.pos = wp; b.rot = wr;
        b.parentInv = Mat4();
        if (g->parent()) { Mat4 inv; if (g->parent()->worldMatrix().inverse(inv)) b.parentInv = inv; }
        auto offsetOf = [&](const Vec3& c) { return M.transformPoint(c) - wp; };
        if (box) {
            Shape s; s.type = ShapeType::Box; s.offset = offsetOf(box->center); s.trigger = box->isTrigger;
            s.half = {0.5f * box->size.x * ws.x, 0.5f * box->size.y * ws.y, 0.5f * box->size.z * ws.z};
            if (s.half.x > 0 && s.half.y > 0 && s.half.z > 0) { b.shapes.push_back(s); minDim = std::min(minDim, std::min(s.half.x, std::min(s.half.y, s.half.z))); }
        }
        if (sph) {
            Shape s; s.type = ShapeType::Sphere; s.offset = offsetOf(sph->center); s.trigger = sph->isTrigger;
            s.radius = sph->radius * std::max(ws.x, std::max(ws.y, ws.z));
            b.shapes.push_back(s); minDim = std::min(minDim, s.radius);
        }
        if (cap) {
            Shape s; s.type = ShapeType::Capsule; s.offset = offsetOf(cap->center); s.trigger = cap->isTrigger;
            s.radius = cap->radius * std::max(ws.x, ws.z);
            s.halfSeg = std::max(0.0f, cap->height * ws.y * 0.5f - s.radius);
            b.shapes.push_back(s); minDim = std::min(minDim, s.radius);
        }
        if (rb) {
            b.kinematic = rb->isKinematic; b.dynamic = !rb->isKinematic; b.gravity = rb->useGravity; b.drag = rb->drag;
            b.invMass = b.dynamic ? 1.0f / std::max(rb->mass, 1e-4f) : 0.0f;
        }
        if (b.shapes.empty() && !b.dynamic && !b.kinematic) continue;
        impl_->index[b.id] = impl_->bodies.size();
        impl_->bodies.push_back(std::move(b));
    }
    impl_->minDim = minDim < 1e29f ? minDim : 0.5f;
}

bool PhysicsWorld::step(float dt) {
    if (!(dt > 0.0f) || !std::isfinite(dt) || dt > 0.25f) return false;
    int n = impl_->substepsFor(dt, settings_.gravity);
    float h = dt / static_cast<float>(n);
    for (int i = 0; i < n; ++i) impl_->substep(h, settings_);
    for (auto& b : impl_->bodies)   // حماية: لا قيم غير منتهية
        if (!finite3(b.pos) || !finite3(b.vel)) { b.vel = Vec3(); if (!finite3(b.pos)) b.pos = b.obj->worldMatrix().transformPoint({0, 0, 0}); }
    // أحداث الـTriggers
    std::set<std::pair<int, int>> cur; std::vector<Impl::Contact> unused;
    impl_->gather(unused, true, &cur);
    events_.clear();
    auto push = [&](const std::pair<int, int>& p, TriggerEvent::Kind k) {
        events_.push_back({impl_->bodies[p.first].id, impl_->bodies[p.second].id, k});
    };
    for (auto& p : cur) push(p, impl_->prevTriggers.count(p) ? TriggerEvent::Stay : TriggerEvent::Enter);
    for (auto& p : impl_->prevTriggers) if (!cur.count(p)) push(p, TriggerEvent::Exit);
    impl_->prevTriggers = std::move(cur);
    return true;
}

void PhysicsWorld::writeBack() {
    for (auto& b : impl_->bodies) {
        if (!b.dynamic && !b.kinematic) continue;
        b.obj->transform.position = b.parentInv.transformPoint(b.pos);
    }
}

bool PhysicsWorld::raycast(const Vec3& origin, const Vec3& dirIn, float maxDistance, RaycastHit& out, bool includeTriggers) const {
    float dl = dirIn.length();
    if (!(dl > 1e-9f) || !(maxDistance > 0)) return false;
    Vec3 d = dirIn * (1.0f / dl);
    float bestT = maxDistance; bool found = false;
    for (auto& b : impl_->bodies)
        for (auto& s : b.shapes) {
            if (s.trigger && !includeTriggers) continue;
            WShape w = worldShape(b, s); float t = 0; Vec3 nrm;
            bool hit = false;
            if (w.t == ShapeType::Sphere) {
                if (raySphere(origin, d, w.c, w.r, t)) { hit = true; nrm = (origin + d * t - w.c).normalized(); }
            } else if (w.t == ShapeType::Box) {
                Quat inv = w.q.inverse(); Vec3 lo = inv.rotate(origin - w.c), ld = inv.rotate(d);
                float tmin = 0, tmax = 1e30f; int axis = -1; float sgn = 1; bool miss = false;
                for (int i = 0; i < 3 && !miss; ++i) {
                    float o = hf(lo, i), dd = hf(ld, i), hh = hf(w.half, i);
                    if (std::fabs(dd) < 1e-9f) { if (o < -hh || o > hh) miss = true; continue; }
                    float t1 = (-hh - o) / dd, t2 = (hh - o) / dd, sg = -1;
                    if (t1 > t2) { std::swap(t1, t2); sg = 1; }
                    if (t1 > tmin) { tmin = t1; axis = i; sgn = sg; }
                    tmax = std::min(tmax, t2);
                    if (tmin > tmax) miss = true;
                }
                if (!miss && axis >= 0) { hit = true; t = tmin; nrm = w.q.rotate(unitAxis(axis)) * sgn; }
            } else {
                Vec3 p0 = w.c - w.axis * w.hs, p1 = w.c + w.axis * w.hs;
                float best = 1e30f; Vec3 bn;
                float ts;
                if (raySphere(origin, d, p0, w.r, ts) && ts < best) { best = ts; bn = (origin + d * ts - p0).normalized(); }
                if (raySphere(origin, d, p1, w.r, ts) && ts < best) { best = ts; bn = (origin + d * ts - p1).normalized(); }
                Vec3 m = origin - w.c;
                Vec3 dperp = d - w.axis * d.dot(w.axis), mperp = m - w.axis * m.dot(w.axis);
                float a = dperp.dot(dperp);
                if (a > 1e-9f) {
                    float bq = mperp.dot(dperp), cq = mperp.dot(mperp) - w.r * w.r, disc = bq * bq - a * cq;
                    if (disc >= 0) {
                        float tc = (-bq - std::sqrt(disc)) / a;
                        if (tc >= 0 && tc < best) {
                            Vec3 p = origin + d * tc; float along = (p - w.c).dot(w.axis);
                            if (along >= -w.hs && along <= w.hs) { best = tc; bn = (p - (w.c + w.axis * along)).normalized(); }
                        }
                    }
                }
                if (best < 1e29f) { hit = true; t = best; nrm = bn; }
            }
            if (hit && t >= 0 && t <= bestT) {
                bestT = t; found = true;
                out.object = b.obj; out.distance = t; out.point = origin + d * t; out.normal = nrm;
            }
        }
    return found;
}

Vec3 PhysicsWorld::positionOf(const Guid& id) const {
    auto it = impl_->index.find(id); return it == impl_->index.end() ? Vec3() : impl_->bodies[it->second].pos;
}
Vec3 PhysicsWorld::velocityOf(const Guid& id) const {
    auto it = impl_->index.find(id); return it == impl_->index.end() ? Vec3() : impl_->bodies[it->second].vel;
}
bool PhysicsWorld::setVelocity(const Guid& id, const Vec3& v) {
    auto it = impl_->index.find(id);
    if (it == impl_->index.end() || !finite3(v)) return false;
    impl_->bodies[it->second].vel = v; return true;
}
size_t PhysicsWorld::bodyCount() const { return impl_->bodies.size(); }

}  // namespace hind
