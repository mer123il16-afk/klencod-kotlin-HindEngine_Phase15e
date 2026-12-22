#include <cmath>
#include <cstring>
#include "TestFramework.h"
#include "hind/Audio.h"
#include "hind/Particles.h"
#include "hind/UiLayout.h"
#include "hind/Terrain.h"
#include "hind/Navigation.h"
#include "hind/Component.h"
#include "hind/Scene.h"

using namespace hind;

namespace {
void put16(std::vector<uint8_t>& b, uint16_t v) { b.push_back(v & 255); b.push_back(v >> 8); }
void put32(std::vector<uint8_t>& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back((v >> (8 * i)) & 255); }
void tag(std::vector<uint8_t>& b, const char* t) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(t[i])); }
std::vector<uint8_t> wav16(int ch, int rate, const std::vector<int16_t>& s) {
    std::vector<uint8_t> b; tag(b, "RIFF"); put32(b, 36 + static_cast<uint32_t>(s.size()) * 2); tag(b, "WAVE");
    tag(b, "fmt "); put32(b, 16); put16(b, 1); put16(b, static_cast<uint16_t>(ch)); put32(b, rate); put32(b, rate * ch * 2); put16(b, static_cast<uint16_t>(ch * 2)); put16(b, 16);
    tag(b, "data"); put32(b, static_cast<uint32_t>(s.size()) * 2); for (int16_t v : s) put16(b, static_cast<uint16_t>(v)); return b;
}
std::shared_ptr<PcmClip> clipOf(int ch, int rate, std::vector<float> s) { auto c = std::make_shared<PcmClip>(); c->channels = ch; c->sampleRate = rate; c->samples = std::move(s); return c; }
}  // namespace

