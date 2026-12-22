#include "hind/Scene.h"

#include <algorithm>
#include <unordered_set>

#include "hind/Version.h"

namespace hind {

// ------------------------------------------------------------- GameObject
bool GameObject::activeInHierarchy() const {
    for (const GameObject* g = this; g; g = g->parent_)
        if (!g->active_) return false;
    return true;
}

Mat4 GameObject::worldMatrix() const {
    Mat4 m = localMatrix();
    for (const GameObject* p = parent_; p; p = p->parent_) m = p->localMatrix() * m;
    return m;
}

bool GameObject::removeComponent(Component* c) {
    for (auto it = components_.begin(); it != components_.end(); ++it)
        if (it->get() == c) { components_.erase(it); return true; }
    return false;
}

// ------------------------------------------------------------------ Scene
Scene::Scene(std::string name) : name_(std::move(name)) { registerBuiltinComponents(); }

GameObject* Scene::createObject(const std::string& name, GameObject* parent) {
    if (all_.size() >= kMaxObjects) return nullptr;
    if (parent && parent->scene_ != this) return nullptr;
    Guid id = Guid::generate();
    while (index_.count(id)) id = Guid::generate();
    all_.push_back(std::make_unique<GameObject>(this, id, name));
    GameObject* go = all_.back().get();
    index_[id] = go;
    if (parent) { go->parent_ = parent; parent->children_.push_back(go); }
    else roots_.push_back(go);
    return go;
}

void Scene::collect(GameObject* go, std::vector<GameObject*>& out) const {
    out.push_back(go);
    for (auto* c : go->children_) collect(c, out);
}

bool Scene::destroyObject(GameObject* go) {
    if (!go || go->scene_ != this || !index_.count(go->id_) || index_[go->id_] != go) return false;
    std::vector<GameObject*> doomed;
    collect(go, doomed);
    auto detach = [](std::vector<GameObject*>& v, GameObject* g) { v.erase(std::remove(v.begin(), v.end(), g), v.end()); };
    if (go->parent_) detach(go->parent_->children_, go); else detach(roots_, go);
    std::unordered_set<GameObject*> set(doomed.begin(), doomed.end());
    for (auto* d : doomed) index_.erase(d->id_);
    all_.erase(std::remove_if(all_.begin(), all_.end(), [&](const std::unique_ptr<GameObject>& p) { return set.count(p.get()) > 0; }),
               all_.end());
    return true;
}

bool Scene::setParent(GameObject* go, GameObject* newParent, bool keepWorld) {
    if (!go || go->scene_ != this) return false;
    if (newParent && newParent->scene_ != this) return false;
    if (go->parent_ == newParent) return true;
    for (GameObject* p = newParent; p; p = p->parent_)
        if (p == go) return false;  // حلقة

    Mat4 world = go->worldMatrix();
    if (go->parent_) { auto& v = go->parent_->children_; v.erase(std::remove(v.begin(), v.end(), go), v.end()); }
    else { roots_.erase(std::remove(roots_.begin(), roots_.end(), go), roots_.end()); }
    go->parent_ = newParent;
    if (newParent) newParent->children_.push_back(go); else roots_.push_back(go);

    if (keepWorld) {
        Mat4 local = world;
        if (newParent) {
            Mat4 inv;
            if (newParent->worldMatrix().inverse(inv)) local = inv * world;
        }
        local.decompose(go->transform.position, go->transform.rotation, go->transform.scale);
    }
    return true;
}

GameObject* Scene::cloneSubtree(const GameObject* src, GameObject* parent) {
    GameObject* c = createObject(src->name_, parent);
    if (!c) return nullptr;
    c->active_ = src->active_;
    c->transform = src->transform;
    for (auto& comp : src->components_) c->attach(comp->clone());
    for (auto* ch : src->children_)
        if (!cloneSubtree(ch, c)) return nullptr;
    return c;
}

GameObject* Scene::duplicate(GameObject* go) {
    if (!go || go->scene_ != this) return nullptr;
    GameObject* copy = cloneSubtree(go, go->parent_);
    if (copy) copy->name_ += " (Copy)";
    return copy;
}

GameObject* Scene::findByName(const std::string& name) const {
    for (auto* g : traverse())
        if (g->name_ == name) return g;
    return nullptr;
}

GameObject* Scene::findById(const Guid& id) const {
    auto it = index_.find(id);
    return it == index_.end() ? nullptr : it->second;
}

std::vector<GameObject*> Scene::traverse() const {
    std::vector<GameObject*> out;
    out.reserve(all_.size());
    for (auto* r : roots_) collect(r, out);
    return out;
}

// -------------------------------------------------------- التسلسل
Json Scene::objectToJson(const GameObject* g) const {
    Json o = Json::object();
    o.set("id", Json(g->id_.toString()));
    o.set("name", Json(g->name_));
    o.set("active", Json(g->active_));
    o.set("parent", Json(g->parent_ ? g->parent_->id_.toString() : std::string()));
    Json t = Json::object();
    t.set("position", vec3ToJson(g->transform.position));
    Json r = Json::array();
    r.push(Json(g->transform.rotation.x)); r.push(Json(g->transform.rotation.y));
    r.push(Json(g->transform.rotation.z)); r.push(Json(g->transform.rotation.w));
    t.set("rotation", std::move(r));
    t.set("scale", vec3ToJson(g->transform.scale));
    o.set("transform", std::move(t));
    Json comps = Json::array();
    for (auto& c : g->components_) {
        Json cj = Json::object();
        cj.set("type", Json(c->typeName()));
        cj.set("data", c->serialize());
        comps.push(std::move(cj));
    }
    o.set("components", std::move(comps));
    return o;
}

size_t Scene::siblingIndex(const GameObject* go) const {
    const auto& list = go->parent_ ? go->parent_->children_ : roots_;
    for (size_t i = 0; i < list.size(); ++i) if (list[i] == go) return i;
    return 0;
}

bool Scene::setSiblingIndex(GameObject* go, size_t index) {
    if (!go || go->scene_ != this) return false;
    auto& list = go->parent_ ? go->parent_->children_ : roots_;
    list.erase(std::remove(list.begin(), list.end(), go), list.end());
    if (index > list.size()) index = list.size();
    list.insert(list.begin() + static_cast<std::ptrdiff_t>(index), go);
    return true;
}

Json Scene::subtreeToJson(const GameObject* root) const {
    Json arr = Json::array();
    std::vector<GameObject*> nodes;
    collect(const_cast<GameObject*>(root), nodes);
    for (auto* g : nodes) {
        Json o = objectToJson(g);
        if (g == root) o.set("parent", Json(std::string()));
        arr.push(std::move(o));
    }
    return arr;
}

Result Scene::insertSubtree(const Json& objects, GameObject* parent, int index, GameObject*& outRoot) {
    outRoot = nullptr;
    if (parent && parent->scene_ != this) return Result::Fail("الأب لا ينتمي لهذا المشهد");
    Json doc = Json::object();
    doc.set("format", Json("hindscene"));
    doc.set("version", Json(HIND_SCENE_FORMAT_VERSION));
    doc.set("name", Json("tmp"));
    doc.set("objects", objects);
    Scene tmp;
    Result r = tmp.fromJson(doc);
    if (!r) return r;
    if (tmp.roots_.size() != 1) return Result::Fail("الشجرة الجزئية يجب أن تحتوي جذراً واحداً");
    if (all_.size() + tmp.all_.size() > kMaxObjects) return Result::Fail("عدد الكائنات يتجاوز الحد المسموح");
    for (auto& g : tmp.all_)
        if (index_.count(g->id_)) return Result::Fail("معرّف كائن موجود مسبقاً في المشهد");
    GameObject* root = tmp.roots_[0];
    for (auto& g : tmp.all_) {
        g->scene_ = this;
        index_[g->id_] = g.get();
        all_.push_back(std::move(g));
    }
    tmp.all_.clear(); tmp.index_.clear(); tmp.roots_.clear();
    auto& list = parent ? parent->children_ : roots_;
    root->parent_ = parent;
    size_t pos = (index < 0 || static_cast<size_t>(index) > list.size()) ? list.size() : static_cast<size_t>(index);
    list.insert(list.begin() + static_cast<std::ptrdiff_t>(pos), root);
    outRoot = root;
    return Result::Ok();
}

Json Scene::toJson() const {
    Json root = Json::object();
    root.set("format", Json("hindscene"));
    root.set("version", Json(HIND_SCENE_FORMAT_VERSION));
    root.set("name", Json(name_));
    Json objs = Json::array();
    for (auto* g : traverse()) objs.push(objectToJson(g));
    root.set("objects", std::move(objs));
    return root;
}

Result Scene::fromJson(const Json& j) {
    if (!j.isObject() || j.at("format").asString() != "hindscene")
        return Result::Fail("الملف ليس مشهداً صالحاً لـ HIND ENGINE");
    int ver = j.at("version").asInt(-1);
    if (ver < 1) return Result::Fail("إصدار المشهد غير صالح");
    if (ver > HIND_SCENE_FORMAT_VERSION) return Result::Fail("المشهد أُنشئ بإصدار أحدث من المحرك ولا يمكن فتحه");
    const Json& objs = j.at("objects");
    if (!objs.isArray()) return Result::Fail("قائمة الكائنات مفقودة في المشهد");
    if (objs.size() > kMaxObjects) return Result::Fail("عدد الكائنات في المشهد يتجاوز الحد المسموح");

    // نبني في مشهد مؤقت حتى لا يتلف الحالي عند الفشل.
    Scene tmp(j.at("name").asString("Untitled"));
    struct Pending { GameObject* go; Guid parent; };
    std::vector<Pending> pend;
    pend.reserve(objs.size());

    for (size_t i = 0; i < objs.size(); ++i) {
        const Json& o = objs[i];
        std::string where = "الكائن رقم " + std::to_string(i + 1) + ": ";
        if (!o.isObject()) return Result::Fail(where + "ليس كائناً صالحاً");
        Guid id;
        if (!Guid::parse(o.at("id").asString(), id) || id.isNull()) return Result::Fail(where + "معرّف غير صالح");
        if (tmp.index_.count(id)) return Result::Fail(where + "معرّف مكرر");
        const Json& nm = o.at("name");
        if (!nm.isString()) return Result::Fail(where + "الاسم مفقود");
        tmp.all_.push_back(std::make_unique<GameObject>(&tmp, id, nm.asString()));
        GameObject* go = tmp.all_.back().get();
        tmp.index_[id] = go;
        go->active_ = o.at("active").asBool(true);

        const Json& t = o.at("transform");
        if (!t.isObject()) return Result::Fail(where + "التحويل مفقود");
        Vec3 p, s{1, 1, 1};
        if (!vec3FromJson(t.at("position"), p) || !vec3FromJson(t.at("scale"), s)) return Result::Fail(where + "موضع أو مقياس غير صالح");
        const Json& r = t.at("rotation");
        if (!r.isArray() || r.size() != 4) return Result::Fail(where + "دوران غير صالح");
        for (size_t k = 0; k < 4; ++k) if (!r[k].isNumber()) return Result::Fail(where + "دوران غير صالح");
        go->transform.position = p;
        go->transform.scale = s;
        go->transform.rotation = Quat(r[0].asFloat(), r[1].asFloat(), r[2].asFloat(), r[3].asFloat());

        const Json& comps = o.at("components");
        if (!comps.isNull() && !comps.isArray()) return Result::Fail(where + "قائمة المكوّنات غير صالحة");
        for (size_t k = 0; k < comps.size(); ++k) {
            const Json& cj = comps[k];
            std::string type = cj.at("type").asString();
            if (type.empty()) return Result::Fail(where + "مكوّن بلا نوع");
            const Json& data = cj.at("data");
            auto c = ComponentRegistry::instance().create(type);
            if (c) {
                std::string err;
                if (!c->deserialize(data.isNull() ? Json::object() : data, &err))
                    return Result::Fail(where + "المكوّن " + type + ": " + err);
            } else {
                c = std::make_unique<UnknownComponent>(type, data);  // نحفظه كما هو
            }
            go->attach(std::move(c));
        }

        Guid parent;
        const std::string ps = o.at("parent").asString();
        if (!ps.empty() && !Guid::parse(ps, parent)) return Result::Fail(where + "معرّف الأب غير صالح");
        pend.push_back({go, parent});
    }

    for (auto& pd : pend) {
        if (pd.parent.isNull()) { tmp.roots_.push_back(pd.go); continue; }
        GameObject* par = tmp.findById(pd.parent);
        if (!par) return Result::Fail("كائن \"" + pd.go->name_ + "\" يشير إلى أب غير موجود");
        pd.go->parent_ = par;
        par->children_.push_back(pd.go);
    }
    // كشف الحلقات: كل كائن يجب أن يصل إلى جذر خلال عدد محدود من الخطوات
    for (auto& pd : pend) {
        size_t steps = 0;
        for (GameObject* g = pd.go; g; g = g->parent_)
            if (++steps > pend.size()) return Result::Fail("المشهد يحتوي علاقة أب وابن دائرية");
    }

    // نجاح: ننقل المحتوى
    name_ = tmp.name_;
    all_ = std::move(tmp.all_);
    roots_ = std::move(tmp.roots_);
    index_ = std::move(tmp.index_);
    for (auto& g : all_) g->scene_ = this;
    return Result::Ok();
}

}  // namespace hind
