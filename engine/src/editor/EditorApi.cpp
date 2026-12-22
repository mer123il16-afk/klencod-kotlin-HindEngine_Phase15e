#include "hind/editor/EditorApi.h"
#include "hind/Animation.h"
#include "hind/Physics.h"
#include "hind/PlaySession.h"
#include "hind/Ship.h"
#include "hind/render/Builtin.h"

#include <algorithm>
#include <functional>

#include "hind/Log.h"
#include "hind/Prefab.h"
#include "hind/Version.h"
#include "hind/editor/SceneViewRender.h"

namespace hind {
namespace {

Json okJson() { Json j = Json::object(); j.set("ok", Json(true)); return j; }
Json errJson(const std::string& e) { Json j = Json::object(); j.set("ok", Json(false)); j.set("error", Json(e)); return j; }
Json fromResult(const Result& r) { return r ? okJson() : errJson(r.error); }

bool getGuid(const Json& a, const char* key, Guid& out) { return Guid::parse(a.at(key).asString(), out) && !out.isNull(); }

bool numArray3(const Json& j, Vec3& out) { return vec3FromJson(j, out); }

Json hierarchyJson(EngineSession& s) {
    Json arr = Json::array();
    Editor& ed = s.editor();
    std::function<void(const GameObject*, int)> walk = [&](const GameObject* g, int depth) {
        Json o = Json::object();
        o.set("id", Json(g->id().toString()));
        o.set("name", Json(g->name()));
        o.set("depth", Json(depth));
        o.set("active", Json(g->active()));
        o.set("selected", Json(ed.isSelected(g->id())));
        o.set("children", Json(static_cast<int>(g->children().size())));
        arr.push(std::move(o));
        for (auto* c : g->children()) walk(c, depth + 1);
    };
    for (auto* r : s.scene().roots()) walk(r, 0);
    Json j = okJson();
    j.set("nodes", std::move(arr));
    return j;
}

Json statusJson(EngineSession& s) {
    Editor& ed = s.editor();
    Json j = okJson();
    j.set("engine", Json(std::string(HIND_ENGINE_NAME) + " " + HIND_ENGINE_VERSION));
    j.set("hasProject", Json(s.hasProject()));
    j.set("project", Json(s.hasProject() ? s.project()->info().name : std::string()));
    j.set("dirty", Json(s.dirty()));
    j.set("canUndo", Json(ed.history.canUndo()));
    j.set("canRedo", Json(ed.history.canRedo()));
    j.set("undoLabel", Json(ed.history.undoLabel()));
    j.set("redoLabel", Json(ed.history.redoLabel()));
    j.set("tool", Json(toolName(ed.tool)));
    j.set("snap", Json(ed.snapEnabled));
    j.set("selectionCount", Json(static_cast<int>(ed.selection().size())));
    j.set("objectCount", Json(static_cast<int>(s.scene().objectCount())));
    j.set("crashedLastSession", Json(s.hasProject() && s.project()->crashedLastSession()));
    j.set("recovered", Json(s.hasProject() && s.dirty() && !ed.history.isDirty()));
    return j;
}

Json inspectorJson(EngineSession& s, const Guid& id) {
    GameObject* g = s.scene().findById(id);
    if (!g) return errJson("الكائن غير موجود");
    Json j = okJson();
    j.set("id", Json(id.toString()));
    j.set("name", Json(g->name()));
    j.set("active", Json(g->active()));
    Json t = Json::object();
    t.set("position", vec3ToJson(g->transform.position));
    t.set("rotationEuler", vec3ToJson(g->transform.rotation.toEulerDeg()));
    t.set("scale", vec3ToJson(g->transform.scale));
    j.set("transform", std::move(t));
    Json comps = Json::array();
    int i = 0;
    for (auto& c : g->components()) {
        Json o = Json::object();
        o.set("index", Json(i++));
        o.set("type", Json(c->typeName()));
        o.set("data", c->serialize());
        comps.push(std::move(o));
    }
    j.set("components", std::move(comps));
    Json addable = Json::array();
    for (auto& n : ComponentRegistry::instance().names()) addable.push(Json(n));
    j.set("addable", std::move(addable));
    return j;
}

}  // namespace

EditorApi::EditorApi(EngineSession& s) : s_(s) {}
EditorApi::~EditorApi() = default;

std::string EditorApi::call(const std::string& cmd, const std::string& argsJson) {
    Json args = Json::object();
    if (!argsJson.empty()) {
        std::string err;
        if (!Json::parse(argsJson, args, &err) || !args.isObject()) return errJson("معاملات غير صالحة: " + err).dump();
    }
    return call(cmd, args).dump();
}

ImportManager* EditorApi::importManager() {
    Project* p = s_.project();
    if (!p) { im_.reset(); imProject_ = nullptr; return nullptr; }
    if (p != imProject_) { im_ = std::make_unique<ImportManager>(*p); imProject_ = p; }
    return im_.get();
}

Scene* EditorApi::playScene() { return (play_ && play_->state() != PlayState::Stopped) ? play_->scene() : nullptr; }

std::vector<float> EditorApi::renderLines(float w, float h) {
    if (Scene* ps = playScene()) {   // أثناء التشغيل: نرسم نسخة التشغيل بكاميرا المحرر وبلا تحديد/مقابض
        Editor view(*ps); view.camera = s_.editor().camera;
        return flattenLines(buildSceneViewLines(view, w, h));
    }
    return flattenLines(buildSceneViewLines(s_.editor(), w, h));
}

Json EditorApi::call(const std::string& cmd, const Json& a) {
    Editor& ed = s_.editor();
    auto needProject = [&]() { return s_.hasProject(); };
    if (cmd.rfind("project.", 0) != 0 && cmd != "status" && cmd != "console" && !needProject())
        return errJson("لا يوجد مشروع مفتوح");

    // ---------------- المشروع
    if (cmd == "status") return statusJson(s_);
    if (cmd == "project.create" || cmd == "project.open" || cmd == "project.close") { im_.reset(); imProject_ = nullptr; if (play_) play_->stop(); }
    if (cmd == "project.create") return fromResult(s_.createProject(a.at("path").asString(), a.at("name").asString()));
    if (cmd == "project.open") return fromResult(s_.openProject(a.at("path").asString()));
    if (cmd == "project.close") { s_.closeProject(); return okJson(); }
    if (cmd == "project.save") return fromResult(s_.save());
    if (cmd == "project.scan") {
        std::string sum;
        Result r = s_.scanAssets(sum);
        Json j = fromResult(r);
        if (r) j.set("summary", Json(sum));
        return j;
    }

    // ---------------- الأصول
    if (cmd == "assets.list") {
        AssetType t = assetTypeFromName(a.at("type").asString("Unknown"));
        Json arr = Json::array();
        for (auto& r : s_.project()->assets().query(t, a.at("filter").asString())) {
            Json o = Json::object();
            o.set("guid", Json(r.guid.toString())); o.set("path", Json(r.path));
            o.set("type", Json(assetTypeName(r.type))); o.set("size", Json(r.size));
            arr.push(std::move(o));
        }
        Json j = okJson();
        j.set("assets", std::move(arr));
        return j;
    }

    // ---------------- الاستيراد
    if (cmd.rfind("import.", 0) == 0 || cmd == "assets.reimport" || cmd == "assets.preview" || cmd == "assets.missingRefs") {
        Project* proj = s_.project();
        ImportManager* im = importManager();
        if (!proj || !im) return errJson("لا يوجد مشروع مفتوح");
        if (cmd == "import.analyze") {
            std::string path = a.at("path").asString();
            if (path.empty()) return errJson("المسار مطلوب");
            Analysis an;
            Result r = im->analyze(path, an);
            if (!r) return errJson(r.error);
            Json j = okJson(); j.set("analysis", an.toJson()); return j;
        }
        if (cmd == "import.run") {
            std::string id = a.at("id").asString();
            if (id.empty()) return errJson("معرّف الاستيراد مطلوب");
            std::vector<std::string> sel;
            for (auto& x : a.at("selected").items()) sel.push_back(x.asString());
            ImportReport rep;
            Result r = im->run(id, sel, rep);
            if (!r) return errJson(r.error);
            Json j = okJson(); j.set("report", rep.toJson()); return j;
        }
        if (cmd == "import.cancel") {
            std::string id = a.at("id").asString();
            if (id.empty()) return errJson("معرّف الاستيراد مطلوب");
            return fromResult(im->cancel(id));
        }
        auto findRec = [&](const Json& args, AssetRecord& out) -> bool {
            Guid g;
            if (Guid::parse(args.at("guid").asString(), g)) { if (auto* r = proj->assets().findByGuid(g)) { out = *r; return true; } }
            if (auto* r = proj->assets().findByPath(args.at("path").asString())) { out = *r; return true; }
            return false;
        };
        auto statusJson = [](const AssetImportResult& r) {
            Json o = Json::object(); o.set("status", Json(importStatusName(r.status))); o.set("note", Json(r.note));
            o.set("skipped", Json(r.skipped)); o.set("info", r.info);
            Json w = Json::array(); for (auto& x : r.warnings) w.push(Json(x));
            o.set("warnings", std::move(w)); return o;
        };
        if (cmd == "assets.reimport") {
            if (a.at("all").asBool(false)) {
                int re = 0, sk = 0, failed = 0;
                for (auto& rec : proj->assets().all()) {
                    if (rec.type != AssetType::Model && rec.type != AssetType::Texture && rec.type != AssetType::Audio) continue;
                    AssetImportResult r = importAsset(*proj, rec, false);
                    if (r.skipped) ++sk; else ++re;
                    if (r.status == ImportStatus::Failed) ++failed;
                }
                Json j = okJson(); j.set("reimported", Json(re)); j.set("skipped", Json(sk)); j.set("failed", Json(failed)); return j;
            }
            AssetRecord rec;
            if (!findRec(a, rec)) return errJson("الأصل غير موجود");
            Json j = okJson(); j.set("result", statusJson(importAsset(*proj, rec, a.at("force").asBool(false)))); return j;
        }
        if (cmd == "assets.preview") {
            AssetRecord rec;
            if (!findRec(a, rec)) return errJson("الأصل غير موجود");
            std::string txt; Json info;
            if (!fs::readFile(proj->root() / "Library/ImportInfo" / (rec.guid.toString() + ".json"), txt, nullptr, 4 << 20) || !Json::parse(txt, info))
                return errJson("لم يُستورد هذا الأصل بعد");
            Json j = okJson(); j.set("path", Json(rec.path)); j.set("type", Json(assetTypeName(rec.type)));
            j.set("status", info.at("status")); j.set("note", info.at("note")); j.set("info", info.at("info")); j.set("warnings", info.at("warnings"));
            return j;
        }
        if (cmd == "assets.missingRefs") {  // ملفات مرتبطة بنماذج (mtl/bin/خامات) لم تعد موجودة
            Json arr = Json::array();
            for (auto& rec : proj->assets().query(AssetType::Model)) {
                std::string txt; Json info;
                if (!fs::readFile(proj->root() / "Library/ImportInfo" / (rec.guid.toString() + ".json"), txt, nullptr, 4 << 20) || !Json::parse(txt, info)) continue;
                for (auto& ref : info.at("info").at("externalRefs").items()) {
                    std::string rp = std::filesystem::path(rec.path).parent_path().generic_string() + "/" + ref.asString();
                    if (!proj->assets().findByPath(rp)) {
                        Json o = Json::object(); o.set("asset", Json(rec.path)); o.set("missing", Json(ref.asString())); arr.push(std::move(o));
                    }
                }
            }
            Json j = okJson(); j.set("missing", std::move(arr)); return j;
        }
    }

    // ---------------- Prefab
    if (cmd.rfind("prefab.", 0) == 0) {
        Project* pr = s_.project();
        if (!pr) return errJson("لا يوجد مشروع مفتوح");
        namespace stdfs = std::filesystem;
        auto loadAsset = [&](const std::string& ref, Json& doc, AssetRecord& rec, std::string& err) -> bool {
            const AssetRecord* r = nullptr;
            Guid g;
            if (Guid::parse(ref, g)) r = pr->assets().findByGuid(g);
            else if (fs::isSafeRelativePath(ref)) r = pr->assets().findByPath(ref);
            if (!r || r->type != AssetType::Prefab) { err = "أصل الـPrefab غير موجود"; return false; }
            std::string text, e2;
            if (!fs::readFile(pr->root() / r->path, text, &e2, 64ull << 20)) { err = "تعذّرت قراءة الـPrefab: " + e2; return false; }
            if (!Json::parse(text, doc, &e2)) { err = "ملف الـPrefab تالف (JSON غير صالح)"; return false; }
            Result v = validatePrefab(doc);
            if (!v) { err = v.error; return false; }
            rec = *r;
            return true;
        };
        auto pickInstanceIndex = [&](GameObject* g) -> int {
            for (size_t i = 0; i < g->components().size(); ++i) if (std::string(g->components()[i]->typeName()) == "PrefabInstance") return (int)i;
            return -1;
        };
        if (cmd == "prefab.instantiate") {
            std::string ref = a.at("asset").asString();
            if (ref.empty()) return errJson("حدد الأصل (asset)");
            Json doc; AssetRecord rec; std::string err;
            if (!loadAsset(ref, doc, rec, err)) return errJson(err);
            Guid parent;
            if (a.has("parent") && !a.at("parent").asString().empty()) {
                if (!getGuid(a, "parent", parent) || !s_.scene().findById(parent)) return errJson("معرّف الأب غير صالح");
            }
            Result r = ed.instantiatePrefab(doc, rec.guid, parent);
            Json j = fromResult(r);
            if (r && ed.primary()) j.set("id", Json(ed.primary()->id().toString()));
            return j;
        }
        Guid id;
        if (!getGuid(a, "id", id)) return errJson("معرّف غير صالح");
        GameObject* go = s_.scene().findById(id);
        if (!go) return errJson("الكائن غير موجود");
        if (cmd == "prefab.create") {
            std::string name = a.at("name").asString(go->name());
            bool nameOk = !name.empty() && name.size() <= 64 && name[0] != '.';
            for (unsigned char c : name) if (!(std::isalnum(c) || c >= 0x80 || c == ' ' || c == '_' || c == '-' || c == '.')) nameOk = false;
            if (name.find("..") != std::string::npos) nameOk = false;
            if (!nameOk) return errJson("اسم الـPrefab غير صالح (حروف وأرقام ومسافة و _ - . فقط)");
            std::string rel = "Assets/Prefabs/" + name + ".hprefab";
            if (stdfs::exists(pr->root() / rel) || pr->assets().findByPath(rel)) return errJson("يوجد Prefab بهذا الاسم؛ اختر اسماً آخر (لا نستبدل ملفاً موجوداً)");
            std::error_code ec;
            stdfs::create_directories(pr->root() / "Assets/Prefabs", ec);
            std::string werr;
            if (!fs::writeFileAtomic(pr->root() / rel, makePrefab(s_.scene(), go, name).dump(), &werr)) return errJson("تعذّرت كتابة الـPrefab: " + werr);
            ScanReport sr; pr->assets().scan(sr);
            const AssetRecord* rec = pr->assets().findByPath(rel);
            if (!rec) return errJson("كُتب الملف لكن تعذّر تسجيله في قاعدة الأصول");
            // ربط المصدر بالأصل الجديد (أو تحديث الربط القديم)
            Json link = Json::object(); link.set("source", Json(rec->guid.toString()));
            int idx = pickInstanceIndex(go);
            Result lr = idx >= 0 ? ed.setComponentData(id, (size_t)idx, link) : ed.addComponent(id, "PrefabInstance");
            if (lr && idx < 0) lr = ed.setComponentData(id, go->components().size() - 1, link);
            if (!lr) return errJson("أُنشئ الـPrefab لكن تعذّر ربط الكائن به: " + lr.error);
            Json j = okJson(); j.set("path", Json(rel)); j.set("guid", Json(rec->guid.toString()));
            return j;
        }
        if (cmd == "prefab.unpack") {
            int idx = pickInstanceIndex(go);
            if (idx < 0) return errJson("الكائن ليس نسخة من Prefab");
            return fromResult(ed.removeComponent(id, (size_t)idx));
        }
        if (cmd == "prefab.apply") {
            int idx = pickInstanceIndex(go);
            if (idx < 0) return errJson("الكائن ليس نسخة من Prefab");
            auto* pi = static_cast<PrefabInstance*>(go->components()[(size_t)idx].get());
            const AssetRecord* rec = pr->assets().findByGuid(pi->source);
            if (!rec || !stdfs::exists(pr->root() / rec->path)) return errJson("أصل الـPrefab لم يعد موجوداً؛ لن يُعاد إنشاؤه تلقائياً");
            std::string name = stdfs::path(rec->path).stem().string(), werr;
            if (!fs::writeFileAtomic(pr->root() / rec->path, makePrefab(s_.scene(), go, name).dump(), &werr, true)) return errJson("تعذّرت كتابة الـPrefab: " + werr);
            ScanReport sr; pr->assets().scan(sr);
            return okJson();
        }
        return errJson("أمر Prefab غير معروف");
    }

    // ---------------- الفيزياء (المرحلة 7): للقراءة فقط، لا تعدّل المشهد
    if (cmd == "physics.raycast") {
        Vec3 o, d;
        if (!numArray3(a.at("origin"), o) || !numArray3(a.at("direction"), d)) return errJson("origin/direction يجب أن يكونا [x,y,z]");
        if (d.length() < 1e-9f) return errJson("اتجاه الشعاع صفري");
        float maxD = a.has("maxDistance") ? static_cast<float>(a.at("maxDistance").asNumber(0)) : 1000.0f;
        if (!(maxD > 0) || !std::isfinite(maxD)) return errJson("maxDistance غير صالح");
        PhysicsWorld w; w.build(s_.scene());
        RaycastHit h; bool hit = w.raycast(o, d, maxD, h, a.at("includeTriggers").asBool(false));
        Json j = okJson(); j.set("hit", Json(hit));
        if (hit) {
            j.set("id", Json(h.object->id().toString())); j.set("distance", Json(h.distance));
            j.set("point", vec3ToJson(h.point)); j.set("normal", vec3ToJson(h.normal));
        }
        return j;
    }
    if (cmd == "physics.simulate") {   // محاكاة على لقطة؛ تُعيد الحالة النهائية دون تعديل المشهد
        if (!a.has("seconds")) return errJson("seconds مطلوب");
        double secs = a.at("seconds").asNumber(0), dt = a.has("dt") ? a.at("dt").asNumber(0) : 1.0 / 60;
        if (!(secs > 0 && secs <= 30)) return errJson("seconds يجب أن يكون بين 0 و30");
        if (!(dt >= 1.0 / 240 && dt <= 0.1)) return errJson("dt يجب أن يكون بين 1/240 و0.1");
        PhysicsWorld w; w.build(s_.scene());
        int steps = static_cast<int>(std::ceil(secs / dt)); Json evs = Json::array();
        for (int i = 0; i < steps; ++i) {
            if (!w.step(static_cast<float>(dt))) return errJson("فشلت خطوة المحاكاة");
            for (auto& e : w.events()) {
                if (e.kind == TriggerEvent::Stay) continue;
                Json o = Json::object(); o.set("a", Json(e.a.toString())); o.set("b", Json(e.b.toString()));
                o.set("kind", Json(e.kind == TriggerEvent::Enter ? "enter" : "exit")); o.set("step", Json(i));
                if (evs.size() < 1000) evs.push(std::move(o));
            }
        }
        Json bodies = Json::array();
        for (GameObject* g : s_.scene().traverse()) {
            if (!g->getComponent<Rigidbody>() || !g->activeInHierarchy()) continue;
            Json o = Json::object(); o.set("id", Json(g->id().toString()));
            o.set("position", vec3ToJson(w.positionOf(g->id()))); o.set("velocity", vec3ToJson(w.velocityOf(g->id())));
            bodies.push(std::move(o));
        }
        Json j = okJson(); j.set("steps", Json(steps)); j.set("bodies", std::move(bodies)); j.set("events", std::move(evs));
        return j;
    }

    // ---------------- Play (المرحلة 12): نسخة تشغيل منفصلة عن مشهد المحرر
    if (cmd.rfind("play.", 0) == 0) {
        auto stateName = [&]() { return !play_ ? "stopped" : (play_->state() == PlayState::Running ? "running" : (play_->state() == PlayState::Paused ? "paused" : "stopped")); };
        auto report = [&](Json& j) {
            Json errs = Json::array(); for (auto& e : play_->errors()) if (errs.size() < 50) errs.push(Json(e));
            Json logs = Json::array(); const auto& L = play_->logs(); for (size_t i = L.size() > 50 ? L.size() - 50 : 0; i < L.size(); ++i) logs.push(Json(L[i]));
            j.set("errors", std::move(errs)); j.set("logs", std::move(logs));
            PlayStats st = play_->stats(); Json sj = Json::object(); sj.set("objects", Json(static_cast<int64_t>(st.objects))); sj.set("bodies", Json(static_cast<int64_t>(st.bodies)));
            sj.set("scripts", Json(static_cast<int64_t>(st.scripts))); sj.set("frames", Json(static_cast<int64_t>(st.frames))); sj.set("lastStepMs", Json(st.lastStepMs)); sj.set("avgStepMs", Json(st.avgStepMs)); sj.set("p95StepMs", Json(st.p95StepMs)); sj.set("maxStepMs", Json(st.maxStepMs)); j.set("stats", std::move(sj));
        };
        if (cmd == "play.status") { Json j = okJson(); j.set("state", Json(stateName())); if (play_ && play_->state() != PlayState::Stopped) report(j); return j; }
        if (cmd == "play.start") {
            if (!play_) play_ = std::make_unique<PlaySession>();
            if (play_->state() != PlayState::Stopped) return errJson("الجلسة تعمل بالفعل؛ أوقفها أولاً");
            PlayOptions o = s_.project() ? projectPlayOptions(*s_.project()) : PlayOptions();
            Result r = play_->start(s_.scene(), o); if (!r) return errJson(r.error);
            Json j = okJson(); j.set("state", Json(stateName())); report(j); return j;
        }
        if (!play_ || play_->state() == PlayState::Stopped) return errJson("لا توجد جلسة تشغيل (استخدم play.start)");
        if (cmd == "play.stop") { play_->stop(); Json j = okJson(); j.set("state", Json("stopped")); return j; }
        if (cmd == "play.pause") {
            if (!a.has("paused") || !a.at("paused").isBool()) return errJson("paused (منطقي) مطلوب");
            play_->pause(a.at("paused").asBool(false)); Json j = okJson(); j.set("state", Json(stateName())); return j;
        }
        if (cmd == "play.step") {
            double dt = a.has("dt") ? a.at("dt").asNumber(-1) : 1.0 / 60;
            if (!(dt >= 0 && dt <= 1.0)) return errJson("dt يجب أن يكون بين 0 و1");
            if (!play_->step(static_cast<float>(dt))) return errJson(play_->state() == PlayState::Paused ? "الجلسة متوقفة مؤقتاً" : "فشلت الخطوة");
            Json j = okJson(); j.set("state", Json(stateName())); report(j); return j;
        }
        if (cmd == "play.snapshot") {
            Json objs = Json::array();
            for (GameObject* g : play_->scene()->traverse()) {
                if (objs.size() >= 5000) break;
                Json o = Json::object(); o.set("id", Json(g->id().toString())); o.set("name", Json(g->name())); o.set("active", Json(g->activeInHierarchy()));
                o.set("position", vec3ToJson(g->transform.position)); o.set("rotationEuler", vec3ToJson(g->transform.rotation.toEulerDeg())); o.set("scale", vec3ToJson(g->transform.scale));
                objs.push(std::move(o));
            }
            Json j = okJson(); j.set("objects", std::move(objs)); return j;
        }
        return errJson("أمر play غير معروف: " + cmd);
    }

    // ---------------- القوالب والتصدير (المراحل 13–14)
    if (cmd == "template.list") { Json arr = Json::array(); for (auto& t : projectTemplateIds()) arr.push(Json(t)); Json j = okJson(); j.set("templates", std::move(arr)); return j; }
    if (cmd == "export.game") {
        if (!s_.project()) return errJson("لا يوجد مشروع مفتوح");
        std::string name = a.at("name").asString("");
        if (name.empty() || name.size() > 48 || !fs::isSafeRelativePath(name) || name.find('/') != std::string::npos) return errJson("اسم مجلد التصدير غير صالح");
        ExportOptions eo; eo.packageName = a.at("package").asString(eo.packageName); eo.appName = a.at("appName").asString(s_.project()->info().name);
        eo.versionName = a.at("versionName").asString("1.0"); if (a.has("versionCode")) eo.versionCode = a.at("versionCode").asInt();
        ExportReport rep; Result r = exportGame(*s_.project(), s_.project()->root() / "Exports" / name, eo, rep); if (!r) return errJson(r.error);
        Json j = okJson(); j.set("path", Json("Exports/" + name)); j.set("files", Json(static_cast<int64_t>(rep.files))); j.set("packBytes", Json(static_cast<int64_t>(rep.packBytes)));
        j.set("apkBuilt", Json(false)); Json nt = Json::array(); for (auto& n : rep.notes) nt.push(Json(n)); j.set("notes", std::move(nt)); return j;
    }

    // ---------------- الأنيميشن (المرحلة 8)
    if (cmd.rfind("animation.", 0) == 0) {
        Project* pr = s_.project();
        if (!pr) return errJson("لا يوجد مشروع مفتوح");
        namespace stdfs = std::filesystem;
        auto safeName = [](const std::string& name) {
            bool ok = !name.empty() && name.size() <= 64 && name[0] != '.' && name.find("..") == std::string::npos;
            for (unsigned char c : name) if (!(std::isalnum(c) || c >= 0x80 || c == ' ' || c == '_' || c == '-' || c == '.')) ok = false;
            return ok;
        };
        auto writeNew = [&](const std::string& name, const char* ext, const std::string& text, Json& out) -> std::string {
            if (!safeName(name)) return "اسم الأصل غير صالح (حروف وأرقام ومسافة و _ - . فقط)";
            std::string rel = "Assets/Animations/" + name + ext;
            if (stdfs::exists(pr->root() / rel) || pr->assets().findByPath(rel)) return "يوجد أصل بهذا الاسم؛ اختر اسماً آخر (لا نستبدل ملفاً موجوداً)";
            std::error_code ec; stdfs::create_directories(pr->root() / "Assets/Animations", ec);
            std::string werr;
            if (!fs::writeFileAtomic(pr->root() / rel, text, &werr)) return "تعذّرت الكتابة: " + werr;
            ScanReport sr; pr->assets().scan(sr);
            const AssetRecord* rec = pr->assets().findByPath(rel);
            if (!rec) return "كُتب الملف لكن تعذّر تسجيله في قاعدة الأصول";
            out = okJson(); out.set("path", Json(rel)); out.set("guid", Json(rec->guid.toString()));
            return "";
        };
        if (cmd == "animation.createClip") {
            Json doc = Json::object(); doc.set("format", Json("hindanim")); doc.set("version", Json(1));
            doc.set("name", a.at("name")); doc.set("loop", a.at("loop")); doc.set("tracks", a.at("tracks"));
            if (a.has("duration")) doc.set("duration", a.at("duration"));
            AnimationClip clip; std::string e;
            if (!AnimationClip::fromJson(doc, clip, &e)) return errJson("Clip غير صالح: " + e);
            Json out; std::string er = writeNew(a.at("name").asString(), ".hanim", clip.toJson().dump(), out);
            return er.empty() ? out : errJson(er);
        }
        if (cmd == "animation.createController") {
            Json doc = a; doc.set("format", Json("hindcontroller")); doc.set("version", Json(1));
            AnimatorController c; std::string e;
            if (!AnimatorController::fromJson(doc, c, &e)) return errJson("المتحكم غير صالح: " + e);
            Json out; std::string er = writeNew(a.at("name").asString(), ".hctrl", c.toJson().dump(), out);
            return er.empty() ? out : errJson(er);
        }
        if (cmd == "animation.sample") {   // قراءة فقط: قيم الـClip عند زمن معيّن
            std::string ref = a.at("clip").asString();
            if (!a.at("time").isNumber() || !std::isfinite(a.at("time").asNumber())) return errJson("time مطلوب كرقم");
            const AssetRecord* r = nullptr; Guid g;
            if (Guid::parse(ref, g)) r = pr->assets().findByGuid(g); else if (fs::isSafeRelativePath(ref)) r = pr->assets().findByPath(ref);
            if (!r || r->type != AssetType::Animation || stdfs::path(r->path).extension() != ".hanim") return errJson("الـClip غير موجود");
            std::string text, e; Json doc; AnimationClip clip;
            if (!fs::readFile(pr->root() / r->path, text, &e, 64ull << 20)) return errJson("تعذّرت قراءة الـClip: " + e);
            if (!Json::parse(text, doc, &e) || !AnimationClip::fromJson(doc, clip, &e)) return errJson("ملف الـClip تالف: " + e);
            float t = clip.wrapTime(a.at("time").asFloat()); Json vals = Json::array();
            for (auto& tr : clip.tracks) {
                Json o = Json::object(); o.set("path", Json(tr.path)); o.set("property", Json(tr.property)); o.set("value", Json(tr.curve.evaluate(t)));
                vals.push(std::move(o));
            }
            Json j = okJson(); j.set("time", Json(t)); j.set("values", std::move(vals));
            return j;
        }
        return errJson("أمر أنيميشن غير معروف");
    }

    // ---------------- المشهد والتحديد
    if (cmd == "hierarchy") return hierarchyJson(s_);
    if (cmd == "select") {
        Guid id;
        if (!getGuid(a, "id", id) || !s_.scene().findById(id)) return errJson("الكائن غير موجود");
        ed.select(id, a.at("additive").asBool(false));
        return okJson();
    }
    if (cmd == "clearSelection") { ed.clearSelection(); return okJson(); }
    if (cmd == "create") {
        Guid parent;
        if (a.has("parent") && !a.at("parent").asString().empty() && !getGuid(a, "parent", parent)) return errJson("معرّف الأب غير صالح");
        std::string prim = a.at("primitive").asString();
        Result r;
        if (prim.empty()) r = ed.createObject(a.at("name").asString("GameObject"), parent);
        else {
            BuiltinMesh k;
            if (prim == "cube") k = BuiltinMesh::Cube; else if (prim == "sphere") k = BuiltinMesh::Sphere; else if (prim == "plane") k = BuiltinMesh::Plane;
            else return errJson("نوع المجسّم غير معروف (المتاح: cube, sphere, plane)");
            r = ed.createMeshObject(a.at("name").asString("GameObject"), builtinMeshGuid(k), parent);
        }
        Json j = fromResult(r);
        if (r && ed.primary()) j.set("id", Json(ed.primary()->id().toString()));
        return j;
    }
    if (cmd == "delete") return fromResult(ed.deleteSelection());
    if (cmd == "duplicate") return fromResult(ed.duplicateSelection());
    if (cmd == "rename") { Guid id; if (!getGuid(a, "id", id)) return errJson("معرّف غير صالح"); return fromResult(ed.rename(id, a.at("name").asString())); }
    if (cmd == "setActive") { Guid id; if (!getGuid(a, "id", id)) return errJson("معرّف غير صالح"); return fromResult(ed.setActive(id, a.at("active").asBool(true))); }
    if (cmd == "reparent") {
        Guid id, np;
        if (!getGuid(a, "id", id)) return errJson("معرّف غير صالح");
        if (!a.at("parent").asString().empty() && !getGuid(a, "parent", np)) return errJson("معرّف الأب غير صالح");
        return fromResult(ed.reparent(id, np, a.at("index").asInt(-1)));
    }
    if (cmd == "undo") return ed.undo() ? okJson() : errJson("لا شيء للتراجع عنه");
    if (cmd == "redo") return ed.redo() ? okJson() : errJson("لا شيء للإعادة");

    // ---------------- Inspector
    if (cmd == "inspector") {
        Guid id;
        if (!getGuid(a, "id", id)) { if (!ed.primary()) return errJson("لا يوجد كائن محدد"); id = ed.primary()->id(); }
        return inspectorJson(s_, id);
    }
    if (cmd == "setTransform") {
        Guid id;
        if (!getGuid(a, "id", id)) return errJson("معرّف غير صالح");
        GameObject* g = s_.scene().findById(id);
        if (!g) return errJson("الكائن غير موجود");
        Transform t = g->transform;
        Vec3 v;
        if (a.has("position")) { if (!numArray3(a.at("position"), v)) return errJson("الموضع غير صالح"); t.position = v; }
        if (a.has("rotationEuler")) { if (!numArray3(a.at("rotationEuler"), v)) return errJson("الدوران غير صالح"); t.rotation = Quat::fromEulerDeg(v); }
        if (a.has("scale")) { if (!numArray3(a.at("scale"), v)) return errJson("المقياس غير صالح"); t.scale = v; }
        return fromResult(ed.setTransform(id, t));
    }
    if (cmd == "setComponent") {
        Guid id;
        if (!getGuid(a, "id", id)) return errJson("معرّف غير صالح");
        return fromResult(ed.setComponentData(id, static_cast<size_t>(std::max(0, a.at("index").asInt(-1))), a.at("data")));
    }
    if (cmd == "addComponent") { Guid id; if (!getGuid(a, "id", id)) return errJson("معرّف غير صالح"); return fromResult(ed.addComponent(id, a.at("type").asString())); }
    if (cmd == "removeComponent") { Guid id; if (!getGuid(a, "id", id)) return errJson("معرّف غير صالح"); return fromResult(ed.removeComponent(id, static_cast<size_t>(std::max(0, a.at("index").asInt(-1))))); }

    // ---------------- الأدوات والكاميرا
    if (cmd == "setTool") {
        Tool t = toolFromName(a.at("tool").asString());
        if (t == Tool::None) return errJson("أداة غير معروفة");
        ed.tool = t;
        return okJson();
    }
    if (cmd == "setSnap") {
        ed.snapEnabled = a.at("enabled").asBool(false);
        auto setStep = [&](const char* k, float& dst) { if (a.has(k) && a.at(k).asFloat() > 0) dst = a.at(k).asFloat(); };
        setStep("move", ed.moveSnap); setStep("rotate", ed.rotateSnap); setStep("scale", ed.scaleSnap);
        return okJson();
    }
    if (cmd == "camera.orbit") { ed.camera.orbit(a.at("dx").asFloat(), a.at("dy").asFloat()); return okJson(); }
    if (cmd == "camera.pan") { ed.camera.pan(a.at("dx").asFloat(), a.at("dy").asFloat(), a.at("h").asFloat(1)); return okJson(); }
    if (cmd == "camera.zoom") { ed.camera.zoom(a.at("scale").asFloat(1)); return okJson(); }
    if (cmd == "camera.focus") { ed.focusSelection(); return okJson(); }

    // ---------------- لمس Scene View
    if (cmd == "gizmo.begin") return ed.gizmoBegin(a.at("x").asFloat(), a.at("y").asFloat(), a.at("w").asFloat(1), a.at("h").asFloat(1)) ? okJson() : errJson("لا مقبض هنا");
    if (cmd == "gizmo.drag") { ed.gizmoDrag(a.at("x").asFloat(), a.at("y").asFloat(), a.at("w").asFloat(1), a.at("h").asFloat(1)); return okJson(); }
    if (cmd == "gizmo.end") { ed.gizmoEnd(); return okJson(); }
    if (cmd == "pick") {
        GameObject* g = ed.pick(a.at("x").asFloat(), a.at("y").asFloat(), a.at("w").asFloat(1), a.at("h").asFloat(1));
        if (g) ed.select(g->id(), a.at("additive").asBool(false));
        else if (!a.at("additive").asBool(false)) ed.clearSelection();
        Json j = okJson();
        j.set("id", Json(g ? g->id().toString() : std::string()));
        return j;
    }

    // ---------------- Console
    if (cmd == "console") {
        Json arr = Json::array();
        auto h = Log::history();
        size_t from = h.size() > 200 ? h.size() - 200 : 0;
        for (size_t i = from; i < h.size(); ++i) {
            Json o = Json::object();
            o.set("level", Json(h[i].level == LogLevel::Error ? "error" : (h[i].level == LogLevel::Warning ? "warning" : "info")));
            o.set("message", Json(h[i].message));
            arr.push(std::move(o));
        }
        Json j = okJson();
        j.set("entries", std::move(arr));
        return j;
    }
    if (cmd == "console.clear") { Log::clear(); return okJson(); }

    // ---------------- التخطيط
    if (cmd == "layout.get") { Json j = okJson(); j.set("layout", s_.layout().toJson()); return j; }
    auto layoutOp = [&](Result r) { if (r) s_.saveLayout(); return fromResult(r); };
    if (cmd == "layout.setSceneFraction") return layoutOp(s_.layout().setSceneFraction(a.at("value").asFloat(-1)));
    if (cmd == "layout.setVisible") return layoutOp(s_.layout().setVisible(a.at("id").asString(), a.at("visible").asBool(true)));
    if (cmd == "layout.moveTab") return layoutOp(s_.layout().moveTab(a.at("id").asString(), a.at("order").asInt(0)));
    if (cmd == "layout.setLanguage") return layoutOp(s_.layout().setLanguage(a.at("language").asString()));
    if (cmd == "layout.setActive") return layoutOp(s_.layout().setActive(a.at("id").asString()));
    if (cmd == "layout.setTheme") { s_.layout().darkTheme = a.at("dark").asBool(true); return layoutOp(Result::Ok()); }
    if (cmd == "layout.reset") { s_.layout() = EditorLayout::defaults(); return layoutOp(Result::Ok()); }

    return errJson("أمر غير معروف: " + cmd);
}

}  // namespace hind