// ---------------- الصوت ----------------
TEST(audio_decode_wav16_mono_and_stereo) {
    PcmClip c; CHECK(decodeWav(wav16(1, 8000, {0, 16384, -16384, 32767}), c).ok);
    CHECK_EQ(c.channels, 1); CHECK_EQ(c.sampleRate, 8000); CHECK_EQ(c.frames(), 4u);
    CHECK_NEAR(c.samples[1], 0.5f, 0.001f); CHECK_NEAR(c.samples[2], -0.5f, 0.001f);
    PcmClip s; CHECK(decodeWav(wav16(2, 44100, {100, -100, 200, -200}), s).ok); CHECK_EQ(s.frames(), 2u);
}
TEST(audio_decode_rejects_garbage_truncated_and_huge) {
    PcmClip c;
    CHECK(!decodeWav({}, c).ok); CHECK(!decodeWav({'R', 'I', 'F', 'F', 0, 0, 0, 0}, c).ok);
    auto w = wav16(1, 8000, {1, 2, 3, 4}); w.resize(w.size() - 3); CHECK(!decodeWav(w, c).ok);          // data مبتور
    auto z = wav16(0, 8000, {1}); CHECK(!decodeWav(z, c).ok);                                           // قنوات صفر
    auto r = wav16(1, 0, {1}); CHECK(!decodeWav(r, c).ok);                                              // معدل صفر
    auto big = wav16(1, 8000, {1, 2}); big[40] = 0xFF; big[41] = 0xFF; big[42] = 0xFF; big[43] = 0x7F; CHECK(!decodeWav(big, c).ok);   // حجم data يتجاوز الملف
    std::vector<uint8_t> e8 = wav16(1, 8000, {0}); e8[34] = 8;                                          // عمق غير مدعوم مع كتلة 16 → يرفض
    CHECK(!decodeWav(e8, c).ok);
}
TEST(audio_mixer_gain_loop_and_finish) {
    AudioMixer m; auto c = clipOf(1, 100, {1, 1, 1, 1});
    int id = m.play(c, 0.5f, 0, false); CHECK(id > 0); CHECK_EQ(m.activeVoices(), 1u);
    std::vector<float> out(2 * 3, 0.f); m.render(out.data(), 3, 100);
    CHECK_NEAR(out[0], 0.5f, 0.01f); CHECK_NEAR(out[1], 0.5f, 0.01f);   // mono → كلا القناتين
    std::vector<float> out2(2 * 3, 0.f); m.render(out2.data(), 3, 100);   // يبقى إطار واحد ثم ينتهي
    CHECK_NEAR(out2[0], 0.5f, 0.01f); CHECK_NEAR(out2[2], 0.f, 0.001f); CHECK_EQ(m.activeVoices(), 0u);
    AudioMixer l; l.play(c, 1, 0, true); std::vector<float> o(2 * 10, 0.f); l.render(o.data(), 10, 100);
    CHECK_NEAR(o[2 * 9], 1.f, 0.01f); CHECK_EQ(l.activeVoices(), 1u);
}
TEST(audio_mixer_pan_master_clip_and_stop) {
    AudioMixer m; auto c = clipOf(1, 100, {1, 1});
    m.play(c, 1, -1, false); std::vector<float> o(4, 0); m.render(o.data(), 2, 100);
    CHECK(o[0] > 0.9f); CHECK_NEAR(o[1], 0.f, 0.01f);                   // pan=-1 → يسار فقط
    AudioMixer h; h.play(clipOf(1, 100, {1, 1}), 1, 0, false); h.play(clipOf(1, 100, {1, 1}), 1, 0, false);
    std::vector<float> o2(4, 0); h.render(o2.data(), 2, 100); CHECK(o2[0] <= 1.0f);   // قص (clipping) عند ±1
    AudioMixer s; int id = s.play(c, 1, 0, true); CHECK(s.stop(id)); CHECK(!s.stop(id)); CHECK_EQ(s.activeVoices(), 0u);
    AudioMixer g; g.setMasterGain(0.25f); g.play(c, 1, 0, false); std::vector<float> o3(4, 0); g.render(o3.data(), 2, 100); CHECK_NEAR(o3[0], 0.25f, 0.01f);
}
TEST(audio_mixer_resamples_and_limits_voices) {
    AudioMixer m; auto c = clipOf(1, 50, {1, 1, 1, 1});            // 50Hz → 100Hz يُضاعف الطول
    m.play(c, 1, 0, false); std::vector<float> o(2 * 10, 0); m.render(o.data(), 10, 100);
    CHECK_NEAR(o[2 * 6], 1.f, 0.05f); CHECK_NEAR(o[2 * 9], 0.f, 1e-4f); CHECK_EQ(m.activeVoices(), 0u);
    AudioMixer v; v.setMaxVoices(2); CHECK(v.play(c, 1, 0, true) > 0); CHECK(v.play(c, 1, 0, true) > 0); CHECK_EQ(v.play(c, 1, 0, true), 0);
    CHECK_EQ(v.play(nullptr, 1, 0, false), 0);
    std::vector<float> bad(4, 0); v.render(bad.data(), 2, 0);       // معدل صفر لا يسقط
}
TEST(audio_source_component_roundtrip) {
    registerBuiltinComponents(); Scene s; auto* g = s.createObject("A"); auto* a = g->addComponent<AudioSource>();
    a->volume = 0.3f; a->loop = true; a->playOnStart = true; a->clip = Guid::generate();
    Scene t; CHECK(t.fromJson(s.toJson()).ok); auto* b = t.findByName("A")->getComponent<AudioSource>();
    CHECK(b != nullptr); CHECK_NEAR(b->volume, 0.3f, 1e-5f); CHECK(b->loop); CHECK(b->clip == a->clip);
}

