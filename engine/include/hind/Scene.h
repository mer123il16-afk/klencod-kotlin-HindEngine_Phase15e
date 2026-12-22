#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "hind/FileSystem.h"
#include "hind/GameObject.h"
#include "hind/Json.h"

namespace hind {

class Scene {
public:
    static constexpr size_t kMaxObjects = 500000;

    explicit Scene(std::string name = "Untitled");
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    const std::string& name() const { return name_; }
    void setName(std::string n) { name_ = std::move(n); }

    GameObject* createObject(const std::string& name, GameObject* parent = nullptr);
    // يحذف الكائن وكل أبنائه. يعيد false إن لم يكن الكائن تابعاً لهذا المشهد.
    bool destroyObject(GameObject* go);
    // يغيّر الأب (nullptr = جذر). يرفض الحلقات (جعل الكائن أباً لأحد أجداده). keepWorld يحفظ موضعه في العالم.
    bool setParent(GameObject* go, GameObject* newParent, bool keepWorld = true);
    // نسخة عميقة بمعرّفات جديدة؛ توضع بجوار الأصل بنفس الأب.
    GameObject* duplicate(GameObject* go);

    // موضع الكائن بين إخوته (أو بين الجذور)، وتغييره
    size_t siblingIndex(const GameObject* go) const;
    bool setSiblingIndex(GameObject* go, size_t index);

    // سلسلة كائنات شجرة جزئية (الجذر أولاً) بنفس صيغة المشهد، وإعادة إدراجها بنفس المعرّفات.
    Json subtreeToJson(const GameObject* root) const;
    Result insertSubtree(const Json& objects, GameObject* parent, int index, GameObject*& outRoot);

    GameObject* findByName(const std::string& name) const;
    GameObject* findById(const Guid& id) const;
    const std::vector<GameObject*>& roots() const { return roots_; }
    size_t objectCount() const { return all_.size(); }

    // ترتيب عمق أولاً (الأب قبل أبنائه)
    std::vector<GameObject*> traverse() const;

    Json toJson() const;
    // يملأ المشهد من JSON. عند أي خطأ يبقى المشهد فارغاً ولا يُعدَّل شيء.
    Result fromJson(const Json& j);

private:
    Json objectToJson(const GameObject* g) const;
    GameObject* cloneSubtree(const GameObject* src, GameObject* parent);
    void collect(GameObject* go, std::vector<GameObject*>& out) const;

    std::string name_;
    std::vector<std::unique_ptr<GameObject>> all_;
    std::vector<GameObject*> roots_;
    std::unordered_map<Guid, GameObject*> index_;
};

}  // namespace hind
