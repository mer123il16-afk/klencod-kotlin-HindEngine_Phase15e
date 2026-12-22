#include "hind/Particles.h"

#include <algorithm>
#include <cmath>

namespace hind {

static bool fin(float v) { return std::isfinite(v); }

Result ParticleParams::validate() const {
    if (!fin(rate) || rate < 0 || rate > 100000) return Result::Fail("rate خارج المدى [0,100000]");
    if (!fin(lifetime) || lifetime <= 0 || lifetime > 3600) return Result::Fail("lifetime يجب أن يكون في (0,3600]");
    if (!fin(speed) || speed < 0 || speed > 10000) return Result::Fail("speed خارج المدى");
    if (!fin(spread) || spread < 0 || spread > 180) return Result::Fail("spread خارج المدى [0,180]");
    if (!fin(gravity.x) || !fin(gravity.y) || !fin(gravity.z)) return Result::Fail("gravity غير صالحة");
    if (!fin(startSize) || !fin(endSize) || startSize < 0 || endSize < 0 || startSize > 1000 || endSize > 1000) return Result::Fail("حجم الجسيم خارج المدى");
    if (maxParticles < 1 || maxParticles > 100000) return Result::Fail("maxParticles خارج المدى [1,100000]");
    if (!fin(duration) || duration <= 0 || duration > 86400) return Result::Fail("duration خارج المدى");
    for (int i = 0; i < 4; ++i) if (!fin(startColor[i]) || !fin(endColor[i])) return Result::Fail("لون غير صالح");
    return Result::Ok();
}

Json ParticleParams::toJson() const {
    Json j = Json::object();
    j.set("rate", Json(rate)); j.set("lifetime", Json(lifetime)); j.set("speed", Json(speed)); j.set("spread", Json(spread));
    Json g = Json::array(); g.push(Json(gravity.x)); g.push(Json(gravity.y)); g.push(Json(gravity.z)); j.set("gravity", g);
    j.set("startSize", Json(startSize)); j.set("endSize", Json(endSize));
    Json a = Json::array(), b = Json::array(); for (int i = 0; i < 4; ++i) { a.push(Json(startColor[i])); b.push(Json(endColor[i])); }
    j.set("startColor", a); j.set("endColor", b);
    j.set("maxParticles", Json(maxParticles)); j.set("seed", Json(static_cast<int64_t>(seed))); j.set("loop", Json(loop)); j.set("duration", Json(duration));
    return j;
}

Result ParticleParams::fromJson(const Json& d, ParticleParams& out) {
    ParticleParams p;
    auto num = [&](const char* k, float& v) -> bool { if (!d.has(k)) return true; if (!d.at(k).isNumber()) return false; v = d.at(k).asFloat(); return true; };
    if (!num("rate", p.rate) || !num("lifetime", p.lifetime) || !num("speed", p.speed) || !num("spread", p.spread) || !num("startSize", p.startSize) || !num("endSize", p.endSize) || !num("duration", p.duration))
        return Result::Fail("حقل رقمي غير صالح في الجسيمات");
    if (d.has("gravity")) { const Json& g = d.at("gravity"); if (!g.isArray() || g.size() != 3) return Result::Fail("gravity يجب أن تكون 3 أرقام"); p.gravity = Vec3(g[0].asFloat(), g[1].asFloat(), g[2].asFloat()); }
    for (int w = 0; w < 2; ++w) {
        const char* k = w ? "endColor" : "startColor"; float* dst = w ? p.endColor : p.startColor;
        if (d.has(k)) { const Json& c = d.at(k); if (!c.isArray() || c.size() != 4) return Result::Fail("اللون يجب أن يكون 4 أرقام"); for (int i = 0; i < 4; ++i) dst[i] = c[i].asFloat(); }
    }
    if (d.has("maxParticles")) { if (!d.at("maxParticles").isNumber()) return Result::Fail("maxParticles غير صالح"); p.maxParticles = static_cast<int>(d.at("maxParticles").asNumber()); }
    if (d.has("seed")) { if (!d.at("seed").isNumber()) return Result::Fail("seed غير صالح"); p.seed = static_cast<unsigned>(static_cast<int64_t>(d.at("seed").asNumber())); }
    if (d.has("loop")) { if (!d.at("loop").isBool()) return Result::Fail("loop غير صالح"); p.loop = d.at("loop").asBool(true); }
    Result v = p.validate(); if (!v) return v;
    out = p; return Result::Ok();
}

ParticleSystem::ParticleSystem(ParticleParams p) : params_(p), rng_(p.seed ? p.seed : 1u) {}

float ParticleSystem::rand01() {
    rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
    return static_cast<float>(rng_ & 0xFFFFFF) / 16777216.0f;
}

void ParticleSystem::reset() { ps_.clear(); time_ = 0; acc_ = 0; rng_ = params_.seed ? params_.seed : 1u; }

bool ParticleSystem::update(float dt) {
    if (!fin(dt) || dt < 0 || dt > 1.0f) return false;
    if (!params_.validate()) return false;
    const bool emitting = params_.loop || time_ < params_.duration;
    time_ += dt;
    if (emitting) {
        acc_ += params_.rate * dt;
        const float kPi = 3.14159265358979f;
        while (acc_ >= 1.0f) {
            acc_ -= 1.0f;
            if (ps_.size() >= static_cast<size_t>(params_.maxParticles)) { acc_ = 0; break; }
            float th = params_.spread * kPi / 180.0f * rand01(), ph = 2 * kPi * rand01();
            Vec3 dir(std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph));
            Particle p; p.pos = Vec3(); p.vel = dir * params_.speed; p.age = 0; p.life = params_.lifetime; ps_.push_back(p);
        }
    } else acc_ = 0;
    for (auto& p : ps_) { p.vel = p.vel + params_.gravity * dt; p.pos = p.pos + p.vel * dt; p.age += dt; }
    ps_.erase(std::remove_if(ps_.begin(), ps_.end(), [](const Particle& p) { return p.age >= p.life; }), ps_.end());
    return true;
}

float ParticleSystem::sizeOf(const Particle& p) const {
    float t = std::max(0.0f, std::min(1.0f, p.age / p.life));
    return params_.startSize + (params_.endSize - params_.startSize) * t;
}
void ParticleSystem::colorOf(const Particle& p, float out[4]) const {
    float t = std::max(0.0f, std::min(1.0f, p.age / p.life));
    for (int i = 0; i < 4; ++i) out[i] = params_.startColor[i] + (params_.endColor[i] - params_.startColor[i]) * t;
}

Json ParticleEmitter::serialize() const { Json j = params.toJson(); j.set("playOnStart", Json(playOnStart)); return j; }
bool ParticleEmitter::deserialize(const Json& d, std::string* err) {
    ParticleEmitter t; Result r = ParticleParams::fromJson(d, t.params);
    if (!r) { if (err) *err = r.error; return false; }
    t.playOnStart = d.at("playOnStart").asBool(true);
    t.owner_ = owner_; *this = t; return true;
}

}  // namespace hind
