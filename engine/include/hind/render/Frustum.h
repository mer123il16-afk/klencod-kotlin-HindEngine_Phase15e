#pragma once
// مخروط الرؤية من مصفوفة view-projection (Gribb–Hartmann). المستويات تشير للداخل.
#include <cmath>

#include "hind/Math.h"

namespace hind {

struct Frustum {
    float p[6][4];  // a,b,c,d

    static Frustum fromViewProj(const Mat4& vp) {
        const float* m = vp.m;
        auto row = [&](int r, int c) { return m[c * 4 + r]; };
        Frustum f;
        for (int c = 0; c < 4; ++c) {
            f.p[0][c] = row(3, c) + row(0, c);  // left
            f.p[1][c] = row(3, c) - row(0, c);  // right
            f.p[2][c] = row(3, c) + row(1, c);  // bottom
            f.p[3][c] = row(3, c) - row(1, c);  // top
            f.p[4][c] = row(3, c) + row(2, c);  // near
            f.p[5][c] = row(3, c) - row(2, c);  // far
        }
        for (auto& pl : f.p) {
            float l = std::sqrt(pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]);
            if (l > 1e-12f) for (float& v : pl) v /= l;
        }
        return f;
    }
    bool intersectsSphere(const Vec3& c, float r) const {
        for (auto& pl : p)
            if (pl[0] * c.x + pl[1] * c.y + pl[2] * c.z + pl[3] < -r) return false;
        return true;
    }
    bool intersectsAabb(const Vec3& mn, const Vec3& mx) const {
        for (auto& pl : p) {
            // أقرب رأس للاتجاه الموجب للمستوى
            float x = pl[0] >= 0 ? mx.x : mn.x, y = pl[1] >= 0 ? mx.y : mn.y, z = pl[2] >= 0 ? mx.z : mn.z;
            if (pl[0] * x + pl[1] * y + pl[2] * z + pl[3] < 0) return false;
        }
        return true;
    }
};

}  // namespace hind
