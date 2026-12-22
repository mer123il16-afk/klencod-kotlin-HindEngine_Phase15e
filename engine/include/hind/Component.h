#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "hind/Ids.h"
#include "hind/Json.h"
#include "hind/Math.h"

namespace hind {

class GameObject;

class Component {
public:
    virtual ~Component() = default;
    virtual const char* typeName() const = 0;
    virtual Json serialize() const = 0;
    virtual bool deserialize(const Json& data, std::string* err) = 0;
    virtual std::unique_ptr<Component> clone() const = 0;

    GameObject* owner() const { return owner_; }

protected:
    friend class GameObject;
    GameObject* owner_ = nullptr;
};

// مكوّن غير معروف: يحفظ بياناته كما هي حتى لا تضيع عند فتح مشروع من إصدار أحدث أو مكوّن مفقود.
class UnknownComponent : public Component {
public:
    UnknownComponent(std::string type, Json data) : type_(std::move(type)), data_(std::move(data)) {}
    const char* typeName() const override { return type_.c_str(); }
    Json serialize() const override { return data_; }
    bool deserialize(const Json& d, std::string*) override { data_ = d; return true; }
    std::unique_ptr<Component> clone() const override { return std::make_unique<UnknownComponent>(type_, data_); }
private:
    std::string type_;
    Json data_;
};

class ComponentRegistry {
public:
    using Factory = std::function<std::unique_ptr<Component>()>;
    static ComponentRegistry& instance();
    void registerType(const std::string& name, Factory f);
    bool isRegistered(const std::string& name) const;
    std::unique_ptr<Component> create(const std::string& name) const;  // nullptr إن لم يكن معروفاً
    std::vector<std::string> names() const;
private:
    std::map<std::string, Factory> factories_;
};

// تسجيل المكوّنات المدمجة (آمن لاستدعائه أكثر من مرة).
void registerBuiltinComponents();

// ---------------------------------------------------------------- المكوّنات المدمجة (المرحلة 1: الأساسيات فقط)
class Camera : public Component {
public:
    float fovDeg = 60, nearPlane = 0.1f, farPlane = 1000;
    bool orthographic = false;
    float orthoSize = 5;
    const char* typeName() const override { return "Camera"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<Camera>(*this); }
};

class Light : public Component {
public:
    enum class Kind { Directional, Point, Spot };
    Kind kind = Kind::Directional;
    Vec3 color{1, 1, 1};
    float intensity = 1, range = 10, spotAngleDeg = 30;
    bool castShadows = true;
    const char* typeName() const override { return "Light"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<Light>(*this); }
};

class Rigidbody : public Component {
public:
    float mass = 1, drag = 0, angularDrag = 0.05f;
    bool useGravity = true, isKinematic = false;
    const char* typeName() const override { return "Rigidbody"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<Rigidbody>(*this); }
};

class BoxCollider : public Component {
public:
    Vec3 center{0, 0, 0}, size{1, 1, 1};
    bool isTrigger = false;
    const char* typeName() const override { return "BoxCollider"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<BoxCollider>(*this); }
};

class SphereCollider : public Component {
public:
    Vec3 center{0, 0, 0};
    float radius = 0.5f;
    bool isTrigger = false;
    const char* typeName() const override { return "SphereCollider"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<SphereCollider>(*this); }
};

// كبسولة محورها Y المحلي؛ height هو الارتفاع الكلي شاملاً القبّتين (≥ 2×radius).
class CapsuleCollider : public Component {
public:
    Vec3 center{0, 0, 0};
    float radius = 0.5f, height = 2.0f;
    bool isTrigger = false;
    const char* typeName() const override { return "CapsuleCollider"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<CapsuleCollider>(*this); }
};

class MeshRenderer : public Component {
public:
    Guid mesh, material;  // مراجع إلى أصول بالمعرّف الثابت
    bool castShadows = true, receiveShadows = true;
    const char* typeName() const override { return "MeshRenderer"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<MeshRenderer>(*this); }
};

// مساعدات JSON للمتجهات
Json vec3ToJson(const Vec3& v);
bool vec3FromJson(const Json& j, Vec3& out);

}  // namespace hind
