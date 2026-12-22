#include "hind/import/UnityConvert.h"
#include "hind/Animation.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>

#include "hind/Component.h"
#include "hind/import/UnityYaml.h"

namespace hind {
namespace {

float fin(double v, float def) { return std::isfinite(v) ? static_cast<float>(v) : def; }
float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

Vec3 v3(const YNode& n, Vec3 def) {
    if (!n.isMap()) return def;
    return Vec3{fin(n.at("x").num(def.x), def.x), fin(n.at("y").num(def.y), def.y), fin(n.at("z").num(def.z), def.z)};
}

Json toJson(const YNode& n) {
    switch (n.kind) {
        case YNode::Kind::Null: return Json();
        case YNode::Kind::Scalar: return Json(n.s);
        case YNode::Kind::Seq: { Json a = Json::array(); for (auto& x : n.seq) a.push(toJson(x)); return a; }
        case YNode::Kind::Map: { Json o = Json::object(); for (auto& kv : n.map) o.set(kv.first, toJson(kv.second)); return o; }
    }
    return Json();
}

// عنصر من قائمة "مفرد المفتاح" مثل m_Floats: [- _Metallic: 0.3]
const YNode* listProp(const YNode& list, const std::string& key) {
    for (auto& it : list.seq) if (it.isMap() && !it.map.empty() && it.map[0].first == key) return &it.map[0].second;
    return nullptr;
}

bool isHex32(const std::string& s) {
    if (s.size() != 32) return false;
    for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    return true;
}

std::string stemOf(const std::string& path) {
    size_t sl = path.find_last_of('/'); std::string f = sl == std::string::npos ? path : path.substr(sl + 1);
    size_t dot = f.rfind('.'); return dot == std::string::npos ? f : f.substr(0, dot);
}

}  // namespace

std::string unityMetaGuid(const std::string& meta) {
    size_t i = 0;
    while (i < meta.size()) {
        size_t e = meta.find('\n', i); std::string line = meta.substr(i, e == std::string::npos ? std::string::npos : e - i);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("guid:", 0) == 0) {
            size_t a = line.find_first_not_of(' ', 5); std::string v = a == std::string::npos ? "" : line.substr(a);
            while (!v.empty() && v.back() == ' ') v.pop_back();
            return isHex32(v) ? v : "";
        }
        if (e == std::string::npos) break;
        i = e + 1;
    }
    return "";
}

