#include "hind/import/ImportManager.h"
#include "hind/Animation.h"
#include "hind/Prefab.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>

#include "hind/Log.h"
#include "hind/import/MeshData.h"
#include "hind/import/Probes.h"
#include "hind/import/UnityConvert.h"
#include "hind/import/UnityPackage.h"
#include "hind/import/Zip.h"

namespace hind {
namespace stdfs = std::filesystem;

const char* importStatusName(ImportStatus s) {
    switch (s) {
        case ImportStatus::Imported: return "imported";
        case ImportStatus::Partial: return "partial";
        case ImportStatus::NeedsConversion: return "needsConversion";
        case ImportStatus::Unsupported: return "unsupported";
        case ImportStatus::Failed: return "failed";
        case ImportStatus::Ignored: return "ignored";
    }
    return "failed";
}

namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string extOf(const std::string& path) { return lower(stdfs::path(path).extension().string()); }
std::string hex64(uint64_t v) { char b[20]; std::snprintf(b, sizeof b, "%016llx", (unsigned long long)v); return b; }

// ---------------- التصنيف
struct Cls { AssetType type; ImportStatus status; std::string note; };

Cls classify(const std::string& path) {
    std::string e = extOf(path);
    static const std::set<std::string> modelOk = {".glb", ".gltf", ".obj", ".stl", ".ply"};
    static const std::set<std::string> texOk = {".png", ".jpg", ".jpeg", ".webp", ".tga", ".bmp"};
    static const std::set<std::string> texNo = {".psd", ".tif", ".tiff", ".exr", ".hdr", ".dds", ".ktx", ".gif", ".svg"};
    static const std::set<std::string> audioOk = {".wav", ".mp3", ".ogg", ".flac"};
    static const std::set<std::string> audioNo = {".aif", ".aiff", ".m4a", ".aac", ".wma", ".mod", ".it", ".xm"};
    static const std::set<std::string> native = {".hscene", ".lua", ".hmat", ".hprefab", ".json", ".xml", ".txt", ".ttf", ".otf", ".hanim", ".glsl", ".hshader"};
    if (modelOk.count(e)) return {AssetType::Model, ImportStatus::Imported, ""};
    if (e == ".fbx" || e == ".dae")
        return {AssetType::Model, ImportStatus::NeedsConversion, "صيغة " + e.substr(1) + " تحتاج محوّلاً غير متوفر بعد؛ يُحفظ الأصل كما هو"};
    if (texOk.count(e)) return {AssetType::Texture, ImportStatus::Imported, ""};
    if (texNo.count(e)) return {AssetType::Unknown, ImportStatus::Unsupported, "صيغة صورة غير مدعومة (" + e + ")"};
    if (audioOk.count(e)) return {AssetType::Audio, ImportStatus::Imported, ""};
    if (audioNo.count(e)) return {AssetType::Unknown, ImportStatus::Unsupported, "صيغة صوت غير مدعومة (" + e + ")"};
    if (native.count(e)) return {assetTypeFromExtension(e), ImportStatus::Imported, ""};
    if (e == ".unity") return {AssetType::Scene, ImportStatus::NeedsConversion, "مشهد Unity: التحويل في مرحلة الهجرة (المرحلة 4)"};
    if (e == ".prefab") return {AssetType::Prefab, ImportStatus::NeedsConversion, "Prefab من Unity: يحتاج تحويلاً"};
    if (e == ".mat") return {AssetType::Material, ImportStatus::NeedsConversion, "خامة Unity: تحتاج تحويلاً"};
    if (e == ".anim" || e == ".controller") return {AssetType::Animation, ImportStatus::NeedsConversion, "حركة Unity: تحتاج تحويلاً"};
    if (e == ".cs") return {AssetType::Script, ImportStatus::NeedsConversion, "سكربت C#: يُحفظ للقراءة فقط ولا يُنفَّذ أبداً"};
    if (e == ".asset" || e == ".shader" || e == ".cginc") return {AssetType::Unknown, ImportStatus::NeedsConversion, "ملف Unity يحتاج تحويلاً"};
    return {AssetType::Unknown, ImportStatus::Unsupported, e.empty() ? "ملف بلا امتداد" : "صيغة غير مدعومة (" + e + ")"};
}

bool isJunk(const std::string& path) {
    std::string l = lower(path);
    auto has = [&](const char* s) { return l == s || l.rfind(std::string(s) + "/", 0) == 0 || l.find(std::string("/") + s + "/") != std::string::npos; };
    if (has(".git") || has("__macosx") || has(".vs")) return true;
    std::string base = stdfs::path(l).filename().string();
    return base == ".ds_store" || base == "thumbs.db" || (l.size() > 5 && l.compare(l.size() - 5, 5, ".meta") == 0);
}
bool isUnityJunkTop(const std::string& rel) {  // نسبي لجذر مشروع Unity
    static const char* tops[] = {"Library", "Temp", "obj", "Logs", "Build", "Builds", "UserSettings", "Packages", "ProjectSettings", ".vscode", ".idea"};
    for (auto t : tops) if (rel == t || rel.rfind(std::string(t) + "/", 0) == 0) return true;
    return false;
}

std::string sanitizeName(const std::string& stem) {
    std::string o;
    for (unsigned char c : stem) o.push_back((std::isalnum(c) || c >= 0x80 || c == '.' || c == '_' || c == '-' || c == ' ') ? char(c) : '_');
    while (!o.empty() && (o.front() == '.' || o.front() == ' ')) o.erase(o.begin());
    while (!o.empty() && (o.back() == '.' || o.back() == ' ')) o.pop_back();
    if (o.size() > 64) o.resize(64);
    return o.empty() ? "Import" : o;
}

struct SrcEntry { std::string name; uint64_t size; bool ok; std::string why; };

// يكتشف جذر مشروع Unity (بادئة ""/"Wrapper/")؛ يعيد true إن وُجد.
bool detectUnity(const std::vector<SrcEntry>& es, std::string& prefix, std::string& versionFile) {
    const std::string tail = "ProjectSettings/ProjectVersion.txt";
    for (auto& e : es) {
        if (e.name.size() < tail.size() || e.name.compare(e.name.size() - tail.size(), tail.size(), tail) != 0) continue;
        std::string pre = e.name.substr(0, e.name.size() - tail.size());
        if (std::count(pre.begin(), pre.end(), '/') > 1) continue;
        if (!pre.empty() && pre.back() != '/') continue;
        for (auto& o : es) if (o.name.rfind(pre + "Assets/", 0) == 0) { prefix = pre; versionFile = e.name; return true; }
    }
    return false;
}

std::string parseUnityVersion(const std::string& txt) {
    size_t p = txt.find("m_EditorVersion:");
    if (p == std::string::npos) return "";
    p += 16;
    while (p < txt.size() && (txt[p] == ' ' || txt[p] == '\t')) ++p;
    size_t q = p;
    while (q < txt.size() && txt[q] != '\n' && txt[q] != '\r') ++q;
    return txt.substr(p, q - p);
}

}  // namespace

