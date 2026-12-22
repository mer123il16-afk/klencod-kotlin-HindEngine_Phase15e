#include "hind/editor/EditorCamera.h"

#include <algorithm>

namespace hind {

Vec3 EditorCamera::position() const {
    float y = yawDeg * kDeg2Rad, p = pitchDeg * kDeg2Rad;
    return target + Vec3(std::cos(p) * std::sin(y), std::sin(p), std::cos(p) * std::cos(y)) * distance;
}
Vec3 EditorCamera::forward() const { return (target - position()).normalized(); }
Vec3 EditorCamera::right() const { return forward().cross({0, 1, 0}).normalized(); }
Vec3 EditorCamera::up() const { return right().cross(forward()).normalized(); }

void EditorCamera::orbit(float dx, float dy) {
    yawDeg -= dx * 0.4f;
    pitchDeg = std::clamp(pitchDeg + dy * 0.4f, -89.0f, 89.0f);
}

void EditorCamera::pan(float dx, float dy, float vh) {
    if (vh < 1) vh = 1;
    float scale = 2 * distance * std::tan(fovDeg * kDeg2Rad * 0.5f) / vh;
    target = target - right() * (dx * scale) + up() * (dy * scale);
}

void EditorCamera::zoom(float scale) {
    if (!(scale > 0.01f)) return;
    distance = std::clamp(distance / scale, 0.2f, 100000.0f);
}

void EditorCamera::focus(const Vec3& p, float radius) {
    target = p;
    float r = std::max(radius, 0.25f);
    distance = std::clamp(r / std::tan(fovDeg * kDeg2Rad * 0.5f) * 1.6f, 1.0f, 100000.0f);
}

bool EditorCamera::project(const Vec3& p, float w, float h, float& sx, float& sy) const {
    Vec3 rel = p - position();
    float z = rel.dot(forward());
    if (z < nearPlane) return false;
    float t = std::tan(fovDeg * kDeg2Rad * 0.5f);
    float aspect = w / (h > 0 ? h : 1);
    float nx = rel.dot(right()) / (z * t * aspect);
    float ny = rel.dot(up()) / (z * t);
    sx = (nx + 1) * 0.5f * w;
    sy = (1 - ny) * 0.5f * h;
    return true;
}

Ray EditorCamera::screenRay(float sx, float sy, float w, float h) const {
    float t = std::tan(fovDeg * kDeg2Rad * 0.5f);
    float aspect = w / (h > 0 ? h : 1);
    float nx = 2 * sx / (w > 0 ? w : 1) - 1, ny = 1 - 2 * sy / (h > 0 ? h : 1);
    Vec3 d = forward() + right() * (nx * t * aspect) + up() * (ny * t);
    return {position(), d.normalized()};
}

Mat4 EditorCamera::viewMatrix() const {
    Vec3 eye = position(), f = forward(), s = right(), u = up();
    Mat4 m;
    m.m[0] = s.x; m.m[4] = s.y; m.m[8] = s.z;
    m.m[1] = u.x; m.m[5] = u.y; m.m[9] = u.z;
    m.m[2] = -f.x; m.m[6] = -f.y; m.m[10] = -f.z;
    m.m[12] = -s.dot(eye); m.m[13] = -u.dot(eye); m.m[14] = f.dot(eye);
    return m;
}

Mat4 EditorCamera::projectionMatrix(float aspect) const {
    float f = 1.0f / std::tan(fovDeg * kDeg2Rad * 0.5f);
    Mat4 m;
    for (int i = 0; i < 16; ++i) m.m[i] = 0;
    m.m[0] = f / aspect; m.m[5] = f;
    m.m[10] = (farPlane + nearPlane) / (nearPlane - farPlane);
    m.m[11] = -1;
    m.m[14] = 2 * farPlane * nearPlane / (nearPlane - farPlane);
    return m;
}

}  // namespace hind
