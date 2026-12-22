#include "hind/Ship.h"

#include <zlib.h>

#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <set>

#include "hind/Component.h"
#include "hind/Version.h"

namespace hind {
namespace stdfs = std::filesystem;

namespace {
constexpr uint32_t kMaxEntries = 100000;
constexpr uint64_t kMaxEntry = 256ull * 1024 * 1024, kMaxTotal = 2048ull * 1024 * 1024;
constexpr size_t kMaxPath = 512;

void w16(std::vector<uint8_t>& b, uint16_t v) { b.push_back(v & 255); b.push_back(v >> 8); }
void w32(std::vector<uint8_t>& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back((v >> (8 * i)) & 255); }
void w64(std::vector<uint8_t>& b, uint64_t v) { for (int i = 0; i < 8; ++i) b.push_back((v >> (8 * i)) & 255); }
uint32_t crcOf(const std::vector<uint8_t>& d) { return static_cast<uint32_t>(crc32(0L, d.empty() ? Z_NULL : d.data(), static_cast<uInt>(d.size()))); }
bool pathOk(const std::string& p) { return !p.empty() && p.size() <= kMaxPath && p.find('\\') == std::string::npos && fs::isSafeRelativePath(p); }
}  // namespace

Result packBuild(const std::vector<PackEntry>& in, std::vector<uint8_t>& out) {
    if (in.size() > kMaxEntries) return Result::Fail("عدد الملفات أكبر من الحد");
    std::set<std::string> seen; uint64_t total = 0;
    for (auto& e : in) {
        if (!pathOk(e.path)) return Result::Fail("مسار غير آمن داخل الأرشيف: " + e.path);
        if (!seen.insert(e.path).second) return Result::Fail("مسار مكرر: " + e.path);
        if (e.data.size() > kMaxEntry) return Result::Fail("ملف أكبر من الحد: " + e.path);
        total += e.data.size(); if (total > kMaxTotal) return Result::Fail("الحجم الكلي أكبر من الحد");
    }
    std::vector<uint8_t> b = {'H', 'P', 'A', 'K'}; w32(b, 1); w32(b, static_cast<uint32_t>(in.size()));
    for (auto& e : in) {
        w16(b, static_cast<uint16_t>(e.path.size())); b.insert(b.end(), e.path.begin(), e.path.end());
        w64(b, e.data.size()); w32(b, crcOf(e.data)); b.insert(b.end(), e.data.begin(), e.data.end());
    }
    out = std::move(b); return Result::Ok();
}

Result packParse(const std::vector<uint8_t>& b, std::vector<PackEntry>& out) {
    size_t pos = 0;
    auto need = [&](uint64_t n) { return n <= b.size() - pos; };
    auto r16 = [&]() { uint16_t v = static_cast<uint16_t>(b[pos] | (b[pos + 1] << 8)); pos += 2; return v; };
    auto r32 = [&]() { uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(b[pos + i]) << (8 * i); pos += 4; return v; };
    auto r64 = [&]() { uint64_t v = 0; for (int i = 0; i < 8; ++i) v |= static_cast<uint64_t>(b[pos + i]) << (8 * i); pos += 8; return v; };
    if (b.size() < 12 || std::memcmp(b.data(), "HPAK", 4) != 0) return Result::Fail("ليس أرشيف .hindpack صالحاً");
    pos = 4; uint32_t ver = r32(), count = r32();
    if (ver != 1) return Result::Fail("إصدار الأرشيف غير مدعوم");
    if (count > kMaxEntries) return Result::Fail("عدد الملفات في الأرشيف غير معقول");
    std::vector<PackEntry> res; std::set<std::string> seen; uint64_t total = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (!need(2)) return Result::Fail("أرشيف مبتور"); uint16_t pl = r16();
        if (pl == 0 || pl > kMaxPath || !need(pl)) return Result::Fail("طول مسار غير صالح");
        PackEntry e; e.path.assign(b.begin() + static_cast<long>(pos), b.begin() + static_cast<long>(pos + pl)); pos += pl;
        if (!pathOk(e.path)) return Result::Fail("مسار غير آمن داخل الأرشيف");
        if (!seen.insert(e.path).second) return Result::Fail("مسار مكرر داخل الأرشيف");
        if (!need(12)) return Result::Fail("أرشيف مبتور"); uint64_t sz = r64(); uint32_t crc = r32();
        if (sz > kMaxEntry || !need(sz)) return Result::Fail("حجم ملف غير صالح أو أرشيف مبتور");
        total += sz; if (total > kMaxTotal) return Result::Fail("الحجم الكلي أكبر من الحد");
        e.data.assign(b.begin() + static_cast<long>(pos), b.begin() + static_cast<long>(pos + sz)); pos += sz;
        if (crcOf(e.data) != crc) return Result::Fail("فشل فحص CRC للملف: " + e.path);
        res.push_back(std::move(e));
    }
    if (pos != b.size()) return Result::Fail("بيانات زائدة بعد نهاية الأرشيف");
    out = std::move(res); return Result::Ok();
}

