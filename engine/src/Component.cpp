#include "hind/Component.h"
#include "hind/Audio.h"
#include "hind/Particles.h"
#include "hind/Animation.h"
#include "hind/Script.h"
#include "hind/Prefab.h"

#include <mutex>

namespace hind {

ComponentRegistry& ComponentRegistry::instance() {
    static ComponentRegistry r;
    return r;
}
void ComponentRegistry::registerType(const std::string& name, Factory f) { factories_[name] = std::move(f); }
bool ComponentRegistry::isRegistered(const std::string& name) const { return factories_.count(name) > 0; }
std::unique_ptr<Component> ComponentRegistry::create(const std::string& name) const {
    auto it = factories_.find(name);
    return it == factories_.end() ? nullptr : it->second();
}
std::vector<std::string> ComponentRegistry::names() const {
    std::vector<std::string> v;
    for (auto& kv : factories_) v.push_back(kv.first);
    return v;
}

Json vec3ToJson(const Vec3& v) {
    Json a = Json::array();
    a.push(Json(v.x)); a.push(Json(v.y)); a.push(Json(v.z));
    return a;
}
bool vec3FromJson(const Json& j, Vec3& out) {
    if (!j.isArray() || j.size() != 3) return false;
    for (size_t i = 0; i < 3; ++i) if (!j[i].isNumber()) return false;
    out = {j[0].asFloat(), j[1].asFloat(), j[2].asFloat()};
    return true;
}

namespace {
bool numOr(const Json& d, const char* k, float& dst, std::string* err, float lo, float hi) {
    const Json* p = d.find(k);
    if (!p) return true;  // القيمة الافتراضية
    if (!p->isNumber()) { if (err) *err = std::string("قيمة غير رقمية للحقل ") + k; return false; }
    float v = p->asFloat();
    if (!(v >= lo && v <= hi)) { if (err) *err = std::string("قيمة خارج المجال للحقل ") + k; return false; }
    dst = v;
    return true;
}
bool boolOr(const Json& d, const char* k, bool& dst, std::string* err) {
    const Json* p = d.find(k);
    if (!p) return true;
    if (!p->isBool()) { if (err) *err = std::string("قيمة غير منطقية للحقل ") + k; return false; }
    dst = p->asBool();
    return true;
}
bool vecOr(const Json& d, const char* k, Vec3& dst, std::string* err) {
    const Json* p = d.find(k);
    if (!p) return true;
    if (!vec3FromJson(*p, dst)) { if (err) *err = std::string("متجه غير صالح للحقل ") + k; return false; }
    return true;
}
bool guidOr(const Json& d, const char* k, Guid& dst, std::string* err) {
    const Json* p = d.find(k);
    if (!p || p->asString().empty()) return true;
    if (!Guid::parse(p->asString(), dst)) { if (err) *err = std::string("معرّف أصل غير صالح للحقل ") + k; return false; }
    return true;
}
}  // namespace

// Camera
Json Camera::serialize() const {
    Json j = Json::object();
    j.set("fov", Json(fovDeg)); j.set("near", Json(nearPlane)); j.set("far", Json(farPlane));
    j.set("orthographic", Json(orthographic)); j.set("orthoSize", Json(orthoSize));
    return j;
}
bool Camera::deserialize(const Json& d, std::string* err) {
    Camera t;
    if (!numOr(d, "fov", t.fovDeg, err, 1, 179) || !numOr(d, "near", t.nearPlane, err, 0.001f, 1e6f) ||
        !numOr(d, "far", t.farPlane, err, 0.01f, 1e7f) || !boolOr(d, "orthographic", t.orthographic, err) ||
        !numOr(d, "orthoSize", t.orthoSize, err, 0.001f, 1e6f))
        return false;
    if (t.farPlane <= t.nearPlane) { if (err) *err = "مستوى القص البعيد يجب أن يكون أكبر من القريب"; return false; }
    t.owner_ = owner_;
    *this = t;
    return true;
}

// Light
static const char* kindName(Light::Kind k) {
    return k == Light::Kind::Point ? "Point" : (k == Light::Kind::Spot ? "Spot" : "Directional");
}
Json Light::serialize() const {
    Json j = Json::object();
    j.set("kind", Json(kindName(kind)));
    j.set("color", vec3ToJson(color));
    j.set("intensity", Json(intensity)); j.set("range", Json(range)); j.set("spotAngle", Json(spotAngleDeg));
    j.set("castShadows", Json(castShadows));
    return j;
}
bool Light::deserialize(const Json& d, std::string* err) {
    Light t;
    if (const Json* k = d.find("kind")) {
        std::string s = k->asString();
        if (s == "Directional") t.kind = Kind::Directional;
        else if (s == "Point") t.kind = Kind::Point;
        else if (s == "Spot") t.kind = Kind::Spot;
        else { if (err) *err = "نوع إضاءة غير معروف: " + s; return false; }
    }
    if (!vecOr(d, "color", t.color, err) || !numOr(d, "intensity", t.intensity, err, 0, 1e6f) ||
        !numOr(d, "range", t.range, err, 0, 1e7f) || !numOr(d, "spotAngle", t.spotAngleDeg, err, 1, 179) ||
        !boolOr(d, "castShadows", t.castShadows, err))
        return false;
    t.owner_ = owner_;
    *this = t;
    return true;
}

// Rigidbody
Json Rigidbody::serialize() const {
    Json j = Json::object();
    j.set("mass", Json(mass)); j.set("drag", Json(drag)); j.set("angularDrag", Json(angularDrag));
    j.set("useGravity", Json(useGravity)); j.set("isKinematic", Json(isKinematic));
    return j;
}
bool Rigidbody::deserialize(const Json& d, std::string* err) {
    Rigidbody t;
    if (!numOr(d, "mass", t.mass, err, 0.0001f, 1e9f) || !numOr(d, "drag", t.drag, err, 0, 1e6f) ||
        !numOr(d, "angularDrag", t.angularDrag, err, 0, 1e6f) || !boolOr(d, "useGravity", t.useGravity, err) ||
        !boolOr(d, "isKinematic", t.isKinematic, err))
        return false;
    t.owner_ = owner_;
    *this = t;
    return true;
}

// BoxCollider
Json BoxCollider::serialize() const {
    Json j = Json::object();
    j.set("center", vec3ToJson(center)); j.set("size", vec3ToJson(size)); j.set("isTrigger", Json(isTrigger));
    return j;
}
bool BoxCollider::deserialize(const Json& d, std::string* err) {
    BoxCollider t;
    if (!vecOr(d, "center", t.center, err) || !vecOr(d, "size", t.size, err) || !boolOr(d, "isTrigger", t.isTrigger, err))
        return false;
    if (t.size.x < 0 || t.size.y < 0 || t.size.z < 0) { if (err) *err = "حجم المصادم لا يمكن أن يكون سالباً"; return false; }
    t.owner_ = owner_;
    *this = t;
    return true;
}

// SphereCollider
Json SphereCollider::serialize() const {
    Json j = Json::object();
    j.set("center", vec3ToJson(center)); j.set("radius", Json(radius)); j.set("isTrigger", Json(isTrigger));
    return j;
}
bool SphereCollider::deserialize(const Json& d, std::string* err) {
    SphereCollider t;
    if (!vecOr(d, "center", t.center, err) || !numOr(d, "radius", t.radius, err, 0.0001f, 1e6f) ||
        !boolOr(d, "isTrigger", t.isTrigger, err))
        return false;
    t.owner_ = owner_;
    *this = t;
    return true;
}

// CapsuleCollider
Json CapsuleCollider::serialize() const {
    Json j = Json::object();
    j.set("center", vec3ToJson(center)); j.set("radius", Json(radius)); j.set("height", Json(height));
    j.set("isTrigger", Json(isTrigger));
    return j;
}
bool CapsuleCollider::deserialize(const Json& d, std::string* err) {
    CapsuleCollider t;
    if (!vecOr(d, "center", t.center, err) || !numOr(d, "radius", t.radius, err, 0.0001f, 1e6f) ||
        !numOr(d, "height", t.height, err, 0.0002f, 1e6f) || !boolOr(d, "isTrigger", t.isTrigger, err))
        return false;
    if (t.height < 2 * t.radius) { if (err) *err = "ارتفاع الكبسولة يجب ألا يقل عن ضعف نصف القطر"; return false; }
    t.owner_ = owner_;
    *this = t;
    return true;
}

// MeshRenderer
Json MeshRenderer::serialize() const {
    Json j = Json::object();
    j.set("mesh", Json(mesh.isNull() ? std::string() : mesh.toString()));
    j.set("material", Json(material.isNull() ? std::string() : material.toString()));
    j.set("castShadows", Json(castShadows)); j.set("receiveShadows", Json(receiveShadows));
    return j;
}
bool MeshRenderer::deserialize(const Json& d, std::string* err) {
    MeshRenderer t;
    if (!guidOr(d, "mesh", t.mesh, err) || !guidOr(d, "material", t.material, err) ||
        !boolOr(d, "castShadows", t.castShadows, err) || !boolOr(d, "receiveShadows", t.receiveShadows, err))
        return false;
    t.owner_ = owner_;
    *this = t;
    return true;
}

void registerBuiltinComponents() {
    static std::once_flag once;
    std::call_once(once, [] {
        auto& r = ComponentRegistry::instance();
        r.registerType("Camera", [] { return std::make_unique<Camera>(); });
        r.registerType("Light", [] { return std::make_unique<Light>(); });
        r.registerType("Rigidbody", [] { return std::make_unique<Rigidbody>(); });
        r.registerType("BoxCollider", [] { return std::make_unique<BoxCollider>(); });
        r.registerType("Script", [] { return std::make_unique<Script>(); });
        r.registerType("AudioSource", [] { return std::make_unique<AudioSource>(); });
        r.registerType("ParticleEmitter", [] { return std::make_unique<ParticleEmitter>(); });
        r.registerType("Animator", [] { return std::make_unique<Animator>(); });
        r.registerType("SphereCollider", [] { return std::make_unique<SphereCollider>(); });
        r.registerType("CapsuleCollider", [] { return std::make_unique<CapsuleCollider>(); });
        r.registerType("MeshRenderer", [] { return std::make_unique<MeshRenderer>(); });
        r.registerType("PrefabInstance", [] { return std::make_unique<PrefabInstance>(); });
    });
}

}  // namespace hind
