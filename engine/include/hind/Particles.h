#pragma once
// نظام الجسيمات (المرحلة 10): محاكاة CPU حتمية (seed ثابت). الرسم عبر العارض لم يُربط بعد.
#include <vector>

#include "hind/Component.h"
#include "hind/FileSystem.h"

namespace hind {

struct ParticleParams {
    float rate = 10;            // جسيم/ثانية
    float lifetime = 1;         // ثوانٍ (0..3600]
    float speed = 1;            // سرعة البدء
    float spread = 0;           // نصف زاوية المخروط بالدرجات (0 = للأعلى +Y)
    Vec3 gravity{0, -9.8f, 0};
    float startSize = 0.1f, endSize = 0;
    float startColor[4] = {1, 1, 1, 1};
    float endColor[4] = {1, 1, 1, 0};
    int maxParticles = 1000;    // 1..100000
    unsigned seed = 1;
    bool loop = true;
    float duration = 5;         // للتشغيل غير المكرّر
    Result validate() const;
    Json toJson() const;
    static Result fromJson(const Json& d, ParticleParams& out);
};

struct Particle { Vec3 pos, vel; float age = 0, life = 1; };

class ParticleSystem {
public:
    explicit ParticleSystem(ParticleParams p = {});
    bool update(float dt);   // dt ∈ [0,1]؛ false دون تغيير عند قيمة غير صالحة
    void reset();
    size_t alive() const { return ps_.size(); }
    const std::vector<Particle>& particles() const { return ps_; }
    bool finished() const { return !params_.loop && time_ >= params_.duration && ps_.empty(); }
    float sizeOf(const Particle& p) const;
    void colorOf(const Particle& p, float out[4]) const;
    const ParticleParams& params() const { return params_; }
private:
    float rand01();
    ParticleParams params_;
    std::vector<Particle> ps_;
    float time_ = 0, acc_ = 0;
    unsigned rng_;
};

class ParticleEmitter : public Component {
public:
    ParticleParams params;
    bool playOnStart = true;
    const char* typeName() const override { return "ParticleEmitter"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<ParticleEmitter>(*this); }
};

}  // namespace hind