static bool skipPath(const std::string& rel) {
    if (rel.rfind("Library/", 0) == 0 || rel.rfind("Temp/", 0) == 0 || rel.rfind("Exports/", 0) == 0 || rel.rfind("Backups/", 0) == 0 || rel.rfind(".git/", 0) == 0) return true;
    for (const char* s : {".bak", ".tmp", ".lock", ".autosave"}) { size_t n = std::strlen(s); if (rel.size() >= n && rel.compare(rel.size() - n, n, s) == 0) return true; }
    return false;
}

Result packDirectory(const stdfs::path& dir, const stdfs::path& outFile) {
    std::error_code ec;
    if (!stdfs::is_directory(dir, ec)) return Result::Fail("مجلد المصدر غير موجود");
    std::vector<std::string> rels;
    for (stdfs::recursive_directory_iterator it(dir, stdfs::directory_options::none, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_symlink(ec) || !it->is_regular_file(ec)) continue;
        std::string rel = stdfs::relative(it->path(), dir, ec).generic_string();
        if (!skipPath(rel)) rels.push_back(rel);
    }
    if (ec) return Result::Fail("تعذّرت قراءة المجلد");
    std::sort(rels.begin(), rels.end());
    std::vector<PackEntry> ents;
    for (auto& r : rels) {
        std::string text, err; if (!fs::readFile(dir / r, text, &err)) return Result::Fail("تعذّرت قراءة " + r + ": " + err);
        ents.push_back({r, std::vector<uint8_t>(text.begin(), text.end())});
    }
    std::vector<uint8_t> bytes; Result b = packBuild(ents, bytes); if (!b) return b;
    std::string err; if (!fs::writeFileAtomic(outFile, std::string(bytes.begin(), bytes.end()), &err)) return Result::Fail(err);
    return Result::Ok();
}

Result unpackTo(const stdfs::path& packFile, const stdfs::path& dest) {
    std::string raw, err; if (!fs::readFile(packFile, raw, &err, kMaxTotal)) return Result::Fail("تعذّرت قراءة الأرشيف: " + err);
    std::vector<PackEntry> ents; Result p = packParse(std::vector<uint8_t>(raw.begin(), raw.end()), ents); if (!p) return p;
    std::error_code ec;
    for (auto& e : ents) if (stdfs::exists(dest / e.path, ec)) return Result::Fail("الملف موجود مسبقاً (لا استبدال): " + e.path);
    for (auto& e : ents) {
        auto target = fs::resolveInside(dest, e.path); if (!target) return Result::Fail("مسار خارج الوجهة: " + e.path);
        stdfs::create_directories(target->parent_path(), ec);
        if (!fs::writeFileAtomic(*target, std::string(e.data.begin(), e.data.end()), &err)) return Result::Fail(err);
    }
    return Result::Ok();
}

// ---------------- القوالب ----------------
std::vector<std::string> projectTemplateIds() { return {"empty", "basic3d", "physics"}; }

static GameObject* addBox(Scene& s, const char* name, Vec3 pos, Vec3 scale) {
    GameObject* g = s.createObject(name); g->transform.position = pos; g->transform.scale = scale; return g;
}