// ---------------- الجسيمات ----------------
TEST(particles_emit_rate_lifetime_and_max) {
    ParticleParams p; p.rate = 10; p.lifetime = 1; p.speed = 0; p.gravity = Vec3(0, 0, 0); p.loop = true;
    ParticleSystem s(p); for (int i = 0; i < 10; ++i) s.update(0.1f);
    CHECK(s.alive() >= 9 && s.alive() <= 11);
    for (int i = 0; i < 30; ++i) s.update(0.1f); CHECK(s.alive() >= 9 && s.alive() <= 11);   // مستقر
    ParticleParams q = p; q.rate = 1000; q.maxParticles = 50; ParticleSystem m(q); for (int i = 0; i < 20; ++i) m.update(0.1f); CHECK(m.alive() <= 50u);
}
TEST(particles_gravity_velocity_and_determinism) {
    ParticleParams p; p.rate = 100; p.lifetime = 5; p.speed = 0; p.gravity = Vec3(0, -10, 0); p.seed = 7;
    ParticleSystem a(p), b(p); for (int i = 0; i < 20; ++i) { a.update(0.05f); b.update(0.05f); }
    CHECK_EQ(a.alive(), b.alive()); CHECK(a.alive() > 0);
    for (size_t i = 0; i < a.alive(); ++i) { CHECK(a.particles()[i].pos.y == b.particles()[i].pos.y); CHECK(a.particles()[i].pos.y < 0); }
    ParticleParams c = p; c.seed = 8; c.speed = 2; c.spread = 45; ParticleSystem d(c), e(p); d.update(0.2f); e.update(0.2f);
    CHECK(d.alive() > 0);
}
TEST(particles_oneshot_stops_rejects_bad_dt_and_validates) {
    ParticleParams p; p.loop = false; p.duration = 0.5f; p.rate = 100; p.lifetime = 0.2f; ParticleSystem s(p);
    for (int i = 0; i < 40; ++i) s.update(0.05f); CHECK_EQ(s.alive(), 0u); CHECK(s.finished());
    CHECK(!s.update(-1)); CHECK(!s.update(NAN)); CHECK(!s.update(100));
    ParticleParams bad; bad.lifetime = 0; CHECK(!bad.validate().ok); bad = ParticleParams(); bad.maxParticles = 10000000; CHECK(!bad.validate().ok);
    bad = ParticleParams(); bad.rate = -1; CHECK(!bad.validate().ok); CHECK(ParticleParams().validate().ok);
    ParticleSystem r(p); r.update(0.1f); r.reset(); CHECK_EQ(r.alive(), 0u);
}
TEST(particles_size_and_color_interpolate_over_life) {
    ParticleParams p; p.rate = 1; p.lifetime = 2; p.speed = 0; p.gravity = Vec3(0, 0, 0); p.startSize = 1; p.endSize = 0; ParticleSystem s(p);
    s.update(1.0f); CHECK(s.alive() >= 1); s.update(0.5f);
    float t = s.particles()[0].age / s.particles()[0].life; CHECK_NEAR(s.sizeOf(s.particles()[0]), 1 - t, 1e-4f);
}
TEST(particle_emitter_component_roundtrip) {
    registerBuiltinComponents(); Scene s; auto* g = s.createObject("P"); auto* e = g->addComponent<ParticleEmitter>(); e->params.rate = 33; e->params.lifetime = 2.5f;
    Scene t; CHECK(t.fromJson(s.toJson()).ok); auto* f = t.findByName("P")->getComponent<ParticleEmitter>(); CHECK(f != nullptr); CHECK_NEAR(f->params.rate, 33, 1e-5f); CHECK_NEAR(f->params.lifetime, 2.5f, 1e-5f);
}