// ---------------- استيراد أصل واحد
AssetImportResult importAsset(Project& p, const AssetRecord& rec, bool force) {
    AssetImportResult res;
    stdfs::path abs = p.root() / rec.path;
    std::string herr; uint64_t h = 0;
    if (!fs::hashFile(abs, h, &herr)) { res.status = ImportStatus::Failed; res.note = "تعذّرت قراءة الملف: " + herr; return res; }
    stdfs::path infoDir = p.root() / "Library/ImportInfo", convDir = p.root() / "Library/Converted";
    stdfs::path infoPath = infoDir / (rec.guid.toString() + ".json");
    std::string hs = hex64(h);

    auto convPath = [&](int i) { return convDir / (rec.guid.toString() + "_" + std::to_string(i) + ".hmesh"); };

    if (!force) {
        std::string txt; Json j;
        if (fs::readFile(infoPath, txt, nullptr, 4 << 20) && Json::parse(txt, j) && j.at("sourceHash").asString() == hs &&
            j.at("importerVersion").asInt(-1) == kImporterVersion) {
            int meshes = j.at("info").at("meshes").asInt(0);
            bool cacheOk = true;
            for (int i = 0; i < meshes && j.at("status").asString() != "failed"; ++i) cacheOk = cacheOk && stdfs::exists(convPath(i));
            if (cacheOk) {
                static const std::pair<const char*, ImportStatus> m[] = {{"imported", ImportStatus::Imported}, {"partial", ImportStatus::Partial},
                    {"needsConversion", ImportStatus::NeedsConversion}, {"failed", ImportStatus::Failed}, {"unsupported", ImportStatus::Unsupported}};
                res.status = ImportStatus::Failed;
                for (auto& x : m) if (j.at("status").asString() == x.first) res.status = x.second;
                res.note = j.at("note").asString(); res.info = j.at("info"); res.skipped = true;
                for (auto& w : j.at("warnings").items()) res.warnings.push_back(w.asString());
                return res;
            }
        }
    }

    res.info = Json::object();
    std::string e = extOf(rec.path);
    if (rec.type == AssetType::Model && (e == ".fbx" || e == ".dae")) {
        res.status = ImportStatus::NeedsConversion; res.note = "صيغة تحتاج محوّلاً غير متوفر بعد؛ الأصل محفوظ كما هو";
    } else if (rec.type == AssetType::Model) {
        ModelData m; Result r = Result::Fail("صيغة نموذج غير معروفة");
        if (e == ".obj") r = loadObj(abs, m); else if (e == ".stl") r = loadStl(abs, m); else if (e == ".ply") r = loadPly(abs, m);
        else if (e == ".glb" || e == ".gltf") r = loadGltf(abs, m);
        if (!r) { res.status = ImportStatus::Failed; res.note = r.error; }
        else {
            std::error_code ec; stdfs::create_directories(convDir, ec);
            bool wrote = true;
            for (size_t i = 0; i < m.meshes.size() && wrote; ++i) {
                Result w = writeHmesh(convPath(static_cast<int>(i)), m.meshes[i]);
                if (!w) { res.status = ImportStatus::Failed; res.note = w.error; wrote = false; }
            }
            for (int i = static_cast<int>(m.meshes.size()); i < 256; ++i) { if (!stdfs::exists(convPath(i), ec)) break; stdfs::remove(convPath(i), ec); }
            if (wrote) {
                res.info = m.info(); res.warnings = m.warnings;
                res.status = m.partial ? ImportStatus::Partial : ImportStatus::Imported;
                res.note = m.partial ? "استُورد جزئياً: بعض الميزات غير مدعومة بعد (انظر التحذيرات)" : "";
            }
        }
    } else if (rec.type == AssetType::Texture) {
        MediaInfo mi; Result r = probeImage(abs, mi);
        if (!r) { res.status = ImportStatus::Failed; res.note = r.error; }
        else { res.status = ImportStatus::Imported; res.info.set("width", Json(mi.width)); res.info.set("height", Json(mi.height)); res.info.set("format", Json(mi.format)); }
    } else if (rec.type == AssetType::Audio) {
        MediaInfo mi; Result r = probeAudio(abs, mi);
        if (!r) { res.status = ImportStatus::Failed; res.note = r.error; }
        else {
            res.status = ImportStatus::Imported; res.info.set("format", Json(mi.format));
            res.info.set("sampleRate", Json(mi.sampleRate)); res.info.set("channels", Json(mi.channels));
            if (mi.durationSec >= 0) res.info.set("durationSec", Json(mi.durationSec));
            else res.warnings.push_back("مدة الصوت غير معروفة قبل فك الترميز");
        }
    } else {
        res.status = ImportStatus::Imported; res.note = "نُسخ كما هو";
    }

    Json j = Json::object();
    j.set("format", Json("hindimport")); j.set("importerVersion", Json(kImporterVersion)); j.set("sourceHash", Json(hs));
    j.set("status", Json(importStatusName(res.status))); j.set("note", Json(res.note)); j.set("info", res.info);
    Json w = Json::array(); for (auto& s : res.warnings) w.push(Json(s));
    j.set("warnings", std::move(w));
    std::error_code ec; stdfs::create_directories(infoDir, ec);
    std::string werr;
    if (!fs::writeFileAtomic(infoPath, j.dump(), &werr)) res.warnings.push_back("تعذّر حفظ سجل الاستيراد: " + werr);
    return res;
}

