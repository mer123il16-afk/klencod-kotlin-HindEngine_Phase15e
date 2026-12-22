#pragma once
// محرك الفيزياء (المرحلة 7): أجسام صلبة خطية + مصادمات كرة/صندوق/كبسولة + Triggers + Raycast.
// مستقل عن العارض والمحرر. يعمل على لقطة من المشهد ولا يعدّله إلا عند writeBack().
// حدود صريحة: لا دوران ديناميكي (الدوران ثابت كما في المشهد)، لا مفاصل، لا مصادم شبكي.
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "hind/Ids.h"
#include "hind/Math.h"
#include "hind/Scene.h"

namespace hind {

struct PhysicsSettings {
    Vec3 gravity{0, -9.81f, 0};
    float restitution = 0.0f;   // معامل ارتداد عام (0..1)
    float friction = 0.5f;      // معامل احتكاك كولوم عام
    int solverIterations = 8;
};

struct TriggerEvent {
    enum Kind { Enter, Stay, Exit };
    Guid a, b;
    Kind kind = Enter;
};

struct RaycastHit {
    GameObject* object = nullptr;
    float distance = 0;
    Vec3 point, normal;
};

class PhysicsWorld {
public:
    explicit PhysicsWorld(PhysicsSettings s = {});
    ~PhysicsWorld();
    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    // يلتقط الأجسام النشطة ذات المصادمات من المشهد (لا يعدّله).
    void build(Scene& scene);
    // خطوة محاكاة بزمن dt ∈ (0, 0.25]. false (دون تغيير الحالة) إن كان dt غير صالح.
    bool step(float dt);
    // يكتب مواضع الأجسام الديناميكية/الحركية إلى Transform المشهد (محلياً بالنسبة للأب).
    void writeBack();

    bool raycast(const Vec3& origin, const Vec3& dir, float maxDistance, RaycastHit& out, bool includeTriggers = false) const;

    Vec3 positionOf(const Guid& id) const;
    Vec3 velocityOf(const Guid& id) const;
    bool setVelocity(const Guid& id, const Vec3& v);
    const std::vector<TriggerEvent>& events() const { return events_; }
    size_t bodyCount() const;
    const PhysicsSettings& settings() const { return settings_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    PhysicsSettings settings_;
    std::vector<TriggerEvent> events_;
};

}  // namespace hind