Result createFromTemplate(const stdfs::path& root, const std::string& name, const std::string& id, std::unique_ptr<Project>& out) {
    auto ids = projectTemplateIds();
    if (std::find(ids.begin(), ids.end(), id) == ids.end()) return Result::Fail("قالب غير معروف: " + id);
    registerBuiltinComponents();
    std::unique_ptr<Project> p; Result r = Project::create(root, name, p); if (!r) return r;
    Scene s("Main");
    if (id != "empty") {
        GameObject* cam = s.createObject("Main Camera"); cam->addComponent<Camera>(); cam->transform.position = Vec3(0, 3, 8);
        GameObject* sun = s.createObject("Sun"); sun->addComponent<Light>(); sun->transform.rotation = Quat::fromEulerDeg(Vec3(50, -30, 0));
        GameObject* floorObj = addBox(s, "Floor", Vec3(0, -0.5f, 0), Vec3(20, 1, 20));
        if (id == "basic3d") {
            floorObj->addComponent<BoxCollider>(); addBox(s, "Cube", Vec3(0, 0.5f, 0), Vec3(1, 1, 1))->addComponent<BoxCollider>();
        } else {   // physics
            floorObj->addComponent<BoxCollider>();
            for (int i = 0; i < 5; ++i) {
                GameObject* b = addBox(s, ("Ball" + std::to_string(i + 1)).c_str(), Vec3(static_cast<float>(i) - 2, 3.0f + i, 0), Vec3(1, 1, 1));
                b->addComponent<SphereCollider>(); b->addComponent<Rigidbody>();
            }
        }
    }
    Result sv = p->saveScene(s, p->info().defaultScene); if (!sv) return sv;
    out = std::move(p); return Result::Ok();
}