// ---------------------------------------------------------------- الخامات
Result convertUnityMaterial(const std::string& yaml, const std::string& name, const UnityRefs& refs, Json& out, ConvertReport& rep) {
    std::vector<UnityDoc> docs;
    Result pr = parseUnityYaml(yaml, docs);
    if (!pr) return pr;
    const UnityDoc* md = nullptr;
    for (auto& d : docs) if (d.className == "Material") { md = &d; break; }
    if (!md) return Result::Fail("الملف ليس خامة Unity (لا يوجد مستند Material)");
    const YNode& b = md->body;
    const YNode& sp = b.at("m_SavedProperties");
    const YNode& floats = sp.at("m_Floats");
    const YNode& colors = sp.at("m_Colors");
    const YNode& texs = sp.at("m_TexEnvs");
    auto getF = [&](const char* k, double def, bool* found = nullptr) {
        const YNode* n = listProp(floats, k); if (found) *found = n != nullptr; return n ? n->num(def) : def; };
    auto getC = [&](const char* k, const float def[4], float outc[4]) -> bool {
        const YNode* n = listProp(colors, k);
        for (int i = 0; i < 4; ++i) outc[i] = def[i];
        if (!n || !n->isMap()) return false;
        outc[0] = fin(n->at("r").num(def[0]), def[0]); outc[1] = fin(n->at("g").num(def[1]), def[1]);
        outc[2] = fin(n->at("b").num(def[2]), def[2]); outc[3] = fin(n->at("a").num(def[3]), def[3]);
        return true;
    };

    std::string shaderGuid = b.at("m_Shader").at("guid").str();
    int64_t shaderFile = b.at("m_Shader").at("fileID").i64(0);
    bool standard = shaderGuid == kUnityBuiltinExtraGuid && shaderFile == 46;
    out = Json::object();
    out.set("format", Json("hindmaterial")); out.set("version", Json(1));
    out.set("name", Json(b.at("m_Name").str().empty() ? name : b.at("m_Name").str()));
    out.set("shader", Json("Standard"));
    Json src = Json::object(); src.set("unityShaderGuid", Json(shaderGuid)); src.set("unityShaderFileID", Json(shaderFile)); out.set("source", std::move(src));
    if (!standard) {
        rep.partial = true;
        std::string sp2 = refs.pathOf ? refs.pathOf(shaderGuid) : "";
        rep.warn(sp2.empty() ? "الخامة \"" + name + "\" تستخدم Shader غير Standard (URP/HDRP/مدمج آخر)؛ حُوّلت الخصائص الأساسية فقط"
                             : "الخامة \"" + name + "\" تستخدم Shader مخصصاً (" + sp2 + ") لم يُحوَّل؛ حُوّلت الخصائص الأساسية فقط");
    }

    const float white[4] = {1, 1, 1, 1}; float col[4];
    if (!getC("_Color", white, col)) getC("_BaseColor", white, col);
    Json bc = Json::array(); for (int i = 0; i < 4; ++i) bc.push(Json(clamp01(col[i]))); out.set("baseColor", std::move(bc));
    out.set("metallic", Json(clamp01(fin(getF("_Metallic", 0), 0))));
    bool hasG = false; double sm = getF("_Glossiness", 0.5, &hasG); if (!hasG) sm = getF("_Smoothness", 0.5);
    out.set("roughness", Json(clamp01(1.0f - fin(sm, 0.5f))));
    const float black[4] = {0, 0, 0, 1}; float em[4];
    if (getC("_EmissionColor", black, em) && (em[0] > 0 || em[1] > 0 || em[2] > 0)) {
        Json e = Json::array(); for (int i = 0; i < 3; ++i) e.push(Json(std::max(0.0f, em[i]))); out.set("emission", std::move(e));
    }
    bool modeFound = false; int mode = static_cast<int>(getF("_Mode", 0, &modeFound));
    out.set("renderMode", Json(mode == 1 ? "cutout" : (mode == 2 ? "fade" : (mode == 3 ? "transparent" : "opaque"))));
    if (mode == 1) out.set("alphaCutoff", Json(clamp01(fin(getF("_Cutoff", 0.5), 0.5f))));

    Json tex = Json::object();
    static const std::pair<const char*, std::vector<const char*>> slots[] = {
        {"baseColor", {"_MainTex", "_BaseMap"}}, {"normal", {"_BumpMap"}}, {"metallicGloss", {"_MetallicGlossMap"}},
        {"occlusion", {"_OcclusionMap"}}, {"emission", {"_EmissionMap"}}};
    for (auto& s : slots) {
        for (const char* prop : s.second) {
            const YNode* t = listProp(texs, prop);
            if (!t) continue;
            std::string g = t->at("m_Texture").at("guid").str();
            if (g.empty() || t->at("m_Texture").at("fileID").i64(0) == 0) continue;
            Guid hg = refs.hindGuidOf ? refs.hindGuidOf(g) : Guid();
            if (hg.isNull()) { if (g != kUnityBuiltinGuid && g != kUnityBuiltinExtraGuid) rep.warn("خامة \"" + name + "\": الخريطة " + prop + " تشير إلى ملف غير موجود/غير مستورد (" + g + ")"); continue; }
            tex.set(s.first, Json(hg.toString()));
            if (std::string(s.first) == "baseColor") {
                Json t2 = Json::array(); t2.push(Json(fin(t->at("m_Scale").at("x").num(1), 1))); t2.push(Json(fin(t->at("m_Scale").at("y").num(1), 1))); out.set("tiling", std::move(t2));
                Json o2 = Json::array(); o2.push(Json(fin(t->at("m_Offset").at("x").num(0), 0))); o2.push(Json(fin(t->at("m_Offset").at("y").num(0), 0))); out.set("offset", std::move(o2));
            }
            break;
        }
    }
    out.set("textures", std::move(tex));
    return Result::Ok();
}

