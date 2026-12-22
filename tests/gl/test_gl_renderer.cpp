#include "../TestFramework.h"
#include "GlTestUtil.h"

using namespace hind;
using namespace hind::rmath;

#define NEED_GL() do { if (!glCtx().ok) { std::printf("    SKIP (%s)\n", glCtx().info.c_str()); return; } } while (0)
static const int W = 65, H = 65, CX = 32, CY = 32;

// كاميرا منظورية عند (0,0,3) تنظر نحو -z
static RenderFrame frontFrame() {
    RenderFrame f;
    f.view = lookAt({0, 0, 3}, {0, 0, 0}, {0, 1, 0});
    f.proj = perspective(60, 1.0f, 0.1f, 50.0f);
    f.cameraPos = {0, 0, 3};
    f.ambient = {0, 0, 0};
    f.clear[0] = f.clear[1] = f.clear[2] = 0; f.clear[3] = 1;
    return f;
}
struct Rig {
    GlRenderer r; uint32_t quad = 0, box = 0; std::string err;
    Rig() { if (!glCtx().ok) return; if (!r.init(&err)) { std::printf("    init failed: %s\n", err.c_str()); return; }
            quad = r.createMesh(makeQuad(1.0f)); box = r.createMesh(makeBox(0.5f)); }
};
static Vec3 renderCenter(Rig& rig, const RenderFrame& f, const std::vector<RenderObject>& o, RenderStats* st = nullptr) {
    RenderStats s = rig.r.render(f, o, W, H, 0);
    if (st) *st = s;
    return pxCol(readPixels(W, H), W, CX, CY);
}
static RenderLight dirLight(Vec3 travel, float intensity = 3.0f) {
    RenderLight l; l.kind = RenderLight::Directional; l.direction = travel; l.intensity = intensity; return l;
}