// ---------------- JSON والتقارير
Json Analysis::toJson() const {
    Json j = Json::object();
    j.set("id", Json(id)); j.set("source", Json(source)); j.set("kind", Json(kind)); j.set("unityProject", Json(unityProject));
    j.set("unityVersion", Json(unityVersion)); j.set("name", Json(name)); j.set("bytesNeeded", Json(bytesNeeded));
    Json c = Json::object(); for (auto& kv : counts) c.set(kv.first, Json(kv.second));
    j.set("counts", std::move(c));
    Json it = Json::array();
    for (auto& i : items) {
        Json o = Json::object(); o.set("path", Json(i.path)); o.set("type", Json(assetTypeName(i.type)));
        o.set("status", Json(importStatusName(i.status))); o.set("note", Json(i.note)); o.set("size", Json(i.size)); it.push(std::move(o));
    }
    j.set("items", std::move(it));
    Json w = Json::array(); for (auto& s : warnings) w.push(Json(s));
    j.set("warnings", std::move(w));
    return j;
}

std::string ImportReport::summaryAr() const {
    auto g = [&](const char* k) { auto it = totals.find(k); return it == totals.end() ? 0 : it->second; };
    std::string s = "تم الاستيراد إلى " + destFolder + " — ناجح: " + std::to_string(g("imported")) + " | جزئي: " + std::to_string(g("partial")) +
                    " | يحتاج تحويلاً: " + std::to_string(g("needsConversion")) + " | غير مدعوم: " + std::to_string(g("unsupported")) +
                    " | فشل: " + std::to_string(g("failed"));
    return s;
}

Json ImportReport::toJson() const {
    Json j = Json::object();
    j.set("id", Json(id)); j.set("destFolder", Json(destFolder)); j.set("summary", Json(summaryAr()));
    Json t = Json::object(); for (auto& kv : totals) t.set(kv.first, Json(kv.second));
    j.set("totals", std::move(t));
    Json it = Json::array();
    for (auto& i : items) {
        Json o = Json::object(); o.set("source", Json(i.source)); o.set("dest", Json(i.dest));
        o.set("status", Json(importStatusName(i.status))); o.set("note", Json(i.note)); o.set("guid", Json(i.guid)); it.push(std::move(o));
    }
    j.set("items", std::move(it));
    Json w = Json::array(); for (auto& s : warnings) w.push(Json(s));
    j.set("warnings", std::move(w));
    return j;
}