// ---------------- واجهة المستخدم ----------------
TEST(ui_anchor_stretch_and_fixed) {
    UiRect parent{0, 0, 800, 400};
    UiAnchor stretch; stretch.minX = 0; stretch.minY = 0; stretch.maxX = 1; stretch.maxY = 1; stretch.offMinX = 10; stretch.offMinY = 10; stretch.offMaxX = -10; stretch.offMaxY = -10;
    UiRect r = computeUiRect(parent, stretch); CHECK_NEAR(r.x, 10, 1e-4f); CHECK_NEAR(r.w, 780, 1e-4f); CHECK_NEAR(r.h, 380, 1e-4f);
    UiAnchor corner; corner.minX = corner.maxX = 1; corner.minY = corner.maxY = 0; corner.pivotX = 1; corner.pivotY = 0; corner.offMinX = -20; corner.offMaxX = 80; corner.offMinY = 20; corner.offMaxY = 60;
    // مرساة ثابتة: x من 800-20 إلى 800+80 → العرض 100؛ y من 20 إلى 60 → الارتفاع 40
    UiRect c = computeUiRect(parent, corner); CHECK_NEAR(c.w, 100, 1e-4f); CHECK_NEAR(c.h, 40, 1e-4f); CHECK_NEAR(c.x, 780, 1e-4f); CHECK_NEAR(c.y, 20, 1e-4f);
}
TEST(ui_tree_layout_hit_test_and_scaling) {
    UiElement root; root.id = "root"; root.anchor.maxX = 1; root.anchor.maxY = 1;
    UiElement btn; btn.id = "play"; btn.interactive = true; btn.anchor.minX = btn.anchor.maxX = 0.5f; btn.anchor.minY = btn.anchor.maxY = 0.5f; btn.anchor.offMinX = -50; btn.anchor.offMaxX = 50; btn.anchor.offMinY = -20; btn.anchor.offMaxY = 20;
    UiElement label; label.id = "label"; label.anchor.maxX = 1; label.anchor.maxY = 1;          // غير تفاعلي يغطي الزر
    btn.children.push_back(label); root.children.push_back(btn);
    layoutUi(root, UiRect{0, 0, 1280, 720});
    CHECK_NEAR(root.children[0].rect.x, 590, 1e-3f); CHECK_NEAR(root.children[0].rect.w, 100, 1e-3f);
    CHECK(hitTestUi(root, 640, 360) == "play");    // يتجاهل غير التفاعلي ويعيد أقرب أب تفاعلي
    CHECK(hitTestUi(root, 10, 10).empty()); CHECK(hitTestUi(root, 590 - 1, 360).empty());
    layoutUi(root, UiRect{0, 0, 640, 360}); CHECK_NEAR(root.children[0].rect.x, 270, 1e-3f);   // يتكيّف مع حجم الشاشة
}
TEST(ui_safe_against_bad_values_and_deep_trees) {
    UiElement e; e.anchor.minX = NAN; layoutUi(e, UiRect{0, 0, 100, 100}); CHECK(std::isfinite(e.rect.x) && std::isfinite(e.rect.w));
    UiElement deep; UiElement* cur = &deep; for (int i = 0; i < 500; ++i) { cur->children.emplace_back(); cur = &cur->children.back(); }
    CHECK(!layoutUi(deep, UiRect{0, 0, 10, 10}));                // تتجاوز العمق الأقصى → ترفض دون انهيار
    UiElement neg; neg.anchor.minX = 0; neg.anchor.maxX = 0; neg.anchor.offMinX = 10; neg.anchor.offMaxX = 5; layoutUi(neg, UiRect{0, 0, 10, 10}); CHECK(neg.rect.w >= 0);
}