// ---------------------------------------------------------------- المشاهد
Result convertUnityScene(const std::string& yaml, const std::string& sceneName, const UnityRefs& refs, Scene& out, ConvertReport& rep) {
    std::vector<UnityDoc> docs;
    Result pr = parseUnityYaml(yaml, docs);
    if (!pr) return pr;
    registerBuiltinComponents();

    std::map<int64_t, const UnityDoc*> byId;
    std::vector<const UnityDoc*> gos, tfs, prefabs;
    bool sceneSettings = false;
    for (auto& d : docs) {
        if (d.stripped) continue;
        if (d.fileId != 0) byId[d.fileId] = &d;
        if (d.classId == 1) gos.push_back(&d);
        else if (d.classId == 4 || d.classId == 224) tfs.push_back(&d);
        else if (d.classId == 1001) prefabs.push_back(&d);
        else if (d.classId == 104 || d.classId == 157 || d.classId == 196 || d.classId == 29) sceneSettings = true;
    }
    if (gos.empty()) return Result::Fail("المشهد لا يحتوي أي GameObject");

    std::map<int64_t, int64_t> goTf;  // fileID(GO) -> fileID(Transform)
    std::map<int64_t, int64_t> tfGo;
    for (auto* g : gos) for (auto& c : g->body.at("m_Component").seq) {
        int64_t fid = c.at("component").at("fileID").i64(0);
        auto it = byId.find(fid);
        if (it != byId.end() && (it->second->classId == 4 || it->second->classId == 224)) { goTf[g->fileId] = fid; tfGo[fid] = g->fileId; }
    }
    for (auto* t : tfs) { int64_t g = t->body.at("m_GameObject").at("fileID").i64(0); if (g && byId.count(g) && !tfGo.count(t->fileId)) { tfGo[t->fileId] = g; goTf[g] = t->fileId; } }

    // ترتيب الجذور
    std::vector<int64_t> rootTf;
    std::set<int64_t> seenRoot;
    auto isRoot = [&](const UnityDoc* t) {
        int64_t f = t->body.at("m_Father").at("fileID").i64(0);
        return (f == 0 || !byId.count(f)) && tfGo.count(t->fileId);
    };
    for (auto& d : docs) if (d.classId == 1660057539 && !d.stripped)
        for (auto& r : d.body.at("m_Roots").seq) { int64_t f = r.at("fileID").i64(0); auto it = byId.find(f); if (it != byId.end() && isRoot(it->second) && seenRoot.insert(f).second) rootTf.push_back(f); }
    for (auto* t : tfs) if (isRoot(t) && seenRoot.insert(t->fileId).second) rootTf.push_back(t->fileId);

    if (out.objectCount() != 0) return Result::Fail("يجب تمرير مشهد فارغ للتحويل");
    out.setName(sceneName);

    std::set<int64_t> visited;
    std::map<std::string, int> unknownCounts;
    int nativeComps = 0;
    auto unknown = [&](GameObject* go, const std::string& typeName, Json data) {
        go->addComponent(std::make_unique<UnknownComponent>(typeName, std::move(data))); unknownCounts[typeName]++;
    };
    auto builtinMeshName = [](int64_t fid) {
        switch (fid) { case 10202: return std::string("Cube"); case 10206: return std::string("Cylinder"); case 10207: return std::string("Sphere");
            case 10208: return std::string("Capsule"); case 10209: return std::string("Plane"); case 10210: return std::string("Quad"); }
        return "Builtin(" + std::to_string(fid) + ")";
    };

    std::string err;
    std::function<bool(int64_t, GameObject*, int)> build = [&](int64_t goId, GameObject* parent, int depth) -> bool {
        if (depth > 512) { err = "تداخل أعمق من المسموح في تسلسل المشهد"; return false; }
        if (out.objectCount() >= Scene::kMaxObjects) { err = "عدد كائنات المشهد يتجاوز الحد المسموح"; return false; }
        auto git = byId.find(goId); if (git == byId.end() || !visited.insert(goId).second) return true;
        const UnityDoc& g = *git->second;
        std::string nm = g.body.at("m_Name").str(); if (nm.empty()) nm = "GameObject";
        GameObject* go = out.createObject(nm, parent);
        if (!go) { err = "تعذّر إنشاء كائن"; return false; }
        go->setActive(g.body.at("m_IsActive").boolean(true));
        auto tit = byId.find(goTf[goId]);
        if (tit != byId.end()) {
            const YNode& t = tit->second->body;
            Vec3 pos = v3(t.at("m_LocalPosition"), {0, 0, 0}), sc = v3(t.at("m_LocalScale"), {1, 1, 1});
            const YNode& q = t.at("m_LocalRotation");
            float qx = fin(q.at("x").num(0), 0), qy = fin(q.at("y").num(0), 0), qz = fin(q.at("z").num(0), 0), qw = fin(q.at("w").num(1), 1);
            float len = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
            go->transform.position = pos; go->transform.scale = sc;
            go->transform.rotation = len < 1e-6f ? Quat(0, 0, 0, 1) : Quat(qx / len, qy / len, qz / len, qw / len);
            if (tit->second->classId == 224) rep.warn("RectTransform (واجهة UI) عُومل كـ Transform عادي؛ تخطيط UI يُعالَج في المرحلة 10");
        }
        std::string tag = g.body.at("m_TagString").str(); int layer = static_cast<int>(g.body.at("m_Layer").i64(0));
        if ((!tag.empty() && tag != "Untagged") || layer != 0) {
            Json d = Json::object(); d.set("tag", Json(tag)); d.set("layer", Json(layer));
            go->addComponent(std::make_unique<UnknownComponent>("Unity.GameObjectInfo", std::move(d)));
        }
        // المكوّنات
        std::vector<const UnityDoc*> comps;
        for (auto& c : g.body.at("m_Component").seq) { auto it = byId.find(c.at("component").at("fileID").i64(0)); if (it != byId.end()) comps.push_back(it->second); }
        const UnityDoc* meshFilter = nullptr; const UnityDoc* meshRenderer = nullptr;
        for (auto* c : comps) { if (c->classId == 33) meshFilter = c; if (c->classId == 23) meshRenderer = c; }
        for (auto* c : comps) {
            const YNode& b = c->body;
            switch (c->classId) {
                case 4: case 224: break;
                case 33: if (meshRenderer) break; [[fallthrough]];
                default: {
                    if (c->classId == 20) {
                        auto* cam = go->addComponent<Camera>(); ++nativeComps;
                        cam->fovDeg = fin(b.at("field of view").num(60), 60); cam->nearPlane = fin(b.at("near clip plane").num(0.3), 0.3f);
                        cam->farPlane = fin(b.at("far clip plane").num(1000), 1000); cam->orthographic = b.at("orthographic").boolean(false);
                        cam->orthoSize = fin(b.at("orthographic size").num(5), 5);
                    } else if (c->classId == 108) {
                        auto* l = go->addComponent<Light>(); ++nativeComps;
                        int t = static_cast<int>(b.at("m_Type").i64(1));
                        l->kind = t == 0 ? Light::Kind::Spot : (t == 1 ? Light::Kind::Directional : Light::Kind::Point);
                        if (t >= 3) rep.warn("أضواء المساحة (Area) غير مدعومة؛ حُوّلت إلى Point");
                        l->color = Vec3{fin(b.at("m_Color").at("r").num(1), 1), fin(b.at("m_Color").at("g").num(1), 1), fin(b.at("m_Color").at("b").num(1), 1)};
                        l->intensity = fin(b.at("m_Intensity").num(1), 1); l->range = fin(b.at("m_Range").num(10), 10); l->spotAngleDeg = fin(b.at("m_SpotAngle").num(30), 30);
                        const YNode& sh = b.at("m_Shadows"); l->castShadows = (sh.isMap() ? sh.at("m_Type").i64(2) : sh.i64(2)) != 0;
                    } else if (c->classId == 54) {
                        auto* r = go->addComponent<Rigidbody>(); ++nativeComps;
                        r->mass = fin(b.at("m_Mass").num(1), 1);
                        r->drag = fin((b.find("m_Drag") ? b.at("m_Drag") : b.at("m_LinearDamping")).num(0), 0);
                        r->angularDrag = fin((b.find("m_AngularDrag") ? b.at("m_AngularDrag") : b.at("m_AngularDamping")).num(0.05), 0.05f);
                        r->useGravity = b.at("m_UseGravity").boolean(true); r->isKinematic = b.at("m_IsKinematic").boolean(false);
                    } else if (c->classId == 65) {
                        auto* bc = go->addComponent<BoxCollider>(); ++nativeComps;
                        bc->center = v3(b.at("m_Center"), {0, 0, 0}); bc->size = v3(b.at("m_Size"), {1, 1, 1}); bc->isTrigger = b.at("m_IsTrigger").boolean(false);
                    } else if (c->classId == 135) {
                        auto* sc2 = go->addComponent<SphereCollider>(); ++nativeComps;
                        sc2->center = v3(b.at("m_Center"), {0, 0, 0}); sc2->radius = std::max(fin(b.at("m_Radius").num(0.5), 0.5f), 0.0001f);
                        sc2->isTrigger = b.at("m_IsTrigger").boolean(false);
                    } else if (c->classId == 136) {
                        auto* cc = go->addComponent<CapsuleCollider>(); ++nativeComps;
                        cc->center = v3(b.at("m_Center"), {0, 0, 0}); cc->radius = std::max(fin(b.at("m_Radius").num(0.5), 0.5f), 0.0001f);
                        cc->height = fin(b.at("m_Height").num(2), 2); cc->isTrigger = b.at("m_IsTrigger").boolean(false);
                        if (cc->height < 2 * cc->radius) { cc->height = 2 * cc->radius; rep.partial = true; rep.warn("ارتفاع الكبسولة في \"" + nm + "\" أصغر من قطرها؛ صُحّح"); }
                        if (b.at("m_Direction").i64(1) != 1) { rep.partial = true; rep.warn("محور الكبسولة في \"" + nm + "\" ليس Y؛ الكبسولة تدعم محور Y فقط وحُوّلت إليه"); }
                    } else if (c->classId == 23) {
                        auto* mr = go->addComponent<MeshRenderer>(); ++nativeComps;
                        int shadowMode = static_cast<int>(b.at("m_CastShadows").i64(1));
                        mr->castShadows = shadowMode != 0; mr->receiveShadows = b.at("m_ReceiveShadows").boolean(true);
                        if (meshFilter) {
                            const YNode& m = meshFilter->body.at("m_Mesh");
                            std::string mg = m.at("guid").str(); int64_t mf = m.at("fileID").i64(0);
                            if (mg == kUnityBuiltinGuid) {
                                Json d = Json::object(); d.set("name", Json(builtinMeshName(mf))); d.set("fileID", Json(mf));
                                unknown(go, "Unity.BuiltinMesh", std::move(d)); rep.partial = true;
                                rep.warn("مجسمات Unity المدمجة (Cube/Sphere/...) غير متوفرة في HIND بعد؛ حُفظ اسمها كبيانات");
                            } else if (!mg.empty() && mf != 0) {
                                Guid hg = refs.hindGuidOf ? refs.hindGuidOf(mg) : Guid();
                                if (hg.isNull()) rep.warn("MeshFilter في \"" + nm + "\" يشير إلى ملف غير موجود/غير مستورد (" + mg + ")"); else mr->mesh = hg;
                            }
                        }
                        const YNode& mats = b.at("m_Materials"); bool first = true;
                        if (mats.size() > 1) rep.warn("\"" + nm + "\": عدة خامات على مجسم واحد؛ استُخدمت الأولى فقط");
                        for (auto& m : mats.seq) {
                            if (!first) break;
                            first = false;
                            std::string g2 = m.at("guid").str();
                            if (g2.empty() || g2 == kUnityBuiltinGuid || g2 == kUnityBuiltinExtraGuid || m.at("fileID").i64(0) == 0) continue;
                            Guid hg = refs.hindGuidOf ? refs.hindGuidOf(g2) : Guid();
                            if (hg.isNull()) rep.warn("خامة في \"" + nm + "\" غير موجودة/غير محوّلة (" + g2 + ")"); else mr->material = hg;
                        }
                    } else {
                        std::string cn = c->className.empty() ? "Class" + std::to_string(c->classId) : c->className;
                        Json d = Json::object(); d.set("unityClassId", Json(c->classId)); d.set("unityFileId", Json(c->fileId));
                        Json props = toJson(b); if (props.isObject()) { Json p2 = Json::object(); for (auto& kv : props.members()) if (kv.first != "m_GameObject") p2.set(kv.first, kv.second); props = std::move(p2); }
                        if (c->classId == 114) {
                            std::string sg = b.at("m_Script").at("guid").str();
                            d.set("scriptGuid", Json(sg)); d.set("scriptPath", Json(refs.pathOf ? refs.pathOf(sg) : ""));
                        }
                        d.set("properties", std::move(props));
                        unknown(go, "Unity." + cn, std::move(d)); rep.partial = true;
                    }
                }
            }
        }
        // الأبناء
        if (tit != byId.end()) for (auto& ch : tit->second->body.at("m_Children").seq) {
            auto cit = byId.find(ch.at("fileID").i64(0));
            if (cit == byId.end()) continue;
            auto gg = tfGo.find(cit->first); if (gg == tfGo.end()) continue;
            if (!build(gg->second, go, depth + 1)) return false;
        }
        return true;
    };
    for (int64_t rt : rootTf) if (!build(tfGo[rt], nullptr, 0)) return Result::Fail(err);

    for (auto* p : prefabs) {
        std::string sg = p->body.at("m_SourcePrefab").at("guid").str();
        std::string sp = refs.pathOf ? refs.pathOf(sg) : "";
        GameObject* go = out.createObject(sp.empty() ? "PrefabInstance" : stemOf(sp), nullptr);
        if (!go) continue;
        Json d = Json::object(); d.set("sourcePrefabGuid", Json(sg)); d.set("sourcePrefabPath", Json(sp));
        d.set("modifications", Json(static_cast<int>(p->body.at("m_Modification").at("m_Modifications").size())));
        go->addComponent(std::make_unique<UnknownComponent>("Unity.PrefabInstance", std::move(d))); unknownCounts["Unity.PrefabInstance"]++;
        rep.partial = true;
    }
    if (!prefabs.empty()) rep.warn("نسخ Prefab (" + std::to_string(prefabs.size()) + ") لم تُوسَّع؛ وُضع مكانها كائن بديل يحمل مرجع الـPrefab (تُدعم في المرحلة 6)");
    if (sceneSettings) { rep.partial = true; rep.warn("إعدادات المشهد (Skybox/Lightmap/NavMesh/Occlusion) لم تُحوَّل"); }
    if (!unknownCounts.empty()) rep.warn("مكوّنات Unity غير المدعومة حُفظت كبيانات خام ولا تعمل بعد (انظر الإحصاءات)");
    rep.warn("Unity يستخدم نظام إحداثيات أيسر: القيم نُقلت كما هي بلا قلب محاور؛ يُراجَع عند ربط الـRenderer (المرحلة 5)");
    Json uc = Json::object(); for (auto& kv : unknownCounts) uc.set(kv.first, Json(kv.second));
    rep.stats.set("gameObjects", Json(static_cast<int>(out.objectCount()))); rep.stats.set("nativeComponents", Json(nativeComps)); rep.stats.set("unknownComponents", std::move(uc));
    if (out.objectCount() == 0) return Result::Fail("لم يُنشأ أي كائن (لا توجد Transforms مترابطة)");
    return Result::Ok();
}