// ---------------- هجرة Unity: خريطة GUID، تحويل الخامات ثم المشاهد، وتحليل C# (نصاً فقط)
namespace {

std::string replaceExt(const std::string& path, const std::string& ext) {
    size_t sl = path.find_last_of('/'), dot = path.rfind('.');
    if (dot == std::string::npos || (sl != std::string::npos && dot < sl)) return path + ext;
    return path.substr(0, dot) + ext;
}
std::string stemName(const std::string& path) {
    size_t sl = path.find_last_of('/'); std::string f = sl == std::string::npos ? path : path.substr(sl + 1);
    size_t dot = f.rfind('.'); return dot == std::string::npos ? f : f.substr(0, dot);
}
void addWarn(ImportReport& r, const std::string& w) { for (auto& x : r.warnings) if (x == w) return; r.warnings.push_back(w); }
void addItemWarnings(ImportReport& r, const std::string& item, const ConvertReport& cr) {
    size_t n = 0;
    for (auto& w : cr.warnings) { if (++n > 20) { addWarn(r, item + ": … و" + std::to_string(cr.warnings.size() - 20) + " تحذيراً آخر"); break; } addWarn(r, item + ": " + w); }
}

void migrateUnity(Project& p, ImportReport& out, const std::map<std::string, std::string>& guidToRel) {
    std::map<std::string, std::string> guidToPath;
    for (auto& kv : guidToRel) guidToPath[kv.first] = out.destFolder + "/" + kv.second;
    {   // الخريطة محفوظة لإعادة الاستخدام لاحقاً (مثلاً عند تحويل Prefab في المرحلة 6)
        Json gm = Json::object(); for (auto& kv : guidToPath) gm.set(kv.first, Json(kv.second));
        std::error_code ec; stdfs::create_directories(p.root() / "Library/UnityGuidMap", ec);
        std::string e;
        if (!fs::writeFileAtomic(p.root() / "Library/UnityGuidMap" / (stdfs::path(out.destFolder).filename().string() + ".json"), gm.dump(), &e))
            addWarn(out, "تعذّر حفظ خريطة GUID: " + e);
    }
    UnityRefs refs;
    refs.pathOf = [&](const std::string& g) -> std::string { auto it = guidToPath.find(g); return it == guidToPath.end() ? "" : it->second; };
    refs.hindGuidOf = [&](const std::string& g) -> Guid {
        auto it = guidToPath.find(g); if (it == guidToPath.end()) return Guid();
        std::string path = it->second, ext = extOf(path);
        if (ext == ".mat") path = replaceExt(path, ".hmat"); else if (ext == ".unity") path = replaceExt(path, ".hscene"); else if (ext == ".prefab") path = replaceExt(path, ".hprefab"); else if (ext == ".anim") path = replaceExt(path, ".hanim");
        const AssetRecord* r = p.assets().findByPath(path); return r ? r->guid : Guid();
    };
    auto findItem = [&](const std::string& ext, std::vector<ImportedItem*>& v) {
        for (auto& it : out.items) if (!it.dest.empty() && it.status == ImportStatus::NeedsConversion && extOf(it.dest) == ext) v.push_back(&it);
    };
    constexpr uint64_t kMaxYamlFile = 128ull << 20;
    ScanReport sr;

    // 1) الخامات أولاً (المشاهد تحتاج معرّفات .hmat)
    std::vector<ImportedItem*> mats; findItem(".mat", mats);
    for (auto* it : mats) {
        std::string text, err;
        if (!fs::readFile(p.root() / it->dest, text, &err, kMaxYamlFile)) { it->note = "تعذّرت قراءة الخامة: " + err; continue; }
        Json hm; ConvertReport cr;
        Result r = convertUnityMaterial(text, stemName(it->dest), refs, hm, cr);
        if (!r) { it->note = r.error; continue; }
        std::string target = replaceExt(it->dest, ".hmat");
        if (stdfs::exists(p.root() / target)) { it->note = "لم يُحوَّل: الملف " + target + " موجود"; continue; }
        if (!fs::writeFileAtomic(p.root() / target, hm.dump(), &err)) { it->note = "تعذّرت كتابة " + target + ": " + err; continue; }
        it->status = cr.partial ? ImportStatus::Partial : ImportStatus::Imported;
        it->note = "حُوِّلت إلى " + stdfs::path(target).filename().string() + (cr.partial ? " (جزئي)" : "");
        addItemWarnings(out, it->source, cr);
    }
    if (!mats.empty()) p.assets().scan(sr);

    // 2) Prefabs (قبل المشاهد كي تجد المشاهد معرّفاتها)
    std::vector<ImportedItem*> prefabs; findItem(".prefab", prefabs);
    for (auto* it : prefabs) {
        std::string text, err;
        if (!fs::readFile(p.root() / it->dest, text, &err, kMaxYamlFile)) { it->note = "تعذّرت قراءة الـPrefab: " + err; continue; }
        Scene sc; ConvertReport cr;
        Result r = convertUnityScene(text, stemName(it->dest), refs, sc, cr);
        if (!r) { it->note = r.error; continue; }
        Json pj; std::vector<std::string> pw;
        Result pr = prefabFromScene(sc, stemName(it->dest), pj, pw);
        if (!pr) { it->note = pr.error; continue; }
        for (auto& w : pw) cr.warn(w);
        std::string target = replaceExt(it->dest, ".hprefab");
        if (stdfs::exists(p.root() / target)) { it->note = "لم يُحوَّل: الملف " + target + " موجود"; continue; }
        if (!fs::writeFileAtomic(p.root() / target, pj.dump(), &err)) { it->note = "تعذّرت كتابة " + target + ": " + err; continue; }
        it->status = cr.partial ? ImportStatus::Partial : ImportStatus::Imported;
        it->note = "حُوِّل إلى " + stdfs::path(target).filename().string() + " (" + std::to_string(pj.at("objects").size()) + " كائن)" + (cr.partial ? " — جزئي" : "");
        addItemWarnings(out, it->source, cr);
    }
    if (!prefabs.empty()) p.assets().scan(sr);

    // 2b) حركات Unity (.anim → .hanim). المتحكمات (.controller) تبقى «تحتاج تحويل» ولا نتظاهر بتحويلها.
    std::vector<ImportedItem*> anims; findItem(".anim", anims);
    for (auto* it : anims) {
        std::string text, err;
        if (!fs::readFile(p.root() / it->dest, text, &err, kMaxYamlFile)) { it->note = "تعذّرت قراءة الحركة: " + err; continue; }
        Json aj; ConvertReport cr;
        Result r = convertUnityAnimation(text, stemName(it->dest), aj, cr);
        if (!r) { it->note = r.error; continue; }
        std::string target = replaceExt(it->dest, ".hanim");
        if (stdfs::exists(p.root() / target)) { it->note = "لم يُحوَّل: الملف " + target + " موجود"; continue; }
        if (!fs::writeFileAtomic(p.root() / target, aj.dump(), &err)) { it->note = "تعذّرت كتابة " + target + ": " + err; continue; }
        it->status = cr.partial ? ImportStatus::Partial : ImportStatus::Imported;
        it->note = "حُوِّل إلى " + stdfs::path(target).filename().string() + " (" + std::to_string(aj.at("tracks").size()) + " مسار)" + (cr.partial ? " — جزئي" : "");
        addItemWarnings(out, it->source, cr);
    }
    if (!anims.empty()) p.assets().scan(sr);

    // 3) المشاهد
    std::vector<ImportedItem*> scenes; findItem(".unity", scenes);
    for (auto* it : scenes) {
        std::string text, err;
        if (!fs::readFile(p.root() / it->dest, text, &err, kMaxYamlFile)) { it->note = "تعذّرت قراءة المشهد (ربما أكبر من 128MB): " + err; continue; }
        Scene sc; ConvertReport cr;
        Result r = convertUnityScene(text, stemName(it->dest), refs, sc, cr);
        if (!r) { it->note = r.error; continue; }
        std::string target = replaceExt(it->dest, ".hscene");
        if (stdfs::exists(p.root() / target)) { it->note = "لم يُحوَّل: الملف " + target + " موجود"; continue; }
        if (!fs::writeFileAtomic(p.root() / target, sc.toJson().dump(), &err)) { it->note = "تعذّرت كتابة " + target + ": " + err; continue; }
        it->status = cr.partial ? ImportStatus::Partial : ImportStatus::Imported;
        it->note = "حُوِّل إلى " + stdfs::path(target).filename().string() + " (" + std::to_string(sc.objectCount()) + " كائن)" + (cr.partial ? " — جزئي" : "");
        addItemWarnings(out, it->source, cr);
    }
    if (!scenes.empty()) p.assets().scan(sr);

    // 4) سكربتات C#: تحليل نصي فقط. لا تنفيذ ولا تحويل.
    std::vector<ImportedItem*> scripts; findItem(".cs", scripts);
    for (auto* it : scripts) {
        std::string text, err;
        if (!fs::readFile(p.root() / it->dest, text, &err, 4u << 20)) continue;
        Json an = analyzeCSharp(text);
        std::string note = "C# (لا يُنفَّذ، يحتاج إعادة كتابة بـLua في المرحلة 9)";
        for (auto& c : an.at("classes").items()) {
            note += " | " + c.at("name").asString() + " : " + c.at("kind").asString();
            std::string lc; for (auto& m : c.at("lifecycle").items()) lc += (lc.empty() ? "" : ",") + m.asString();
            if (!lc.empty()) note += " [" + lc + "]";
            std::string fl; for (auto& f : c.at("fields").items()) fl += (fl.empty() ? "" : ",") + f.at("name").asString() + ":" + f.at("type").asString();
            if (!fl.empty()) note += " حقول: " + fl;
        }
        it->note = note;
        std::string risky; for (auto& r : an.at("risky").items()) risky += (risky.empty() ? "" : ", ") + r.asString();
        if (!risky.empty()) addWarn(out, "⚠ " + it->source + " يستخدم واجهات حساسة (" + risky + ") — لم يُنفَّذ أي كود");
        Json j = Json::object(); j.set("format", Json("hindimport")); j.set("importerVersion", Json(kImporterVersion));
        j.set("status", Json(importStatusName(it->status))); j.set("note", Json(note)); j.set("info", an); j.set("warnings", Json::array());
        std::error_code ec; stdfs::create_directories(p.root() / "Library/ImportInfo", ec);
        if (!it->guid.empty()) fs::writeFileAtomic(p.root() / "Library/ImportInfo" / (it->guid + ".json"), j.dump(), &err);
    }
    p.assets().scan(sr);
}

}  // namespace