// ---------------- التضاريس ----------------
TEST(terrain_flat_height_bilinear_and_bounds) {
    Terrain t; CHECK(t.create(5, 40, 40, 10).ok);
    for (int z = 0; z < 5; ++z) for (int x = 0; x < 5; ++x) t.setHeight01(x, z, x / 4.0f);       // ميل على x
    CHECK_NEAR(t.heightAt(0, 0), 0, 1e-4f); CHECK_NEAR(t.heightAt(40, 0), 10, 1e-4f); CHECK_NEAR(t.heightAt(20, 20), 5, 1e-4f);
    CHECK_NEAR(t.heightAt(10, 7), 2.5f, 1e-4f); CHECK_NEAR(t.heightAt(-100, 0), 0, 1e-4f); CHECK_NEAR(t.heightAt(1000, 0), 10, 1e-4f);   // خارج الحدود → ضمّ للحافة
    Vec3 n = t.normalAt(20, 20); CHECK(n.x < 0 && n.y > 0); CHECK_NEAR(n.length(), 1, 1e-3f);
    CHECK(!t.create(1, 10, 10, 1).ok); CHECK(!t.create(5000, 10, 10, 1).ok); CHECK(!t.create(5, 0, 10, 1).ok); CHECK(!t.create(5, 10, 10, NAN).ok);
}
TEST(terrain_noise_brush_and_heightmap) {
    Terrain a, b; CHECK(a.create(33, 100, 100, 20).ok); CHECK(b.create(33, 100, 100, 20).ok);
    a.generateNoise(5, 4, 0.1f); b.generateNoise(5, 4, 0.1f);
    CHECK_NEAR(a.heightAt(33, 41), b.heightAt(33, 41), 1e-6f); float mn = 1e9f, mx = -1e9f;
    for (int i = 0; i < 33; ++i) { float h = a.heightAt(i * 3.0f, i * 2.5f); mn = std::min(mn, h); mx = std::max(mx, h); CHECK(h >= 0 && h <= 20); } CHECK(mx - mn > 0.5f);
    Terrain f; f.create(9, 10, 10, 1); float before = f.heightAt(5, 5); f.raise(5, 5, 3, 0.5f); CHECK(f.heightAt(5, 5) > before); CHECK_NEAR(f.heightAt(0, 0), 0, 1e-5f);
    f.raise(5, 5, 3, 100); CHECK(f.heightAt(5, 5) <= 1.0001f);
    Terrain h; std::vector<uint8_t> px(4 * 4, 0); px[5] = 255; CHECK(h.fromHeightmap8(px, 4, 4, 10, 10, 8).ok); CHECK_NEAR(h.heightAt(10.0f / 3, 10.0f / 3), 8, 1e-3f);
    CHECK(!h.fromHeightmap8(px, 5, 4, 1, 1, 1).ok);
}
TEST(terrain_mesh_counts_normals_and_lod_and_serialization) {
    Terrain t; t.create(9, 8, 8, 2); t.generateNoise(1, 2, 0.2f);
    TerrainMesh m; CHECK(t.buildMesh(m, 1).ok); CHECK_EQ(m.positions.size(), 81u * 3); CHECK_EQ(m.indices.size(), 8u * 8 * 6); CHECK_EQ(m.normals.size(), m.positions.size()); CHECK_EQ(m.uvs.size(), 81u * 2);
    for (uint32_t i : m.indices) CHECK(i < 81u);
    TerrainMesh l; CHECK(t.buildMesh(l, 2).ok); CHECK_EQ(l.positions.size(), 25u * 3); CHECK(!t.buildMesh(l, 0).ok); CHECK(!t.buildMesh(l, 100).ok);
    Json j = t.toJson(); Terrain u; CHECK(u.fromJson(j).ok); CHECK_NEAR(u.heightAt(3.3f, 4.1f), t.heightAt(3.3f, 4.1f), 1e-3f);
    Json bad = j; bad.set("resolution", Json(3000.0)); Terrain w; CHECK(!w.fromJson(bad).ok);
    Json cut = Json::object(); cut.set("format", Json("hindterrain")); cut.set("version", Json(1.0)); cut.set("resolution", Json(9.0)); Terrain z; CHECK(!z.fromJson(cut).ok);
}

