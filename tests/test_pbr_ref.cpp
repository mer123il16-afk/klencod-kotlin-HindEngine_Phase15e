#include "TestFramework.h"
#include "hind/render/PbrRef.h"

using namespace hind;
using namespace hind::pbr;

TEST(pbr_srgb_roundtrip_and_known_values) {
    CHECK_NEAR(linearToSrgb(0.0f), 0.0, 1e-6);
    CHECK_NEAR(linearToSrgb(1.0f), 1.0, 1e-5);
    CHECK_NEAR(linearToSrgb(0.18f), 0.4614, 1e-3);  // رمادي 18% ≈ 117.7/255
    for (float v : {0.0f, 0.001f, 0.1f, 0.5f, 0.9f, 1.0f}) CHECK_NEAR(srgbToLinear(linearToSrgb(v)), v, 1e-4);
}
TEST(pbr_ggx_peak_value) {
    float a = 0.5f * 0.5f;
    CHECK_NEAR(distributionGGX(1.0f, 0.5f), 1.0 / (3.14159265358979 * a * a), 1e-3);
    CHECK(distributionGGX(0.5f, 0.5f) < distributionGGX(1.0f, 0.5f));
}
TEST(pbr_fresnel_endpoints) {
    Vec3 f0(0.04f, 0.5f, 1.0f);
    Vec3 a = fresnelSchlick(1.0f, f0), b = fresnelSchlick(0.0f, f0);
    CHECK_NEAR(a.x, 0.04, 1e-6); CHECK_NEAR(a.y, 0.5, 1e-6);
    CHECK_NEAR(b.x, 1.0, 1e-6); CHECK_NEAR(b.z, 1.0, 1e-6);
}
TEST(pbr_geometry_smith_range) {
    for (float r : {0.1f, 0.5f, 1.0f})
        for (float nv : {0.1f, 0.5f, 1.0f}) {
            float g = geometrySmith(nv, 0.7f, r);
            CHECK(g > 0 && g <= 1.0f);
        }
}
TEST(pbr_aces_properties) {
    CHECK_NEAR(acesTonemap(0.0f), 0.0, 1e-6);
    CHECK(acesTonemap(1.0f) < 1.0f && acesTonemap(1.0f) > 0.7f);
    CHECK(acesTonemap(100.0f) <= 1.0f);
    float prev = -1; for (float x = 0; x < 10; x += 0.25f) { float y = acesTonemap(x); CHECK(y >= prev); prev = y; }
}
TEST(pbr_black_metal_is_black_and_light_behind_is_black) {
    Vec3 N(0, 0, 1), V(0, 0, 1);
    Vec3 c = shadeDirect(N, V, {0, 0, 1}, {1, 1, 1}, {0, 0, 0}, 1.0f, 0.5f);
    CHECK_NEAR(c.x + c.y + c.z, 0.0, 1e-6);
    Vec3 d = shadeDirect(N, V, {0, 0, -1}, {1, 1, 1}, {1, 1, 1}, 0.0f, 0.5f);  // ضوء من الخلف
    CHECK_NEAR(d.x + d.y + d.z, 0.0, 1e-6);
}
TEST(pbr_rough_dielectric_is_mostly_lambert) {
    Vec3 N(0, 0, 1);
    Vec3 c = shadeDirect(N, N, N, {1, 1, 1}, {0.8f, 0.8f, 0.8f}, 0.0f, 1.0f);
    // diffuse = base/π·(1−F)·1 ≈ 0.8/π·0.96 ≈ 0.244 ؛ الانعكاسي صغير على خشونة 1
    CHECK(c.x > 0.22f && c.x < 0.30f);
}
TEST(pbr_metal_tints_specular_with_base) {
    Vec3 N(0, 0, 1);
    Vec3 c = shadeDirect(N, N, N, {1, 1, 1}, {1.0f, 0.5f, 0.1f}, 1.0f, 0.3f);
    CHECK(c.x > c.y && c.y > c.z);
}
TEST(pbr_smoother_surface_has_brighter_highlight_than_rougher) {
    Vec3 N(0, 0, 1);  // الضوء والعين على نفس المحور → ذروة انعكاسية
    Vec3 s = shadeDirect(N, N, N, {1, 1, 1}, {1, 1, 1}, 1.0f, 0.2f);
    Vec3 r = shadeDirect(N, N, N, {1, 1, 1}, {1, 1, 1}, 1.0f, 0.8f);
    CHECK(s.x > r.x);
}
TEST(pbr_no_nan_at_extremes) {
    Vec3 N(0, 0, 1);
    for (float rough : {0.0f, 1.0f}) for (float m : {0.0f, 1.0f}) {
        Vec3 c = shadeDirect(N, {1, 0, 0}, {0, 1, 0}, {5, 5, 5}, {1, 1, 1}, m, rough);
        CHECK(std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z));
    }
}
