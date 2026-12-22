#include "TestFramework.h"
#include "hind/render/RenderMath.h"
#include "hind/render/Frustum.h"

using namespace hind;
using namespace hind::rmath;

TEST(rm_perspective_maps_near_far_to_ndc) {
    Mat4 p = perspective(60, 2.0f, 0.1f, 100.0f);
    float w;
    Vec3 n = project(p, {0, 0, -0.1f}, &w);
    Vec3 f = project(p, {0, 0, -100.0f}, &w);
    CHECK_NEAR(n.z, -1.0, 1e-4);
    CHECK_NEAR(f.z, 1.0, 1e-4);
    CHECK_NEAR(w, 100.0, 1e-3);  // w = -z
}
TEST(rm_perspective_fov_edges) {
    Mat4 p = perspective(90, 1.0f, 0.1f, 100.0f);
    Vec3 e = project(p, {5, 5, -5}, nullptr);  // tan(45)=1 → حافة الشاشة
    CHECK_NEAR(e.x, 1.0, 1e-4);
    CHECK_NEAR(e.y, 1.0, 1e-4);
}
TEST(rm_ortho_maps_box_to_ndc) {
    Mat4 o = ortho(-2, 2, -1, 1, 0.5f, 10.5f);
    Vec3 a = project(o, {-2, -1, -0.5f});
    Vec3 b = project(o, {2, 1, -10.5f});
    CHECK_NEAR(a.x, -1, 1e-5); CHECK_NEAR(a.y, -1, 1e-5); CHECK_NEAR(a.z, -1, 1e-5);
    CHECK_NEAR(b.x, 1, 1e-5);  CHECK_NEAR(b.y, 1, 1e-5);  CHECK_NEAR(b.z, 1, 1e-5);
}
TEST(rm_lookat_places_target_on_minus_z) {
    Mat4 v = lookAt({0, 0, 5}, {0, 0, 0}, {0, 1, 0});
    Vec3 t = project(v, {0, 0, 0});
    CHECK_NEAR(t.x, 0, 1e-5); CHECK_NEAR(t.y, 0, 1e-5); CHECK_NEAR(t.z, -5, 1e-5);
}
TEST(rm_lookat_parallel_up_is_safe) {
    Mat4 v = lookAt({0, 5, 0}, {0, 0, 0}, {0, 1, 0});  // ينظر للأسفل مباشرة
    Vec3 t = project(v, {0, 0, 0});
    CHECK_NEAR(t.z, -5, 1e-4);
    for (float x : v.m) CHECK(std::isfinite(x));
}
TEST(rm_normal_matrix_nonuniform_scale) {
    Mat4 w = Mat4::trs({0, 0, 0}, Quat(), {2, 1, 1});
    float n[9]; normalMatrix(w, n);
    // ناظم (1,1,0) على سطح مقياس x×2 يجب أن يميل نحو y: (0.5,1,0)
    float x = n[0] * 1 + n[3] * 1, y = n[1] * 1 + n[4] * 1;
    CHECK_NEAR(x, 0.5, 1e-5); CHECK_NEAR(y, 1.0, 1e-5);
}
TEST(rm_normal_matrix_degenerate_is_identity) {
    Mat4 w = Mat4::trs({0, 0, 0}, Quat(), {0, 1, 1});
    float n[9]; normalMatrix(w, n);
    CHECK_NEAR(n[0], 1, 1e-6); CHECK_NEAR(n[4], 1, 1e-6); CHECK_NEAR(n[8], 1, 1e-6); CHECK_NEAR(n[1], 0, 1e-6);
}

// ---------- Frustum ----------
TEST(frustum_sphere_inside_outside) {
    Mat4 vp = perspective(60, 1.0f, 0.1f, 50.0f) * lookAt({0, 0, 0}, {0, 0, -1}, {0, 1, 0});
    Frustum f = Frustum::fromViewProj(vp);
    CHECK(f.intersectsSphere({0, 0, -10}, 1));
    CHECK(!f.intersectsSphere({0, 0, 10}, 1));     // خلف الكاميرا
    CHECK(!f.intersectsSphere({0, 0, -60}, 1));    // خلف far
    CHECK(!f.intersectsSphere({100, 0, -10}, 1));  // بعيد جانبياً
    CHECK(f.intersectsSphere({0, 0, -60}, 11));    // نصف قطر كبير يلمس far
}
TEST(frustum_aabb_straddling_plane_is_visible) {
    Mat4 vp = perspective(60, 1.0f, 0.1f, 50.0f) * lookAt({0, 0, 0}, {0, 0, -1}, {0, 1, 0});
    Frustum f = Frustum::fromViewProj(vp);
    CHECK(f.intersectsAabb({-100, -1, -12}, {100, 1, -8}));   // صندوق عريض يقطع الجوانب
    CHECK(!f.intersectsAabb({-1, -1, 5}, {1, 1, 9}));
    CHECK(!f.intersectsAabb({30, -1, -12}, {40, 1, -8}));
}
TEST(frustum_ortho) {
    Mat4 vp = ortho(-1, 1, -1, 1, 0.1f, 10) * lookAt({0, 0, 0}, {0, 0, -1}, {0, 1, 0});
    Frustum f = Frustum::fromViewProj(vp);
    CHECK(f.intersectsSphere({0, 0, -5}, 0.5f));
    CHECK(!f.intersectsSphere({3, 0, -5}, 0.5f));
}

// ---------- ملاءمة مصفوفة الظل ----------
TEST(shadow_fit_contains_all_points_in_ndc) {
    Vec3 pts[3] = {{-5, 0, -5}, {5, 3, 5}, {0, 1, 0}};
    Mat4 s = fitDirectionalShadow({0.3f, -1, 0.2f}, pts, 3, 1024);
    for (auto& p : pts) {
        Vec3 n = project(s, p);
        CHECK(n.x >= -1.0001f && n.x <= 1.0001f);
        CHECK(n.y >= -1.0001f && n.y <= 1.0001f);
        CHECK(n.z >= -1.0001f && n.z <= 1.0001f);
    }
}
TEST(shadow_fit_snaps_to_texels_when_translated) {
    // تحريك الكاميرا بأقل من texel لا يجب أن يغير مصفوفة الظل أكثر من texel واحد
    Vec3 a[2] = {{-5, 0, -5}, {5, 0, 5}};
    Vec3 b[2] = {{-5 + 0.001f, 0, -5}, {5 + 0.001f, 0, 5}};
    Mat4 sa = fitDirectionalShadow({0, -1, 0.1f}, a, 2, 512);
    Mat4 sb = fitDirectionalShadow({0, -1, 0.1f}, b, 2, 512);
    for (int i = 0; i < 16; ++i) CHECK_NEAR(sa.m[i], sb.m[i], 1e-6);
}
TEST(shadow_fit_empty_returns_identity) {
    Mat4 s = fitDirectionalShadow({0, -1, 0}, nullptr, 0, 512);
    for (int i = 0; i < 16; ++i) CHECK_NEAR(s.m[i], (i % 5 == 0) ? 1.0 : 0.0, 1e-9);
}