ImportManager::ImportManager(Project& p) : p_(p) {
    std::error_code ec;
    stdfs::remove_all(p_.root() / "Library/ImportStaging", ec);  // لا توجد عمليات معلّقة عند الإنشاء
}

// ---------------- التحليل
Result ImportManager::analyze(const stdfs::path& source, Analysis& out) {
    out = Analysis();
    std::error_code ec;
    if (!stdfs::exists(source, ec)) return Result::Fail("المصدر غير موجود: " + source.string());
    if (stdfs::is_symlink(source, ec)) return Result::Fail("لا يُسمح باستيراد رابط رمزي مباشرة");

    Pending pd; pd.source = source;
    std::vector<SrcEntry> es;
    ZipArchive zip; bool isZip = false;
    constexpr uint32_t kMaxEntries = 100000; constexpr uint64_t kMaxFile = 1ull << 30;

    stdfs::path walkRoot = source;
    bool isPackage = false;
    if (!stdfs::is_directory(source, ec) && extOf(source.string()) == ".unitypackage") {
        stdfs::path stg = p_.root() / "Library/ImportStaging" / ("pkg_" + std::to_string(counter_ + 1));
        stdfs::remove_all(stg, ec);
        UnityPackageInfo pi;
        Result pr = extractUnityPackage(source, stg, pi);
        if (!pr) return pr;
        walkRoot = stg; pd.pkgStaging = stg; pd.source = stg; isPackage = true;
        for (auto& w : pi.warnings) out.warnings.push_back(w);
    }
    auto dropStaging = [&]() { if (isPackage) { std::error_code e9; stdfs::remove_all(pd.pkgStaging, e9); } };

    if (isPackage || stdfs::is_directory(source, ec)) {
        out.kind = isPackage ? "unitypackage" : "folder";
        stdfs::recursive_directory_iterator it(walkRoot, stdfs::directory_options::skip_permission_denied, ec), end;
        if (ec) { dropStaging(); return Result::Fail("تعذّر فتح المجلد: " + ec.message()); }
        for (; it != end; it.increment(ec)) {
            if (ec) { dropStaging(); return Result::Fail("خطأ أثناء قراءة المجلد: " + ec.message()); }
            if (it->is_directory(ec) && !it->is_symlink(ec)) continue;
            std::string rel = it->path().lexically_relative(walkRoot).generic_string();
            if (it->is_symlink(ec)) { es.push_back({rel, 0, false, "رابط رمزي لا يُتَّبع"}); continue; }
            if (!it->is_regular_file(ec)) continue;
            if (!fs::isSafeRelativePath(rel)) { es.push_back({rel, 0, false, "اسم ملف غير آمن"}); continue; }
            uint64_t sz = it->file_size(ec);
            if (sz > kMaxFile) { es.push_back({rel, sz, false, "الملف أكبر من الحد المسموح (1GB)"}); continue; }
            es.push_back({rel, sz, true, ""});
            if (es.size() > kMaxEntries) { dropStaging(); return Result::Fail("عدد الملفات يتجاوز الحد المسموح"); }
        }
    } else if (extOf(source.string()) == ".zip") {
        isZip = true; out.kind = "zip";
        Result r = zip.open(source);
        if (!r) return r;
        for (auto& e : zip.entries()) if (!e.isDir) es.push_back({e.name, e.size, e.extractable, e.skipReason});
        for (auto& ig : zip.ignored()) (void)ig, out.counts["ignored"]++;
    } else if (extOf(source.string()) == ".gz" || extOf(source.string()) == ".tar") {
        return Result::Fail("أرشيفات tar/gz العامة غير مدعومة؛ المدعوم: ZIP وحزم .unitypackage ومجلد أو ملف مفرد.");
    } else {
        out.kind = "file";
        uint64_t sz = stdfs::file_size(source, ec);
        if (sz > kMaxFile) return Result::Fail("الملف أكبر من الحد المسموح (1GB)");
        es.push_back({source.filename().string(), sz, true, ""});
    }

    std::string prefix, verFile;
    out.unityProject = isPackage || (out.kind != "file" && detectUnity(es, prefix, verFile));
    if (out.unityProject) {
        // اقرأ إصدار Unity
        if (isZip) {
            for (auto& e : zip.entries()) if (e.name == verFile) {
                stdfs::path tmp = p_.root() / "Library/ImportStaging/.ver";
                std::error_code ec2; stdfs::create_directories(tmp.parent_path(), ec2);
                if (zip.extractEntry(e, tmp)) { std::string t; fs::readFile(tmp, t, nullptr, 1 << 16); out.unityVersion = parseUnityVersion(t); }
                stdfs::remove(tmp, ec2);
            }
        } else if (!verFile.empty()) { std::string t; fs::readFile(source / verFile, t, nullptr, 1 << 16); out.unityVersion = parseUnityVersion(t); }
    }

    std::string stem = isZip || out.kind == "folder" ? (out.kind == "folder" ? source.filename().string() : source.stem().string()) : source.stem().string();
    if (stem.empty() || stem == ".") stem = source.parent_path().filename().string();
    out.name = sanitizeName(stem);
    out.source = source.string();

    const std::string assetsPre = prefix + "Assets/";
    for (auto& e : es) {
        if (!e.ok) { out.items.push_back({e.name, AssetType::Unknown, ImportStatus::Unsupported, e.why, e.size}); out.counts["unsupported"]++; continue; }
        std::string rel = e.name;
        if (out.unityProject) {
            if (e.name.rfind(prefix, 0) != 0) { out.counts["ignored"]++; continue; }
            std::string r2 = e.name.substr(prefix.size());
            if (isUnityJunkTop(r2) || r2.rfind("Assets/", 0) != 0) { out.counts["ignored"]++; continue; }
            rel = r2.substr(7);
        }
        if (isJunk(e.name) || rel.empty()) { out.counts["ignored"]++; continue; }
        Cls c = classify(rel);
        ImportItem it{rel, c.type, c.status, c.note, e.size};
        if (c.status == ImportStatus::Unsupported) out.counts["unsupported"]++; else out.counts[assetTypeName(c.type)]++;
        if (c.status != ImportStatus::Unsupported) out.bytesNeeded += e.size;
        pd.srcOf[rel] = e.name;
        out.items.push_back(std::move(it));
    }
    for (auto& it : out.items) if (!pd.srcOf.count(it.path)) pd.srcOf[it.path] = it.path;  // غير المدعوم (للتقرير فقط)
    std::sort(out.items.begin(), out.items.end(), [](const ImportItem& a, const ImportItem& b) { return a.path < b.path; });

    int nConv = 0;
    for (auto& it : out.items) if (it.status == ImportStatus::NeedsConversion) ++nConv;
    if (out.items.empty()) { dropStaging(); return Result::Fail("لا يوجد ما يمكن استيراده في هذا المصدر"); }
    if (out.unityProject)
        out.warnings.push_back("مشروع Unity: تُنسخ الأصول المدعومة الآن؛ المشاهد وPrefab والخامات وسكربتات C# تُحفظ كأصول خام وتُحوَّل في المرحلة 4، ولا يُنفَّذ أي كود.");
    if (nConv > 0 && !out.unityProject) out.warnings.push_back(std::to_string(nConv) + " ملف يحتاج تحويلاً ويُحفظ كما هو.");
    if (out.counts["unsupported"] > 0) out.warnings.push_back("ملفات غير مدعومة لن تُنسخ: " + std::to_string(out.counts["unsupported"]));
    std::error_code ec3;
    auto sp = stdfs::space(p_.root(), ec3);
    if (!ec3 && sp.available < out.bytesNeeded + out.bytesNeeded / 10 + (1u << 20))
        out.warnings.push_back("المساحة المتاحة قد لا تكفي للاستيراد");

    const int seq = ++counter_;
    const std::string srcStr = source.string();
    out.id = "imp" + std::to_string(seq) + "_" + hex64(fs::fnv1a64(srcStr.data(), srcStr.size(), static_cast<uint64_t>(seq))).substr(8);
    pd.a = out;
    pending_[out.id] = std::move(pd);
    return Result::Ok();
}

