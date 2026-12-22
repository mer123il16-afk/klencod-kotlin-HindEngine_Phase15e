#include "hind/editor/Gizmo.h"

#include <algorithm>
#include <string>

namespace hind {

const char* toolName(Tool t) {
    switch (t) { case Tool::Move: return "move"; case Tool::Rotate: return "rotate"; case Tool::Scale: return "scale"; default: return "none"; }
}
Tool toolFromName(const std::string& n) {
    if (n == "move") return Tool::Move;
    if (n == "rotate") return Tool::Rotate;
    if (n == "scale") return Tool::Scale;
    return Tool::None;
}

namespace {
// أقرب نقطتين بين المحور (P0+s*u) والشعاع (Q0+t*v). false إن كانا متوازيين.
bool closestAxisRay(const Vec3& p0, const Vec3& u, const Ray& ray, float& s, float& t, float& dist) {
    Vec3 w0 = p0 - ray.origin;
    float a = u.dot(u), b = u.dot(ray.dir), c = ray.dir.dot(ray.dir);
    float d = u.dot(w0), e = ray.dir.dot(w0);
    float den = a * c - b * b;
    if (std::fabs(den) < 1e-6f) return false;
    s = (b * e - c * d) / den;
    t = (a * e - b * d) / den;
    dist = ((p0 + u * s) - (ray.origin + ray.dir * t)).length();
    return true;
}

bool rayPlane(const Vec3& origin, const Vec3& normal, const Ray& ray, Vec3& hit) {
    float den = normal.dot(ray.dir);
    if (std::fabs(den) < 1e-6f) return false;
    float t = normal.dot(origin - ray.origin) / den;
    if (t < 0) return false;
    hit = ray.origin + ray.dir * t;
    return true;
}
}  // namespace

Axis Gizmo::hitTest(Tool tool, const GizmoFrame& f, const Ray& ray, float tol) {
    if (tool == Tool::None) return Axis::None;
    Axis best = Axis::None;
    float bestT = 1e30f;
    for (int i = 0; i < 3; ++i) {
        if (tool == Tool::Rotate) {
            Vec3 hit;
            if (!rayPlane(f.origin, f.axes[i], ray, hit)) continue;
            float r = (hit - f.origin).length();
            if (std::fabs(r - f.size) < tol) {
                float t = (hit - ray.origin).length();
                if (t < bestT) { bestT = t; best = static_cast<Axis>(i); }
            }
        } else {
            float s, t, dist;
            if (!closestAxisRay(f.origin, f.axes[i], ray, s, t, dist)) continue;
            if (t > 0 && s >= 0 && s <= f.size * 1.15f && dist < tol && t < bestT) { bestT = t; best = static_cast<Axis>(i); }
        }
    }
    return best;
}

bool Gizmo::begin(Tool tool, Axis axis, const GizmoFrame& f, const Ray& ray) {
    if (tool == Tool::None || axis == Axis::None) return false;
    int i = static_cast<int>(axis);
    if (tool == Tool::Rotate) {
        Vec3 hit;
        if (!rayPlane(f.origin, f.axes[i], ray, hit)) return false;
        v0_ = (hit - f.origin).normalized();
        if (v0_.length() < 1e-6f) return false;
    } else {
        float s, t, dist;
        if (!closestAxisRay(f.origin, f.axes[i], ray, s, t, dist)) return false;
        s0_ = s;
        if (tool == Tool::Scale && std::fabs(s0_) < f.size * 0.1f) s0_ = s0_ < 0 ? -f.size * 0.1f : f.size * 0.1f;
    }
    tool_ = tool; axis_ = axis; frame_ = f; active_ = true;
    return true;
}

bool Gizmo::update(const Ray& ray, float& value) const {
    if (!active_) return false;
    int i = static_cast<int>(axis_);
    if (tool_ == Tool::Rotate) {
        Vec3 hit;
        if (!rayPlane(frame_.origin, frame_.axes[i], ray, hit)) return false;
        Vec3 v1 = (hit - frame_.origin).normalized();
        if (v1.length() < 1e-6f) return false;
        value = std::atan2(frame_.axes[i].dot(v0_.cross(v1)), v0_.dot(v1)) * kRad2Deg;
        return true;
    }
    float s, t, dist;
    if (!closestAxisRay(frame_.origin, frame_.axes[i], ray, s, t, dist)) return false;
    value = (tool_ == Tool::Move) ? (s - s0_) : std::clamp(s / s0_, 0.01f, 100.0f);
    return true;
}

}  // namespace hind