// ---------------- التصدير ----------------
Result validatePackageName(const std::string& pkg) {
    static const std::set<std::string> kw = {"abstract","assert","boolean","break","byte","case","catch","char","class","const","continue","default","do","double","else","enum","extends","final","finally","float","for","goto","if","implements","import","instanceof","int","interface","long","native","new","package","private","protected","public","return","short","static","strictfp","super","switch","synchronized","this","throw","throws","transient","try","void","volatile","while","true","false","null"};
    if (pkg.empty() || pkg.size() > 200) return Result::Fail("اسم الحزمة فارغ أو طويل");
    size_t segs = 0, i = 0;
    while (i <= pkg.size()) {
        size_t j = pkg.find('.', i); if (j == std::string::npos) j = pkg.size();
        std::string seg = pkg.substr(i, j - i);
        if (seg.empty()) return Result::Fail("مقطع فارغ في اسم الحزمة");
        if (!(std::isalpha(static_cast<unsigned char>(seg[0])) && static_cast<unsigned char>(seg[0]) < 128)) return Result::Fail("كل مقطع يجب أن يبدأ بحرف لاتيني");
        for (unsigned char c : seg) if (!(c < 128 && (std::isalnum(c) || c == '_'))) return Result::Fail("أحرف غير مسموحة في اسم الحزمة (a-z, 0-9, _ فقط)");
        std::string low = seg; for (auto& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (kw.count(low)) return Result::Fail("كلمة محجوزة في Java: " + seg);
        ++segs; i = j + 1; if (j == pkg.size()) break;
    }
    if (segs < 2) return Result::Fail("اسم الحزمة يجب أن يحتوي مقطعين على الأقل (com.company.game)");
    return Result::Ok();
}

Result exportGame(Project& project, const stdfs::path& outDir, const ExportOptions& o, ExportReport& rep) {
    rep = ExportReport();
    Result v = validatePackageName(o.packageName); if (!v) return v;
    if (o.appName.empty() || o.appName.size() > 64) return Result::Fail("اسم التطبيق يجب أن يكون بين 1 و64 حرفاً");
    if (o.versionCode < 1) return Result::Fail("versionCode يجب أن يكون ≥ 1");
    std::error_code ec;
    if (stdfs::exists(outDir, ec)) return Result::Fail("مجلد التصدير موجود (لا استبدال): اختر مساراً جديداً");
    const std::string start = project.info().defaultScene;
    if (!stdfs::is_regular_file(project.root() / start, ec)) return Result::Fail("مشهد البداية غير موجود: " + start);
    Scene probe; Result ls = project.loadScene(start, probe); if (!ls) return Result::Fail("مشهد البداية تالف: " + ls.error);

    stdfs::path tmp = outDir.parent_path() / (outDir.filename().string() + ".partial");
    stdfs::remove_all(tmp, ec); stdfs::create_directories(tmp / ".github/workflows", ec);
    if (ec) return Result::Fail("تعذّر إنشاء مجلد التصدير");
    auto fail = [&](const std::string& m) { stdfs::remove_all(tmp, ec); return Result::Fail(m); };
    Result pk = packDirectory(project.root(), tmp / "game.hindpack"); if (!pk) return fail(pk.error);
    { std::vector<PackEntry> ents; std::string raw; fs::readFile(tmp / "game.hindpack", raw, nullptr, kMaxTotal);
      if (!packParse(std::vector<uint8_t>(raw.begin(), raw.end()), ents)) return fail("فشل التحقق من الأرشيف المُنتَج");
      rep.files = ents.size(); rep.packBytes = raw.size(); }

    Json m = Json::object();
    m.set("format", Json("hindexport")); m.set("engineVersion", Json(HIND_ENGINE_VERSION)); m.set("package", Json(o.packageName));
    m.set("appName", Json(o.appName)); m.set("versionName", Json(o.versionName)); m.set("versionCode", Json(o.versionCode));
    m.set("startScene", Json(start)); m.set("orientation", Json("sensorLandscape")); m.set("pack", Json("game.hindpack")); m.set("apkBuilt", Json(false));
    std::string err;
    if (!fs::writeFileAtomic(tmp / "export.json", m.dump(2), &err)) return fail(err);
    const std::string readme =
        "تصدير HIND ENGINE\n=================\nالحزمة: " + o.packageName + "\nالتطبيق: " + o.appName + "\n\n"
        "ما يحتويه هذا المجلد:\n- game.hindpack : كل ملفات اللعبة (مشاهد، أصول، إعدادات) مع فحص CRC.\n- export.json  : بيانات التصدير.\n- .github/workflows/build-apk.yml : قالب بناء (غير مجرَّب).\n\n"
        "مهم وصريح: هذا المجلد لا يحتوي APK. وضع «اللاعب» (Player) الذي يفتح game.hindpack ويشغّله داخل تطبيق Android\n"
        "لم يُبنَ ولم يُجرَّب بعد، وبناء APK لم يتم التحقق منه على جهاز أو GitHub Actions.\n"
        "الخطوة التالية: دمج Player في تطبيق Android ثم تشغيل الـWorkflow وإرسال النتيجة للتحقق.\n";
    if (!fs::writeFileAtomic(tmp / "README_AR.txt", readme, &err)) return fail(err);
    const std::string wf =
        "# قالب غير مجرَّب: يفترض وجود مشروع Android لـHIND (مجلد android/) في المستودع.\n"
        "name: Build APK\non:\n  workflow_dispatch:\njobs:\n  build:\n    runs-on: ubuntu-latest\n    steps:\n"
        "      - uses: actions/checkout@v4\n      - uses: actions/setup-java@v4\n        with: { distribution: temurin, java-version: 17 }\n"
        "      - name: Copy game pack\n        run: mkdir -p android/app/src/main/assets && cp game.hindpack android/app/src/main/assets/\n"
        "      - name: Build debug APK\n        working-directory: android\n        run: ./gradlew assembleDebug\n"
        "      - uses: actions/upload-artifact@v4\n        with: { name: apk, path: android/app/build/outputs/apk/debug/*.apk }\n";
    if (!fs::writeFileAtomic(tmp / ".github/workflows/build-apk.yml", wf, &err)) return fail(err);
    stdfs::rename(tmp, outDir, ec); if (ec) return fail("تعذّر إنهاء مجلد التصدير");
    rep.notes.push_back("لم يُبنَ APK: وضع Player غير مكتمل. تم إنتاج الحزمة والـmanifest فقط.");
    return Result::Ok();
}

// ---------------- Profiler ----------------
void Profiler::record(float ms) {
    if (!std::isfinite(ms) || ms < 0 || ms > 60000.0f) return;
    if (v_.size() < window_) v_.push_back(ms); else { v_[head_] = ms; head_ = (head_ + 1) % window_; }
}
double Profiler::avgMs() const { if (v_.empty()) return 0; double s = 0; for (float x : v_) s += x; return s / static_cast<double>(v_.size()); }
double Profiler::maxMs() const { double m = 0; for (float x : v_) m = std::max<double>(m, x); return m; }
double Profiler::p95Ms() const {
    if (v_.empty()) return 0; std::vector<float> s = v_; std::sort(s.begin(), s.end());
    size_t idx = static_cast<size_t>(std::ceil(0.95 * static_cast<double>(s.size()))) - 1; return s[std::min(idx, s.size() - 1)];
}

}  // namespace hind