// ---------------- التنفيذ
Result ImportManager::cancel(const std::string& id) {
    auto it = pending_.find(id);
    if (it == pending_.end()) return Result::Fail("لا توجد عملية استيراد معلّقة بهذا المعرّف");
    std::error_code ec; stdfs::remove_all(p_.root() / "Library/ImportStaging" / id, ec);
    if (!it->second.pkgStaging.empty()) stdfs::remove_all(it->second.pkgStaging, ec);
    pending_.erase(it);
    return Result::Ok();
}

Result ImportManager::run(const std::string& id, const std::vector<std::string>& selected, ImportReport& out) {
    out = ImportReport();
    auto pit = pending_.find(id);
    if (pit == pending_.end()) return Result::Fail("لا توجد عملية استيراد معلّقة بهذا المعرّف (ألغيت أو انتهت)");
    Pending& pd = pit->second;
    const Analysis& a = pd.a;

    std::set<std::string> want;
    std::set<std::string> known; for (auto& i : a.items) known.insert(i.path);
    if (selected.empty()) want = known;
    else for (auto& s : selected) {
        if (!known.count(s)) return Result::Fail("عنصر غير موجود في التحليل: " + s);
        want.insert(s);
    }
    std::vector<const ImportItem*> toCopy;
    for (auto& i : a.items) {
        if (!want.count(i.path)) continue;
        if (i.status == ImportStatus::Unsupported) {
            out.items.push_back({i.path, "", ImportStatus::Unsupported, i.note, ""});
        } else toCopy.push_back(&i);
    }
    if (toCopy.empty()) return Result::Fail("لا توجد عناصر مدعومة للاستيراد ضمن التحديد");

    uint64_t need = 0; for (auto* i : toCopy) need += i->size;
    std::error_code ec;
    stdfs::path stagingRoot = p_.root() / "Library/ImportStaging" / id;
    stdfs::path stagingOut = stagingRoot / "out";
    stdfs::remove_all(stagingRoot, ec);
    stdfs::create_directories(stagingOut, ec);
    if (ec) return Result::Fail("تعذّر إنشاء مجلد التجهيز: " + ec.message());
    auto sp = stdfs::space(stagingOut, ec);
    if (!ec && sp.available < need + need / 10 + (1u << 20)) { stdfs::remove_all(stagingRoot, ec); return Result::Fail("مساحة التخزين غير كافية للاستيراد"); }

    auto fail = [&](const std::string& m) { std::error_code e2; stdfs::remove_all(stagingRoot, e2); return Result::Fail(m); };

    ZipArchive zip; std::map<std::string, ZipEntry> zmap;
    if (a.kind == "zip") {
        Result r = zip.open(pd.source);
        if (!r) return fail("تعذّر إعادة فتح الأرشيف: " + r.error);
        for (auto& e : zip.entries()) zmap[e.name] = e;
    }
    std::map<std::string, std::string> guidToRel;  // guid Unity -> مسار نسبي داخل مجلد الوجهة (من ملفات .meta)
    int metaSeq = 0;
    for (auto* i : toCopy) {
        auto dest = fs::resolveInside(stagingOut, i->path);
        if (!dest) return fail("مسار خطِر أثناء الاستيراد: " + i->path);
        const std::string& srcName = pd.srcOf[i->path];
        if (a.unityProject) {  // .meta تُقرأ فقط لاستخراج guid ولا تُنسخ إلى Assets
            std::string metaText; const std::string metaName = srcName + ".meta";
            if (a.kind == "zip") {
                auto mz = zmap.find(metaName);
                if (mz != zmap.end() && mz->second.extractable && mz->second.size <= (1u << 16)) {
                    stdfs::path mt = stagingRoot / "meta" / (std::to_string(++metaSeq) + ".meta");
                    if (zip.extractEntry(mz->second, mt)) fs::readFile(mt, metaText, nullptr, 1u << 16);
                }
            } else if (a.kind != "file") {
                auto ms = fs::resolveInside(pd.source, metaName);
                if (ms && stdfs::is_regular_file(*ms, ec) && !stdfs::is_symlink(*ms, ec)) fs::readFile(*ms, metaText, nullptr, 1u << 16);
            }
            std::string g = unityMetaGuid(metaText);
            if (!g.empty() && !guidToRel.count(g)) guidToRel[g] = i->path;
        }
        if (a.kind == "zip") {
            auto z = zmap.find(srcName);
            if (z == zmap.end()) return fail("عنصر مفقود في الأرشيف: " + srcName);
            Result r = zip.extractEntry(z->second, *dest);
            if (!r) return fail("فشل فك \"" + i->path + "\": " + r.error + " — لم يُكتب شيء في المشروع");
        } else {
            auto src = a.kind == "file" ? std::optional<stdfs::path>(pd.source) : fs::resolveInside(pd.source, srcName);
            if (!src) return fail("مسار مصدر خطِر: " + srcName);
            if (stdfs::is_symlink(*src, ec)) return fail("رابط رمزي في المصدر: " + srcName);
            stdfs::create_directories(dest->parent_path(), ec);
            stdfs::copy_file(*src, *dest, stdfs::copy_options::none, ec);
            if (ec) return fail("فشل نسخ \"" + i->path + "\": " + ec.message());
        }
    }

    // مجلد الوجهة: لا نكتب فوق شيء موجود أبداً
    stdfs::path importsRoot = p_.root() / "Assets/Imported";
    stdfs::create_directories(importsRoot, ec);
    std::string folder = a.name; int n = 1;
    while (stdfs::exists(importsRoot / folder, ec)) folder = a.name + "_" + std::to_string(++n);
    stdfs::path destAbs = importsRoot / folder;
    stdfs::rename(stagingOut, destAbs, ec);
    if (ec) return fail("تعذّر نقل الملفات إلى المشروع: " + ec.message());
    stdfs::remove_all(stagingRoot, ec);
    out.id = id; out.destFolder = "Assets/Imported/" + folder;

    ScanReport sr;
    Result scanR = p_.assets().scan(sr);
    if (!scanR) out.warnings.push_back("تحذير: فشلت مزامنة قاعدة الأصول: " + scanR.error);

    for (auto* i : toCopy) {
        ImportedItem it; it.source = i->path; it.dest = out.destFolder + "/" + i->path;
        const AssetRecord* rec = p_.assets().findByPath(it.dest);
        if (!rec) { it.status = ImportStatus::Failed; it.note = "لم يُسجَّل في قاعدة الأصول"; }
        else {
            it.guid = rec->guid.toString();
            if (i->status == ImportStatus::NeedsConversion) { it.status = ImportStatus::NeedsConversion; it.note = i->note; }
            else {
                AssetImportResult r = importAsset(p_, *rec, false);
                it.status = r.status; it.note = r.note;
                for (auto& w : r.warnings) out.warnings.push_back(i->path + ": " + w);
                if (rec->type == AssetType::Model && r.status != ImportStatus::Failed) {  // اعتماديات النموذج
                    std::vector<Guid> deps;
                    for (auto& ref : r.info.at("externalRefs").items()) {
                        std::string rp = stdfs::path(it.dest).parent_path().generic_string() + "/" + ref.asString();
                        const AssetRecord* d = p_.assets().findByPath(rp);
                        if (d) deps.push_back(d->guid); else out.warnings.push_back(i->path + ": ملف مرتبط مفقود: " + ref.asString());
                    }
                    p_.assets().setDependencies(rec->guid, deps);
                }
            }
        }
        out.items.push_back(std::move(it));
    }
    if (a.unityProject) migrateUnity(p_, out, guidToRel);
    for (auto& it : out.items) out.totals[importStatusName(it.status)]++;
    Log::info(out.summaryAr());
    if (!pd.pkgStaging.empty()) { std::error_code e5; stdfs::remove_all(pd.pkgStaging, e5); }
    pending_.erase(pit);
    return Result::Ok();
}

}  // namespace hind