TEST(gl_context_and_init) {
    NEED_GL();
    std::printf("    GL: %s\n", glCtx().info.c_str());
    Rig rig; CHECK(rig.r.ready()); CHECK(rig.quad != 0); CHECK(rig.box != 0);
    CHECK_EQ((int)rig.r.meshCount(), 2);
    CHECK_EQ((int)glGetError(), (int)GL_NO_ERROR);
}
TEST(gl_empty_scene_shows_clear_color) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame(); f.clear[0] = 0.2f; f.clear[1] = 0.4f; f.clear[2] = 0.6f;
    Vec3 c = renderCenter(rig, f, {});
    CHECK(near3(c, {0.2f, 0.4f, 0.6f}, 1.5f / 255));
}
TEST(gl_invalid_mesh_rejected) {
    NEED_GL(); Rig rig; MeshData bad; bad.positions = {0, 0, 0}; bad.indices = {0, 0, 5};
    std::string e; CHECK_EQ(rig.r.createMesh(bad, &e), 0u); CHECK(!e.empty());
    MeshData empty; CHECK_EQ(rig.r.createMesh(empty, &e), 0u);
}
TEST(gl_directional_diffuse_matches_reference) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame();
    f.lights.push_back(dirLight({0, 0, -1}, 3.0f));
    RenderObject o; o.mesh = rig.quad; o.material.baseColor = {0.8f, 0.4f, 0.2f}; o.material.roughness = 0.9f;
    Vec3 got = renderCenter(rig, f, {o});
    Vec3 lin = pbr::shadeDirect({0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {3, 3, 3}, o.material.baseColor, 0, 0.9f);
    Vec3 want = display(lin);
    if (!near3(got, want)) dump("diffuse", got, want);
    CHECK(near3(got, want));
}
TEST(gl_metal_matches_reference_and_is_tinted) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame();
    f.lights.push_back(dirLight({0, 0, -1}, 0.5f));  // شدة منخفضة كي لا يشبع ACES الألوان
    RenderObject o; o.mesh = rig.quad; o.material.baseColor = {1.0f, 0.77f, 0.34f}; o.material.metallic = 1; o.material.roughness = 0.35f;
    Vec3 got = renderCenter(rig, f, {o});
    Vec3 want = display(pbr::shadeDirect({0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0.5f, 0.5f, 0.5f}, o.material.baseColor, 1, 0.35f));
    if (!near3(got, want)) dump("metal", got, want);
    CHECK(near3(got, want));
    CHECK(got.x > got.y && got.y > got.z);
}
TEST(gl_roughness_changes_highlight_like_reference) {
    NEED_GL(); Rig rig;
    // ضوء مائل 35° عن المحور وكاميرا على المحور → انعكاس خارج الذروة، ويعتمد على الخشونة
    Vec3 L = Vec3(0.5736f, 0, 0.8192f).normalized();
    RenderFrame f = frontFrame(); f.lights.push_back(dirLight(L * -1.0f, 4.0f));
    for (float rough : {0.15f, 0.5f, 0.9f}) {
        RenderObject o; o.mesh = rig.quad; o.material.baseColor = {0.9f, 0.9f, 0.9f}; o.material.metallic = 1; o.material.roughness = rough;
        Vec3 got = renderCenter(rig, f, {o});
        Vec3 want = display(pbr::shadeDirect({0, 0, 1}, {0, 0, 1}, L, {4, 4, 4}, o.material.baseColor, 1, rough));
        if (!near3(got, want)) dump("rough", got, want);
        CHECK(near3(got, want));
    }
}
TEST(gl_ambient_and_emission_added) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame(); f.ambient = {0.2f, 0.2f, 0.2f};
    RenderObject o; o.mesh = rig.quad; o.material.baseColor = {0.5f, 0.5f, 0.5f}; o.material.emission = {0.1f, 0.0f, 0.3f};
    Vec3 got = renderCenter(rig, f, {o});
    Vec3 want = display({0.2f * 0.5f + 0.1f, 0.2f * 0.5f, 0.2f * 0.5f + 0.3f});
    if (!near3(got, want)) dump("ambient", got, want);
    CHECK(near3(got, want));
}
TEST(gl_point_light_attenuation_matches_reference) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame();
    RenderLight l; l.kind = RenderLight::Point; l.position = {0, 0, 2}; l.intensity = 8; l.range = 6; f.lights.push_back(l);
    RenderObject o; o.mesh = rig.quad; o.material.baseColor = {0.7f, 0.7f, 0.7f}; o.material.roughness = 0.8f;
    Vec3 got = renderCenter(rig, f, {o});
    float d = 2.0f, x = d / 6.0f, win = std::fmax(1 - x * x * x * x, 0); win *= win;
    float att = win / std::fmax(d * d, 0.01f);
    Vec3 want = display(pbr::shadeDirect({0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {8 * att, 8 * att, 8 * att}, o.material.baseColor, 0, 0.8f));
    if (!near3(got, want)) dump("point", got, want);
    CHECK(near3(got, want));
    f.lights[0].position = {0, 0, 7};  // خارج المدى (المسافة 7 > 6)
    Vec3 off = renderCenter(rig, f, {o});
    CHECK(off.x < 0.02f);
}
TEST(gl_spot_light_cone) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame();
    RenderLight l; l.kind = RenderLight::Spot; l.position = {0, 0, 2}; l.direction = {0, 0, -1}; l.intensity = 20; l.range = 20; l.spotAngleDeg = 30;
    f.lights.push_back(l);
    RenderObject o; o.mesh = rig.quad; o.world = Mat4::trs({0, 0, 0}, Quat(), {6, 6, 1}); o.material.roughness = 1;
    RenderStats st; rig.r.render(f, {o}, W, H, 0);
    auto px = readPixels(W, H);
    Vec3 center = pxCol(px, W, CX, CY);
    Vec3 edge = pxCol(px, W, 4, CY);  // بعيد جداً عن المخروط
    CHECK(center.x > 0.2f);
    CHECK(edge.x < 0.02f);
}
TEST(gl_depth_test_ignores_draw_order) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame(); f.lights.push_back(dirLight({0, 0, -1}, 3));
    RenderObject nearQ, farQ; nearQ.mesh = farQ.mesh = rig.quad;
    nearQ.material.baseColor = {1, 0, 0}; farQ.material.baseColor = {0, 0, 1};
    nearQ.world = Mat4::trs({0, 0, 1}, Quat(), {1, 1, 1}); farQ.world = Mat4::trs({0, 0, -1}, Quat(), {1, 1, 1});
    Vec3 a = renderCenter(rig, f, {nearQ, farQ});
    Vec3 b = renderCenter(rig, f, {farQ, nearQ});
    CHECK(a.x > 0.3f && a.z < 0.05f);
    CHECK(b.x > 0.3f && b.z < 0.05f);
}
TEST(gl_backface_culled_unless_double_sided) {
    NEED_GL(); Rig rig; uint32_t back = rig.r.createMesh(makeQuad(1.0f, true));
    RenderFrame f = frontFrame(); f.ambient = {0.5f, 0.5f, 0.5f};
    RenderObject o; o.mesh = back;
    Vec3 hidden = renderCenter(rig, f, {o});
    CHECK(hidden.x < 0.01f);
    o.material.doubleSided = true;
    Vec3 shown = renderCenter(rig, f, {o});
    CHECK(shown.x > 0.1f);
}
TEST(gl_transparency_blend_and_sorting) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame(); f.ambient = {1, 1, 1};
    RenderObject bg; bg.mesh = rig.quad; bg.world = Mat4::trs({0, 0, -2}, Quat(), {3, 3, 1}); bg.material.baseColor = {0, 0, 1};
    RenderObject red, green; red.mesh = green.mesh = rig.quad;
    red.material.baseColor = {1, 0, 0}; red.material.alpha = 0.5f; red.world = Mat4::trs({0, 0, 0.5f}, Quat(), {1, 1, 1});
    green.material.baseColor = {0, 1, 0}; green.material.alpha = 0.5f; green.world = Mat4::trs({0, 0, -1}, Quat(), {1, 1, 1});
    Vec3 dBg = display({0, 0, 1}), dRed = display({1, 0, 0}), dGreen = display({0, 1, 0});
    // الترتيب الصحيح: الخلفية ← أخضر (أبعد) ← أحمر (أقرب)
    Vec3 e1 = dBg * 0.5f + dGreen * 0.5f; Vec3 want = e1 * 0.5f + dRed * 0.5f;
    Vec3 a = renderCenter(rig, f, {bg, red, green});  // مقدّم بترتيب خاطئ عمداً
    Vec3 b = renderCenter(rig, f, {green, bg, red});
    if (!near3(a, want)) dump("blend a", a, want);
    CHECK(near3(a, want)); CHECK(near3(b, want));
}
TEST(gl_texture_modulates_base_color_srgb) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame(); f.ambient = {1, 1, 1};
    uint8_t px[4] = {200, 100, 50, 255};
    uint32_t tex = rig.r.createTexture(px, 1, 1, true, false); CHECK(tex != 0);
    RenderObject o; o.mesh = rig.quad; o.material.baseColor = {1, 1, 1}; o.material.baseColorTexture = tex;
    Vec3 got = renderCenter(rig, f, {o});
    Vec3 want = display({pbr::srgbToLinear(200 / 255.f), pbr::srgbToLinear(100 / 255.f), pbr::srgbToLinear(50 / 255.f)});
    if (!near3(got, want)) dump("tex", got, want);
    CHECK(near3(got, want));
    rig.r.destroyTexture(tex);
}
TEST(gl_frustum_culling_stats) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame();
    RenderObject in, out1, out2; in.mesh = out1.mesh = out2.mesh = rig.quad;
    out1.world = Mat4::trs({200, 0, 0}, Quat(), {1, 1, 1});
    out2.world = Mat4::trs({0, 0, 20}, Quat(), {1, 1, 1});  // خلف الكاميرا
    RenderStats st; renderCenter(rig, f, {in, out1, out2}, &st);
    CHECK_EQ(st.submitted, 3); CHECK_EQ(st.culled, 2); CHECK_EQ(st.drawn, 1);
}
TEST(gl_directional_shadow_darkens_occluded_floor) {
    NEED_GL(); Rig rig;
    // كاميرا علوية متعامدة تنظر للأرض؛ ضوء مائل 45° نحو -x. الصندوق (ملقٍ للظل فقط) عند ارتفاع 1.
    RenderFrame f; f.ambient = {0, 0, 0}; f.clear[0] = f.clear[1] = f.clear[2] = 0; f.clear[3] = 1;
    f.view = lookAt({0, 6, 0}, {0, 0, 0}, {0, 0, -1});
    f.proj = ortho(-3, 3, -3, 3, 0.1f, 20); f.cameraPos = {0, 6, 0};
    RenderLight l = dirLight(Vec3(-1, -1, 0).normalized(), 4); l.castShadows = true; f.lights.push_back(l);
    f.shadowMapSize = 1024;
    uint32_t floorMesh = rig.r.createMesh(makeQuad(3.0f));
    RenderObject floor; floor.mesh = floorMesh; floor.world = Mat4::trs({0, 0, 0}, Quat::fromAxisAngle({1, 0, 0}, -kPi / 2), {1, 1, 1});
    floor.material.roughness = 1; floor.castShadows = false;
    RenderObject occ; occ.mesh = rig.box; occ.world = Mat4::trs({0, 1.0f, 0}, Quat(), {1, 1, 1}); occ.shadowOnly = true;
    RenderStats st = rig.r.render(f, {floor, occ}, W, H, 0);
    CHECK(st.shadowPass);
    auto px = readPixels(W, H);
    // الإسقاط: الظل يقع عند x≈+1 (الضوء يسير نحو -x فيزاح الظل نحو -x... نفحص الجهتين)
    // عالم→بكسل: x∈[-3,3] ↔ 0..65 ؛ z∈[-3,3] ↔ الصف (كاميرا up=-z: z=-3 أعلى)
    auto at = [&](float x) { return pxCol(px, W, (int)((x + 3) / 6 * W), CY); };
    Vec3 lit = at(-2.5f), shadow = at(-1.0f);   // الضوء يسير نحو -x ⇒ الظل عند x≈-1 (مركز الصندوق 0 − ارتفاع 1)
    std::printf("    lit %.3f shadow %.3f\n", lit.x, shadow.x);
    CHECK(lit.x > 0.25f);
    CHECK(shadow.x < 0.05f);
    // خارج مسار الظل في z لا يتأثر
    Vec3 farZ = pxCol(px, W, (int)((-1.0f + 3) / 6 * W), 4);
    CHECK(farZ.x > 0.25f);
}
TEST(gl_no_gl_errors_after_frames) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame(); f.lights.push_back(dirLight({0, 0, -1}));
    RenderObject o; o.mesh = rig.quad; for (int i = 0; i < 3; ++i) renderCenter(rig, f, {o});
    CHECK_EQ((int)glGetError(), (int)GL_NO_ERROR);
}
TEST(gl_fresnel_at_grazing_view_matches_reference) {
    NEED_GL(); Rig rig;
    // عين مائلة 64° عن الناظم وضوء متماثل ⇒ H = N وH·V ≈ 0.44 فيكون فرينل مؤثراً
    Vec3 V = Vec3(0.9f, 0, 0.4359f).normalized(), L = Vec3(-0.9f, 0, 0.4359f).normalized();
    RenderFrame f; f.ambient = {0, 0, 0}; f.clear[0] = f.clear[1] = f.clear[2] = 0; f.clear[3] = 1;
    Vec3 eye = V * 3.0f;
    f.view = lookAt(eye, {0, 0, 0}, {0, 1, 0}); f.proj = perspective(60, 1.0f, 0.1f, 50.0f); f.cameraPos = eye;
    f.lights.push_back(dirLight(L * -1.0f, 0.3f));
    RenderObject o; o.mesh = rig.quad; o.material.baseColor = {0.5f, 0.5f, 0.5f}; o.material.roughness = 0.3f;
    o.material.doubleSided = true;
    Vec3 got = renderCenter(rig, f, {o});
    Vec3 want = display(pbr::shadeDirect({0, 0, 1}, V, L, {0.3f, 0.3f, 0.3f}, o.material.baseColor, 0, 0.3f));
    if (!near3(got, want, 2.0f / 255)) dump("fresnel", got, want);
    CHECK(near3(got, want, 2.0f / 255));
}
TEST(gl_mirrored_transform_still_visible) {
    NEED_GL(); Rig rig; RenderFrame f = frontFrame(); f.ambient = {0.5f, 0.5f, 0.5f};
    RenderObject o; o.mesh = rig.quad; o.world = Mat4::trs({0, 0, 0}, Quat(), {-1, 1, 1});  // انعكاس: det<0
    CHECK(renderCenter(rig, f, {o}).x > 0.1f);
}