// ---------------- الملاحة والذكاء الاصطناعي ----------------
TEST(nav_astar_straight_wall_and_unreachable) {
    NavGrid g(10, 10, 1.0f, 0, 0); std::vector<Vec3> p;
    CHECK(g.findPath(Vec3(0.5f, 0, 0.5f), Vec3(9.5f, 0, 0.5f), p)); CHECK(p.size() >= 2); CHECK_NEAR(p.back().x, 9.5f, 1e-3f);
    for (int z = 0; z < 9; ++z) g.setBlocked(5, z, true);                            // جدار بفتحة عند z=9
    CHECK(g.findPath(Vec3(0.5f, 0, 0.5f), Vec3(9.5f, 0, 0.5f), p));
    bool crossesGap = false; for (auto& q : p) if (q.x > 4.9f && q.x < 6.0f && q.z > 8.9f) crossesGap = true; CHECK(crossesGap);
    for (auto& q : p) CHECK(!g.isBlockedAt(q.x, q.z));
    g.setBlocked(5, 9, true); CHECK(!g.findPath(Vec3(0.5f, 0, 0.5f), Vec3(9.5f, 0, 0.5f), p));
    CHECK(!g.findPath(Vec3(-5, 0, 0), Vec3(1, 0, 1), p));   // البداية خارج الشبكة
}
TEST(nav_no_corner_cutting_and_same_cell_and_blockbox) {
    NavGrid g(3, 3, 1, 0, 0); g.setBlocked(1, 0, true); g.setBlocked(0, 1, true);           // قطر (0,0)→(1,1) بين كتلتين
    std::vector<Vec3> p; CHECK(!g.findPath(Vec3(0.5f, 0, 0.5f), Vec3(1.5f, 0, 1.5f), p));
    NavGrid h(4, 4, 1, 0, 0); CHECK(h.findPath(Vec3(1.5f, 0, 1.5f), Vec3(1.6f, 0, 1.4f), p)); CHECK_EQ(p.size(), 1u);
    NavGrid b(10, 10, 1, 0, 0); b.blockBox(2, 2, 4.5f, 4.5f); CHECK(b.isBlockedAt(3, 3)); CHECK(!b.isBlockedAt(5.5f, 5.5f)); CHECK(!b.findPath(Vec3(3, 0, 3), Vec3(8, 0, 8), p));
    CHECK(!NavGrid(0, 5, 1, 0, 0).valid()); CHECK(!NavGrid(5, 5, 0, 0, 0).valid());
}
TEST(nav_path_is_optimal_length_on_open_grid) {
    NavGrid g(20, 20, 1, 0, 0); std::vector<Vec3> p; CHECK(g.findPath(Vec3(0.5f, 0, 0.5f), Vec3(5.5f, 0, 5.5f), p));
    float len = 0; for (size_t i = 1; i < p.size(); ++i) len += (p[i] - p[i - 1]).length(); CHECK_NEAR(len, 5 * 1.41421356f, 0.05f);
}
TEST(ai_steering_seek_arrive_and_zero_safe) {
    Vec3 v = steerSeek(Vec3(0, 0, 0), Vec3(10, 0, 0), 4); CHECK_NEAR(v.x, 4, 1e-4f); CHECK_NEAR(v.y, 0, 1e-4f);
    Vec3 a = steerArrive(Vec3(9.5f, 0, 0), Vec3(10, 0, 0), 4, 2); CHECK(a.length() < 4 && a.length() > 0);
    Vec3 z = steerArrive(Vec3(10, 0, 0), Vec3(10, 0, 0), 4, 2); CHECK_NEAR(z.length(), 0, 1e-6f);
    CHECK_NEAR(steerSeek(Vec3(1, 1, 1), Vec3(1, 1, 1), 5).length(), 0, 1e-6f);
}
TEST(ai_fsm_idle_chase_attack_return) {
    AiParams p; p.sightRange = 10; p.attackRange = 2; p.loseRange = 15; p.speed = 4; AiAgent a(p, Vec3(0, 0, 0));
    CHECK(a.state() == AiState::Idle);
    AiOutput o = a.update(0.1f, Vec3(0, 0, 0), true, Vec3(8, 0, 0)); CHECK(a.state() == AiState::Chase); CHECK(o.velocity.x > 3);
    o = a.update(0.1f, Vec3(7, 0, 0), true, Vec3(8, 0, 0)); CHECK(a.state() == AiState::Attack); CHECK(o.attack); CHECK_NEAR(o.velocity.length(), 0, 1e-5f);
    o = a.update(0.1f, Vec3(7, 0, 0), true, Vec3(40, 0, 0)); CHECK(a.state() == AiState::Return); CHECK(o.velocity.x < 0);
    o = a.update(0.1f, Vec3(0.05f, 0, 0), false, Vec3()); CHECK(a.state() == AiState::Idle);
    AiAgent b(p, Vec3(0, 0, 0)); b.update(0.1f, Vec3(0, 0, 0), false, Vec3(1, 0, 0)); CHECK(b.state() == AiState::Idle);    // لا هدف → لا مطاردة
    CHECK(!b.update(-1, Vec3(), false, Vec3()).valid);
}
TEST(ai_agent_follows_path_around_obstacle) {
    NavGrid g(10, 10, 1, 0, 0); for (int z = 0; z < 9; ++z) g.setBlocked(5, z, true);
    AiParams p; p.sightRange = 50; p.attackRange = 0.5f; p.loseRange = 100; p.speed = 5; AiAgent a(p, Vec3(0.5f, 0, 0.5f)); a.setNav(&g);
    Vec3 pos(0.5f, 0, 0.5f); Vec3 target(9.5f, 0, 0.5f); bool crossed = false;
    for (int i = 0; i < 600 && (pos - target).length() > 0.6f; ++i) {
        AiOutput o = a.update(0.05f, pos, true, target); pos = pos + o.velocity * 0.05f;
        CHECK(!g.isBlockedAt(pos.x, pos.z)); if (pos.x > 5 && pos.z > 8.5f) crossed = true;
    }
    CHECK((pos - target).length() <= 0.6f); CHECK(crossed);
}
