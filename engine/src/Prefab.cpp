#include "hind/Prefab.h"

#include <map>
#include <set>

namespace hind {

Json PrefabInstance::serialize() const {
    Json j = Json::object();
    j.set("source", Json(source.toString()));
    return j;
}
bool PrefabInstance::deserialize(const Json& d, std::string* err) {
    Guid g;
    if (!d.isObject() || !Guid::parse(d.at("source").asString(), g)) { if (err) *err = "معرّف مصدر الـPrefab غير صالح"; return false; }
    source = g;
    return true;
}

namespace {
const char* kFmt = "hindprefab";

Json copyWith(const Json& obj, const std::string& key, Json value) {
    Json o = Json::object();
    bool done = false;
    for (auto& m : obj.members()) {
        if (m.first == key) { o.set(key, value); done = true; } else o.set(m.first, m.second);
    }
    if (!done) o.set(key, std::move(value));
    return o;
}
Json withoutRootLink(const Json& obj) {
    Json comps = Json::array();
    for (auto& c : obj.at("components").items())
        if (c.at("type").asString() != "PrefabInstance") comps.push(c);
    return copyWith(obj, "components", std::move(comps));
}
Json wrap(const std::string& name, Json objects) {
    Json d = Json::object();
    d.set("format", Json(kFmt));
    d.set("version", Json(1));
    d.set("name", Json(name));
    d.set("objects", std::move(objects));
    return d;
}
}  // namespace

Json makePrefab(const Scene& scene, const GameObject* root, const std::string& name) {
    Json src = scene.subtreeToJson(root), out = Json::array();
    for (size_t i = 0; i < src.size(); ++i) out.push(i == 0 ? withoutRootLink(src[i]) : src[i]);
    return wrap(name, std::move(out));
}

Result prefabFromScene(const Scene& scene, const std::string& name, Json& out, std::vector<std::string>& warnings) {
    Json all = scene.toJson().at("objects");
    if (all.size() == 0) return Result::Fail("المشهد فارغ؛ لا يوجد ما يُحوَّل إلى Prefab");
    std::vector<size_t> roots;
    for (size_t i = 0; i < all.size(); ++i) if (all[i].at("parent").asString().empty()) roots.push_back(i);
    if (roots.size() == 1) {
        Json arr = Json::array();
        for (size_t i = 0; i < all.size(); ++i) arr.push(i == roots[0] ? withoutRootLink(all[i]) : all[i]);
        out = wrap(name, std::move(arr));
        return Result::Ok();
    }
    Guid wid = Guid::generate();
    Json w = Json::object();
    w.set("id", Json(wid.toString())); w.set("name", Json(name)); w.set("active", Json(true)); w.set("parent", Json(std::string()));
    Json t = Json::object(); t.set("position", vec3ToJson({0, 0, 0}));
    Json rot = Json::array(); for (double v : {0.0, 0.0, 0.0, 1.0}) rot.push(Json(v));
    t.set("rotation", std::move(rot)); t.set("scale", vec3ToJson({1, 1, 1}));
    w.set("transform", std::move(t)); w.set("components", Json::array());
    Json arr = Json::array(); arr.push(std::move(w));
    std::set<size_t> rs(roots.begin(), roots.end());
    for (size_t i = 0; i < all.size(); ++i) arr.push(rs.count(i) ? copyWith(withoutRootLink(all[i]), "parent", Json(wid.toString())) : all[i]);
    warnings.push_back("المشهد يحوي " + std::to_string(roots.size()) + " جذور؛ جُمعت تحت جذر واحد باسم \"" + name + "\"");
    out = wrap(name, std::move(arr));
    return Result::Ok();
}

Result validatePrefab(const Json& d) {
    if (!d.isObject() || d.at("format").asString() != kFmt) return Result::Fail("الملف ليس Prefab صالحاً لـ HIND ENGINE");
    int ver = d.at("version").asInt(-1);
    if (ver < 1) return Result::Fail("إصدار الـPrefab غير صالح");
    if (ver > 1) return Result::Fail("الـPrefab أُنشئ بإصدار أحدث من المحرك");
    const Json& objs = d.at("objects");
    if (!objs.isArray() || objs.size() == 0) return Result::Fail("الـPrefab لا يحوي كائنات");
    if (objs.size() > kMaxPrefabObjects) return Result::Fail("عدد كائنات الـPrefab يتجاوز الحد المسموح");
    std::set<std::string> ids;
    for (size_t i = 0; i < objs.size(); ++i) {
        Guid g;
        if (!objs[i].isObject() || !Guid::parse(objs[i].at("id").asString(), g) || g.isNull()) return Result::Fail("Prefab: كائن رقم " + std::to_string(i + 1) + " بمعرّف غير صالح");
        if (!ids.insert(objs[i].at("id").asString()).second) return Result::Fail("Prefab: معرّف مكرر");
    }
    int roots = 0;
    for (size_t i = 0; i < objs.size(); ++i) {
        const std::string& p = objs[i].at("parent").asString();
        if (p.empty()) ++roots;
        else if (!ids.count(p)) return Result::Fail("Prefab: كائن يشير إلى أب غير موجود");
    }
    if (roots != 1) return Result::Fail("الـPrefab يجب أن يحوي جذراً واحداً (وُجد " + std::to_string(roots) + ")");
    return Result::Ok();
}

Result instantiatePrefab(Scene& scene, const Json& prefab, GameObject* parent, const Guid& source, GameObject*& outRoot, int index) {
    outRoot = nullptr;
    Result v = validatePrefab(prefab);
    if (!v) return v;
    std::map<std::string, std::string> remap;
    for (auto& o : prefab.at("objects").items()) remap[o.at("id").asString()] = Guid::generate().toString();
    Json objs = Json::array();
    for (auto& o : prefab.at("objects").items()) {
        Json n = copyWith(o, "id", Json(remap[o.at("id").asString()]));
        const std::string& p = o.at("parent").asString();
        if (!p.empty()) n = copyWith(n, "parent", Json(remap[p]));
        objs.push(std::move(n));
    }
    GameObject* root = nullptr;
    Result r = scene.insertSubtree(objs, parent, index, root);
    if (!r) return r;
    if (!source.isNull()) {
        if (auto* pi = root->getComponent<PrefabInstance>()) pi->source = source;
        else root->addComponent<PrefabInstance>()->source = source;
    }
    outRoot = root;
    return Result::Ok();
}

}  // namespace hind
