#include "hind/Project.h"

#include <cerrno>
#include <csignal>
#if !defined(_WIN32)
#include <unistd.h>
#endif

#include "hind/Log.h"
#include "hind/Version.h"

namespace hind {
namespace stdfs = std::filesystem;

static const char* kProjectFile = "project.hind.json";

static long currentPid() {
#if defined(_WIN32)
    return 1;
#else
    return static_cast<long>(getpid());
#endif
}
static bool pidAlive(long pid) {
#if defined(_WIN32)
    (void)pid;
    return false;
#else
    if (pid <= 0) return false;
    return kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
#endif
}

Project::~Project() {
    if (locked_) {
        std::error_code ec;
        stdfs::remove(root_ / "Library" / "session.lock", ec);
    }
}

static Json defaultSceneJson() {
    Scene s("Main");
    GameObject* cam = s.createObject("Main Camera");
    cam->transform.position = {0, 1, 10};  // ينظر نحو -z (اتفاقية OpenGL)
    cam->addComponent<Camera>();
    GameObject* light = s.createObject("Directional Light");
    light->transform.rotation = Quat::fromEulerDeg({-50, 30, 0});
    light->addComponent<Light>();
    return s.toJson();
}

Result Project::create(const stdfs::path& root, const std::string& name, std::unique_ptr<Project>& out) {
    if (name.empty() || name.size() > 64) return Result::Fail("اسم المشروع يجب أن يكون بين 1 و64 حرفاً");
    for (unsigned char c : name)
        if (c < 0x20) return Result::Fail("اسم المشروع يحتوي أحرفاً غير مسموحة");
    std::error_code ec;
    if (stdfs::exists(root / kProjectFile, ec)) return Result::Fail("يوجد مشروع بالفعل في هذا المجلد");
    if (stdfs::exists(root, ec)) {
        if (!stdfs::is_directory(root, ec)) return Result::Fail("المسار المحدد ليس مجلداً");
        if (!stdfs::is_empty(root, ec)) return Result::Fail("المجلد غير فارغ؛ اختر مجلداً فارغاً لإنشاء المشروع");
    }
    for (const char* d : {"Assets/Scenes", "Assets/Scripts", "Assets/Models", "Assets/Textures", "Assets/Audio",
                          "Assets/Materials", "Assets/Prefabs", "Library", "ProjectSettings"}) {
        stdfs::create_directories(root / d, ec);
        if (ec) return Result::Fail(std::string("تعذّر إنشاء المجلد: ") + d);
    }
    Json p = Json::object();
    p.set("format", Json("hindproject"));
    p.set("formatVersion", Json(HIND_PROJECT_FORMAT_VERSION));
    p.set("name", Json(name));
    p.set("engineVersion", Json(HIND_ENGINE_VERSION));
    p.set("defaultScene", Json("Assets/Scenes/Main.hscene"));
    std::string err;
    if (!fs::writeFileAtomic(root / kProjectFile, p.dump(2), &err)) return Result::Fail(err);

    Json ps = Json::object();
    ps.set("packageId", Json("com.hindgame.mygame"));
    ps.set("version", Json("1.0.0"));
    ps.set("orientation", Json("landscape"));
    ps.set("minAndroidSdk", Json(24));
    ps.set("targetAndroidSdk", Json(34));
    ps.set("quality", Json("Medium"));
    if (!fs::writeFileAtomic(root / "ProjectSettings" / "ProjectSettings.json", ps.dump(2), &err)) return Result::Fail(err);

    if (!fs::writeFileAtomic(root / "Assets/Scenes/Main.hscene", defaultSceneJson().dump(2), &err)) return Result::Fail(err);
    return open(root, out);
}

Result Project::open(const stdfs::path& root, std::unique_ptr<Project>& out) {
    std::unique_ptr<Project> p(new Project());
    p->root_ = stdfs::weakly_canonical(root);
    p->assets_ = AssetDatabase(p->root_);
    Result r = p->initOpen();
    if (!r) return r;
    out = std::move(p);
    return Result::Ok();
}

Result Project::initOpen() {
    std::string txt, err;
    if (!fs::readFile(root_ / kProjectFile, txt, &err, 4 * 1024 * 1024)) return Result::Fail("ملف المشروع غير موجود أو تعذّرت قراءته");
    Json j;
    if (!Json::parse(txt, j, &err)) return Result::Fail("ملف المشروع تالف: " + err);
    if (j.at("format").asString() != "hindproject") return Result::Fail("هذا المجلد ليس مشروع HIND ENGINE");
    info_.formatVersion = j.at("formatVersion").asInt(0);
    if (info_.formatVersion < 1) return Result::Fail("إصدار صيغة المشروع غير صالح");
    if (info_.formatVersion > HIND_PROJECT_FORMAT_VERSION)
        return Result::Fail("المشروع أُنشئ بإصدار أحدث من المحرك؛ حدّث HIND ENGINE أولاً");
    info_.name = j.at("name").asString();
    info_.engineVersion = j.at("engineVersion").asString();
    info_.defaultScene = j.at("defaultScene").asString();
    if (info_.name.empty()) return Result::Fail("اسم المشروع مفقود في ملف المشروع");
    if (!info_.defaultScene.empty() && !fs::isSafeRelativePath(info_.defaultScene)) return Result::Fail("مسار المشهد الافتراضي غير آمن");

    std::error_code ec;
    stdfs::create_directories(root_ / "Library", ec);
    if (!stdfs::is_directory(root_ / "Assets", ec)) return Result::Fail("مجلد Assets مفقود");
    Result lr = acquireLock();
    if (!lr) return lr;

    assets_.load();
    ScanReport rep;
    Result sr = assets_.scan(rep);
    if (!sr) return sr;
    Log::info("فحص الأصول: " + rep.summaryAr());
    return Result::Ok();
}

Result Project::acquireLock() {
    stdfs::path lock = root_ / "Library" / "session.lock";
    std::error_code ec;
    if (stdfs::exists(lock, ec)) {
        std::string t;
        long pid = 0;
        if (fs::readFile(lock, t, nullptr, 64)) pid = std::strtol(t.c_str(), nullptr, 10);
        if (pidAlive(pid)) return Result::Fail("المشروع مفتوح بالفعل في عملية أخرى");
        crashed_ = true;
        Log::warn("الجلسة السابقة لم تُغلق بشكل سليم؛ تحقق من النسخ التلقائية");
    }
    std::string err;
    if (!fs::writeFileAtomic(lock, std::to_string(currentPid()), &err)) return Result::Fail(err);
    locked_ = true;
    return Result::Ok();
}

std::optional<stdfs::path> Project::scenePath(const std::string& rel, std::string& err) const {
    if (!fs::isSafeRelativePath(rel) || rel.rfind("Assets/", 0) != 0 || stdfs::path(rel).extension() != ".hscene") {
        err = "مسار المشهد غير صالح: يجب أن يكون داخل Assets وبامتداد .hscene";
        return std::nullopt;
    }
    auto p = fs::resolveInside(root_, rel);
    if (!p) err = "مسار المشهد يخرج من مجلد المشروع";
    return p;
}

stdfs::path Project::recoveryPath(const std::string& rel) const {
    std::string flat = rel;
    for (auto& c : flat) if (c == '/') c = '_';
    return root_ / "Library" / "Recovery" / (flat + ".autosave");
}

Result Project::saveScene(const Scene& s, const std::string& rel) {
    std::string err;
    auto p = scenePath(rel, err);
    if (!p) return Result::Fail(err);
    if (!fs::writeFileAtomic(*p, s.toJson().dump(2), &err, /*keepBackup=*/true)) return Result::Fail(err);
    std::error_code ec;
    stdfs::remove(recoveryPath(rel), ec);
    ScanReport rep;
    assets_.scan(rep);  // يضيف .meta للمشهد الجديد
    return Result::Ok();
}

Result Project::loadScene(const std::string& rel, Scene& out) {
    std::string err;
    auto p = scenePath(rel, err);
    if (!p) return Result::Fail(err);
    std::string txt;
    if (!fs::readFile(*p, txt, &err, 256ull * 1024 * 1024)) return Result::Fail("تعذّر قراءة المشهد: " + err);
    Json j;
    if (!Json::parse(txt, j, &err)) {
        // محاولة النسخة الاحتياطية
        return Result::Fail("ملف المشهد تالف (" + err + ")؛ توجد نسخة احتياطية بجانبه بامتداد .bak");
    }
    return out.fromJson(j);
}

Result Project::autosaveScene(const Scene& s, const std::string& rel) {
    std::string err;
    if (!scenePath(rel, err)) return Result::Fail(err);
    if (!fs::writeFileAtomic(recoveryPath(rel), s.toJson().dump(), &err)) return Result::Fail(err);
    return Result::Ok();
}

bool Project::hasRecovery(const std::string& rel) const {
    std::string err;
    auto p = scenePath(rel, err);
    if (!p) return false;
    std::error_code ec;
    stdfs::path rp = recoveryPath(rel);
    if (!stdfs::exists(rp, ec)) return false;
    if (!stdfs::exists(*p, ec)) return true;
    return stdfs::last_write_time(rp, ec) > stdfs::last_write_time(*p, ec);
}

Result Project::loadRecovery(const std::string& rel, Scene& out) {
    std::string txt, err;
    if (!fs::readFile(recoveryPath(rel), txt, &err)) return Result::Fail("لا توجد نسخة استرداد لهذا المشهد");
    Json j;
    if (!Json::parse(txt, j, &err)) return Result::Fail("نسخة الاسترداد تالفة: " + err);
    return out.fromJson(j);
}

Result Project::discardRecovery(const std::string& rel) {
    std::error_code ec;
    stdfs::remove(recoveryPath(rel), ec);
    return Result::Ok();
}

}  // namespace hind
