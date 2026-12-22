#pragma once
// رياضيات العرض: OpenGL، يد يمنى، عمق NDC في [-1,1]، مصفوفات بترتيب الأعمدة (Mat4).
#include <cmath>

#include "hind/Math.h"

namespace hind {
namespace rmath {

inline Mat4 zeroMat() { Mat4 r; for (float& v : r.m) v = 0; return r; }

inline Mat4 perspective(float fovYDeg, float aspect, float zn, float zf) {
    Mat4 r = zeroMat();
    float f = 1.0f / std::tan(fovYDeg * kDeg2Rad * 0.5f);
    r.m[0] = f / aspect; r.m[5] = f;
    r.m[10] = (zf + zn) / (zn - zf); r.m[11] = -1; r.m[14] = 2 * zf * zn / (zn - zf);
    return r;
}
inline Mat4 ortho(float l, float r_, float b, float t, float zn, float zf) {
    Mat4 r = zeroMat();
    r.m[0] = 2 / (r_ - l); r.m[5] = 2 / (t - b); r.m[10] = -2 / (zf - zn); r.m[15] = 1;
    r.m[12] = -(r_ + l) / (r_ - l); r.m[13] = -(t + b) / (t - b); r.m[14] = -(zf + zn) / (zf - zn);
    return r;
}
// آمنة عندما يكون الاتجاه موازياً لـ up
inline Mat4 lookAt(const Vec3& eye, const Vec3& target, Vec3 up) {
    Vec3 f = (target - eye).normalized();
    if (std::fabs(f.dot(up.normalized())) > 0.999f) up = std::fabs(f.y) > 0.9f ? Vec3(1, 0, 0) : Vec3(0, 1, 0);
    Vec3 s = f.cross(up).normalized(), u = s.cross(f);
    Mat4 r = zeroMat();
    r.m[0] = s.x;  r.m[4] = s.y;  r.m[8] = s.z;   r.m[12] = -s.dot(eye);
    r.m[1] = u.x;  r.m[5] = u.y;  r.m[9] = u.z;   r.m[13] = -u.dot(eye);
    r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z; r.m[14] = f.dot(eye);
    r.m[15] = 1;
    return r;
}
// ضرب نقطة وقسمة المنظور؛ wOut تعيد w قبل القسمة
inline Vec3 project(const Mat4& m, const Vec3& p, float* wOut = nullptr) {
    float x = m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12];
    float y = m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13];
    float z = m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14];
    float w = m.m[3] * p.x + m.m[7] * p.y + m.m[11] * p.z + m.m[15];
    if (wOut) *wOut = w;
    float iw = std::fabs(w) > 1e-20f ? 1.0f / w : 0.0f;
    return {x * iw, y * iw, z * iw};
}
// معكوس منقول للجزء 3x3 (ترتيب الأعمدة)؛ هوية إن كانت المصفوفة منحلّة
inline void normalMatrix(const Mat4& w, float out[9]) {
    const float* a = w.m;
    float c00 = a[5] * a[10] - a[9] * a[6], c01 = a[8] * a[6] - a[4] * a[10], c02 = a[4] * a[9] - a[8] * a[5];
    float det = a[0] * c00 + a[1] * c01 + a[2] * c02;
    if (!(std::fabs(det) > 1e-18f)) { for (int i = 0; i < 9; ++i) out[i] = (i % 4 == 0) ? 1.0f : 0.0f; return; }
    float id = 1.0f / det;
    out[0] = c00 * id; out[1] = c01 * id; out[2] = c02 * id;
    out[3] = (a[9] * a[2] - a[1] * a[10]) * id; out[4] = (a[0] * a[10] - a[8] * a[2]) * id; out[5] = (a[8] * a[1] - a[0] * a[9]) * id;
    out[6] = (a[1] * a[6] - a[5] * a[2]) * id; out[7] = (a[4] * a[2] - a[0] * a[6]) * id; out[8] = (a[0] * a[5] - a[4] * a[1]) * id;
}

// مصفوفة ظل لضوء اتجاهي تحيط بالنقاط (كرة محيطة ثابتة الحجم + التصاق بالـtexel لمنع الاهتزاز)
inline Mat4 fitDirectionalShadow(const Vec3& lightDir, const Vec3* pts, int n, int mapSize) {
    if (!pts || n <= 0 || mapSize <= 0) return Mat4();
    Vec3 mn = pts[0], mx = pts[0];
    for (int i = 1; i < n; ++i) {
        mn = {std::fmin(mn.x, pts[i].x), std::fmin(mn.y, pts[i].y), std::fmin(mn.z, pts[i].z)};
        mx = {std::fmax(mx.x, pts[i].x), std::fmax(mx.y, pts[i].y), std::fmax(mx.z, pts[i].z)};
    }
    Vec3 c = (mn + mx) * 0.5f;
    float radius = std::fmax((mx - c).length(), 0.01f);
    radius = std::ceil(radius * 16.0f) / 16.0f;  // ثبات الحجم أمام اهتزاز الفاصلة العائمة
    Vec3 d = lightDir.normalized();
    if (d.length() < 0.5f) d = {0, -1, 0};
    // مصفوفة عرض ثابتة (لا تتبع المركز) كي لا تتغير إلا بخطوات texel كاملة
    Mat4 view = lookAt(d * -1.0f, {0, 0, 0}, {0, 1, 0});
    float texel = 2 * radius / (float)mapSize;
    Vec3 cl = project(view, c);  // المركز في فضاء الضوء
    auto snap = [&](float v) { return std::round(v / texel) * texel; };
    float cx = snap(cl.x), cy = snap(cl.y), dist = snap(-cl.z);
    Mat4 proj = ortho(cx - radius, cx + radius, cy - radius, cy + radius, dist - 2 * radius, dist + 2 * radius);
    return proj * view;
}

}  // namespace rmath
}  // namespace hind
