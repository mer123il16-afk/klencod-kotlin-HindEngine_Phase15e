#pragma once
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include "hind/Component.h"
#include "hind/Ids.h"
#include "hind/Math.h"

namespace hind {

class Scene;

struct Transform {
    Vec3 position{0, 0, 0};
    Quat rotation{0, 0, 0, 1};
    Vec3 scale{1, 1, 1};
    Mat4 localMatrix() const { return Mat4::trs(position, rotation, scale); }
};

class GameObject {
public:
    GameObject(Scene* scene, Guid id, std::string name) : scene_(scene), id_(id), name_(std::move(name)) {}
    GameObject(const GameObject&) = delete;
    GameObject& operator=(const GameObject&) = delete;

    const Guid& id() const { return id_; }
    const std::string& name() const { return name_; }
    void setName(std::string n) { name_ = std::move(n); }
    bool active() const { return active_; }
    void setActive(bool a) { active_ = a; }
    // نشط فعلياً: هو وكل آبائه نشطون
    bool activeInHierarchy() const;

    Transform transform;
    Mat4 localMatrix() const { return transform.localMatrix(); }
    Mat4 worldMatrix() const;

    GameObject* parent() const { return parent_; }
    const std::vector<GameObject*>& children() const { return children_; }
    Scene* scene() const { return scene_; }

    // ---- المكوّنات
    template <typename T>
    T* addComponent() {
        static_assert(std::is_base_of<Component, T>::value, "T must derive from Component");
        auto c = std::make_unique<T>();
        T* raw = c.get();
        attach(std::move(c));
        return raw;
    }
    Component* addComponent(std::unique_ptr<Component> c) { Component* raw = c.get(); attach(std::move(c)); return raw; }

    template <typename T>
    T* getComponent() const {
        for (auto& c : components_)
            if (auto* t = dynamic_cast<T*>(c.get())) return t;
        return nullptr;
    }
    Component* insertComponent(size_t index, std::unique_ptr<Component> c) {
        Component* raw = c.get();
        c->owner_ = this;
        if (index > components_.size()) index = components_.size();
        components_.insert(components_.begin() + static_cast<std::ptrdiff_t>(index), std::move(c));
        return raw;
    }
    bool removeComponent(Component* c);
    const std::vector<std::unique_ptr<Component>>& components() const { return components_; }

private:
    friend class Scene;
    void attach(std::unique_ptr<Component> c) { c->owner_ = this; components_.push_back(std::move(c)); }

    Scene* scene_;
    Guid id_;
    std::string name_;
    bool active_ = true;
    GameObject* parent_ = nullptr;
    std::vector<GameObject*> children_;
    std::vector<std::unique_ptr<Component>> components_;
};

}  // namespace hind