// ---------------------------------------------------------------- تحليل C#
namespace {

std::string sanitizeCs(const std::string& s) {
    std::string o = s;
    size_t i = 0, n = s.size();
    auto blank = [&](size_t a, size_t b) { for (size_t k = a; k < b && k < n; ++k) if (o[k] != '\n') o[k] = ' '; };
    while (i < n) {
        char c = s[i];
        if (c == '/' && i + 1 < n && s[i + 1] == '/') { size_t e = s.find('\n', i); if (e == std::string::npos) e = n; blank(i, e); i = e; }
        else if (c == '/' && i + 1 < n && s[i + 1] == '*') { size_t e = s.find("*/", i + 2); e = e == std::string::npos ? n : e + 2; blank(i, e); i = e; }
        else if (c == '@' && i + 1 < n && s[i + 1] == '"') {
            size_t j = i + 2; while (j < n) { if (s[j] == '"') { if (j + 1 < n && s[j + 1] == '"') { j += 2; continue; } break; } ++j; }
            blank(i, j + 1); i = j + 1;
        } else if (c == '"') {
            size_t j = i + 1; while (j < n && s[j] != '"' && s[j] != '\n') { if (s[j] == '\\') ++j; ++j; }
            blank(i, j + 1); i = j + 1;
        } else if (c == '\'') {
            size_t j = i + 1; while (j < n && s[j] != '\'' && s[j] != '\n') { if (s[j] == '\\') ++j; ++j; }
            blank(i, j + 1); i = j + 1;
        } else ++i;
    }
    return o;
}
bool idc(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
bool hasWord(const std::string& s, const std::string& w) {
    size_t p = 0;
    while ((p = s.find(w, p)) != std::string::npos) { bool l = p == 0 || !idc(s[p - 1]); bool r = p + w.size() >= s.size() || !idc(s[p + w.size()]); if (l && r) return true; p += w.size(); }
    return false;
}
std::string trim(const std::string& s) { size_t a = s.find_first_not_of(" \t\r\n"); if (a == std::string::npos) return ""; size_t b = s.find_last_not_of(" \t\r\n"); return s.substr(a, b - a + 1); }
const std::set<std::string>& lifecycleNames() {
    static const std::set<std::string> s = {"Awake", "Start", "Update", "FixedUpdate", "LateUpdate", "OnEnable", "OnDisable", "OnDestroy", "OnGUI", "OnValidate", "Reset",
        "OnCollisionEnter", "OnCollisionStay", "OnCollisionExit", "OnTriggerEnter", "OnTriggerStay", "OnTriggerExit",
        "OnCollisionEnter2D", "OnCollisionStay2D", "OnCollisionExit2D", "OnTriggerEnter2D", "OnTriggerStay2D", "OnTriggerExit2D",
        "OnMouseDown", "OnMouseUp", "OnMouseEnter", "OnMouseExit", "OnBecameVisible", "OnBecameInvisible", "OnApplicationQuit", "OnApplicationPause"};
    return s;
}

void processMember(std::string stmt, bool braceFollows, Json& lifecycle, Json& fields, std::set<std::string>& seenLc) {
    stmt = trim(stmt);
    bool serializeAttr = false;
    while (!stmt.empty() && stmt[0] == '[') {
        int d = 0; size_t i = 0;
        for (; i < stmt.size(); ++i) { if (stmt[i] == '[') ++d; else if (stmt[i] == ']' && --d == 0) break; }
        if (i >= stmt.size()) return;
        if (stmt.substr(0, i + 1).find("SerializeField") != std::string::npos) serializeAttr = true;
        stmt = trim(stmt.substr(i + 1));
    }
    if (stmt.empty()) return;
    size_t paren = stmt.find('('), eq = stmt.find('=');
    if (paren != std::string::npos && (eq == std::string::npos || paren < eq)) {
        size_t e = paren; while (e > 0 && stmt[e - 1] == ' ') --e;
        size_t b = e; while (b > 0 && idc(stmt[b - 1])) --b;
        std::string name = stmt.substr(b, e - b);
        if (lifecycleNames().count(name) && seenLc.insert(name).second) lifecycle.push(Json(name));
        return;
    }
    if (braceFollows && eq == std::string::npos) return;  // خاصية أو نوع متداخل
    if (eq != std::string::npos) stmt = trim(stmt.substr(0, eq));
    static const std::set<std::string> mods = {"public", "private", "protected", "internal", "static", "readonly", "const", "volatile", "new", "virtual", "override", "abstract", "sealed", "extern", "unsafe", "event"};
    bool isPublic = false, skip = false; std::string rem = stmt;
    for (;;) {
        rem = trim(rem); size_t sp = rem.find_first_of(" \t\r\n"); std::string w = rem.substr(0, sp);
        if (!mods.count(w)) break;
        if (w == "public") isPublic = true;
        if (w == "static" || w == "const" || w == "readonly" || w == "event") skip = true;
        if (sp == std::string::npos) { rem.clear(); break; } rem = rem.substr(sp);
    }
    rem = trim(rem); if (skip || rem.empty()) return;
    size_t ls = rem.find_last_of(" \t\r\n"); if (ls == std::string::npos) return;
    std::string name = trim(rem.substr(ls)), type = trim(rem.substr(0, ls));
    size_t comma = name.find(','); if (comma != std::string::npos) name = name.substr(0, comma);
    if (name.empty() || type.empty() || !std::all_of(name.begin(), name.end(), idc) || std::isdigit(static_cast<unsigned char>(name[0]))) return;
    if (type == "class" || type == "struct" || type == "enum" || type == "interface" || type == "using" || type == "return") return;
    if (!isPublic && !serializeAttr) return;
    Json f = Json::object(); f.set("name", Json(name)); f.set("type", Json(type)); f.set("serialized", Json(isPublic ? "public" : "SerializeField"));
    fields.push(std::move(f));
}

}  // namespace

Json analyzeCSharp(const std::string& source) {
    std::string s = sanitizeCs(source);
    Json result = Json::object(); Json classes = Json::array();
    size_t n = s.size(), pos = 0;
    while ((pos = s.find("class", pos)) != std::string::npos) {
        size_t at = pos; pos += 5;
        if ((at > 0 && idc(s[at - 1])) || (pos < n && idc(s[pos]))) continue;
        size_t i = pos; while (i < n && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        size_t nb = i; while (i < n && idc(s[i])) ++i;
        if (i == nb || std::isdigit(static_cast<unsigned char>(s[nb]))) continue;
        std::string name = s.substr(nb, i - nb);
        while (i < n && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        if (i < n && s[i] == '<') { int d = 0; for (; i < n; ++i) { if (s[i] == '<') ++d; else if (s[i] == '>' && --d == 0) { ++i; break; } } }
        while (i < n && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        std::string base;
        if (i < n && s[i] == ':') {
            ++i; while (i < n && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
            size_t bb = i; while (i < n && (idc(s[i]) || s[i] == '.')) ++i;
            base = s.substr(bb, i - bb); size_t dot = base.rfind('.'); if (dot != std::string::npos) base = base.substr(dot + 1);
        }
        size_t brace = s.find('{', i);
        if (brace == std::string::npos) continue;
        // جسم الصنف
        Json lifecycle = Json::array(), fields = Json::array(); std::set<std::string> seenLc;
        int depth = 0; std::string stmt; bool skipSemi = false; size_t k = brace;
        for (; k < n; ++k) {
            char c = s[k];
            if (c == '{') {
                ++depth;
                if (depth == 2) {
                    bool hasEq = stmt.find('=') != std::string::npos;
                    processMember(stmt, true, lifecycle, fields, seenLc);
                    stmt.clear(); skipSemi = hasEq;
                }
                continue;
            }
            if (c == '}') { --depth; if (depth == 0) break; if (depth == 1) { stmt.clear(); } continue; }
            if (depth == 1) {
                if (c == ';') { if (skipSemi) skipSemi = false; else processMember(stmt, false, lifecycle, fields, seenLc); stmt.clear(); }
                else stmt.push_back(c);
            }
        }
        Json cj = Json::object(); cj.set("name", Json(name)); cj.set("base", Json(base));
        cj.set("kind", Json(base == "MonoBehaviour" || base == "NetworkBehaviour" ? "MonoBehaviour" : (base == "ScriptableObject" ? "ScriptableObject" : (base == "Editor" || base == "EditorWindow" ? "Editor" : "class"))));
        cj.set("lifecycle", std::move(lifecycle)); cj.set("fields", std::move(fields));
        classes.push(std::move(cj));
        pos = brace + 1;
    }
    result.set("classes", std::move(classes));

    Json risky = Json::array(); std::set<std::string> seen;
    auto flag = [&](const std::string& api) { if (seen.insert(api).second) risky.push(Json(api)); };
    auto has = [&](const char* t) { return s.find(t) != std::string::npos; };
    if (has("System.IO") || has("File.Read") || has("File.Write") || has("File.Delete") || has("File.Open") || has("File.Copy") || has("Directory.Delete") || has("Directory.Create")) flag("System.IO");
    if (has("Process.Start")) flag("Process.Start");
    if (has("DllImport")) flag("DllImport");
    if (has("System.Reflection") || has("Assembly.Load") || has("Activator.CreateInstance")) flag("System.Reflection");
    if (has("System.Net") || has("WebClient") || has("HttpClient") || has("TcpClient") || has("UnityWebRequest")) flag("Network");
    if (has("Marshal.")) flag("Marshal");
    if (hasWord(s, "unsafe")) flag("unsafe");
    result.set("risky", std::move(risky));
    return result;
}


// ---------------------------------------------------------------- .anim
Result convertUnityAnimation(const std::string& yaml, const std::string& name, Json& out, ConvertReport& rep) {
    std::vector<UnityDoc> docs;
    Result pr = parseUnityYaml(yaml, docs);
    if (!pr) return pr;
    const UnityDoc* ad = nullptr;
    for (auto& d : docs) if (d.className == "AnimationClip") { ad = &d; break; }
    if (!ad) return Result::Fail("الملف ليس حركة Unity (لا يوجد مستند AnimationClip)");
    const YNode& b = ad->body;
    AnimationClip clip; clip.name = name;
    auto safePath = [](const std::string& p) {
        if (p.size() > 256 || (!p.empty() && (p.front() == '/' || p.back() == '/')) || p.find('\\') != std::string::npos) return false;
        size_t s = 0;
        while (!p.empty() && s <= p.size()) {
            size_t e = p.find('/', s); if (e == std::string::npos) e = p.size();
            std::string seg = p.substr(s, e - s);
            if (seg.empty() || seg == "." || seg == "..") return false;
            s = e + 1;
        }
        return true;
    };
    bool slopeWarned = false;
    // يجمع مفاتيح منحنى: (زمن، قيمة) مرتبة ومدمجة المكررات
    auto readKeys = [&](const YNode& curve, const char* comp, std::vector<Key>& keys) {
        const YNode& seq = curve.at("curve").at("m_Curve");
        bool merged = false;
        for (auto& k : seq.seq) {
            float t = fin(k.at("time").num(0), 0), v;
            const YNode& val = k.at("value");
            v = fin(val.isMap() ? val.at(comp).num(0) : val.num(0), 0);
            if (t < 0) { rep.partial = true; rep.warn("مفتاح بزمن سالب تُجوهل"); continue; }
            for (const char* sl : {"inSlope", "outSlope"}) {
                const YNode& s = k.at(sl);
                double sv = s.isMap() ? s.at(comp).num(0) : s.num(0);
                if (std::isfinite(sv) && std::fabs(sv) > 1e-6 && !slopeWarned) { slopeWarned = true; rep.partial = true; rep.warn("مماسات منحنيات Unity تُجوهل؛ الاستيفاء خطي"); }
            }
            bool replaced = false;
            for (auto& e : keys) if (e.time == t) { e.value = v; replaced = true; merged = true; }
            if (!replaced) keys.push_back({t, v});
        }
        std::stable_sort(keys.begin(), keys.end(), [](const Key& x, const Key& y) { return x.time < y.time; });
        if (merged) { rep.partial = true; rep.warn("مفاتيح بأزمنة مكررة دُمجت (آخر قيمة)"); }
    };
    auto addVec = [&](const char* listName, const char* prop) {
        for (auto& c : b.at(listName).seq) {
            std::string path = c.at("path").str();
            if (!safePath(path)) { rep.partial = true; rep.warn("مسار حركة غير آمن تُجوهل: " + path); continue; }
            for (const char* comp : {"x", "y", "z"}) {
                Track tr; tr.path = path; tr.property = std::string(prop) + "." + comp; tr.curve.interp = Interp::Linear;
                readKeys(c, comp, tr.curve.keys);
                if (!tr.curve.keys.empty()) clip.tracks.push_back(std::move(tr));
            }
        }
    };
    addVec("m_PositionCurves", "position");
    addVec("m_EulerCurves", "rotation");
    addVec("m_ScaleCurves", "scale");
    if (b.at("m_RotationCurves").size() > 0) { rep.partial = true; rep.warn("منحنيات دوران Quaternion غير مدعومة؛ استخدم Euler Angles (تُجوهل)"); }
    for (auto& c : b.at("m_FloatCurves").seq) {
        std::string path = c.at("path").str(), attr = c.at("attribute").str();
        if (attr != "m_IsActive") { rep.partial = true; rep.warn("منحنى غير مدعوم تُجوهل: " + attr); continue; }
        if (!safePath(path)) { rep.partial = true; rep.warn("مسار حركة غير آمن تُجوهل: " + path); continue; }
        Track tr; tr.path = path; tr.property = "active"; tr.curve.interp = Interp::Step;
        readKeys(c, "x", tr.curve.keys);
        if (!tr.curve.keys.empty()) clip.tracks.push_back(std::move(tr));
    }
    const YNode& st = b.at("m_AnimationClipSettings");
    clip.loop = st.at("m_LoopTime").boolean(false);
    clip.duration = fin(st.at("m_StopTime").num(0), 0);
    if (clip.duration < 0) clip.duration = 0;
    Json j = clip.toJson(); AnimationClip check; std::string e;
    if (!AnimationClip::fromJson(j, check, &e)) return Result::Fail("تعذّر تكوين Clip صالح: " + e);
    out = check.toJson();
    return Result::Ok();
}

}  // namespace hind
