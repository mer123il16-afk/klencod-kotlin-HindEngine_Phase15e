#include "hind/AssetDatabase.h"

#include <algorithm>
#include <set>

#include "hind/Log.h"

namespace hind {
namespace stdfs = std::filesystem;

static const std::pair<const char*, AssetType> kTypeNames[] = {
    {"Unknown", AssetType::Unknown}, {"Model", AssetType::Model},       {"Texture", AssetType::Texture},
    {"Audio", AssetType::Audio},     {"Scene", AssetType::Scene},       {"Script", AssetType::Script},
    {"Material", AssetType::Material}, {"Prefab", AssetType::Prefab},   {"Data", AssetType::Data},
    {"Font", AssetType::Font},       {"Animation", AssetType::Animation}, {"Shader", AssetType::Shader}};

const char* assetTypeName(AssetType t) {
    for (auto& p : kTypeNames) if (p.second == t) return p.first;
    return "Unknown";
}
AssetType assetTypeFromName(const std::string& n) {
    for (auto& p : kTypeNames) if (n == p.first) return p.second;
    return AssetType::Unknown;
}
AssetType assetTypeFromExtension(std::string e) {
    for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    static const std::pair<const char*, AssetType> map[] = {
        {".glb", AssetType::Model}, {".gltf", AssetType::Model}, {".fbx", AssetType::Model}, {".obj", AssetType::Model},
        {".stl", AssetType::Model}, {".ply", AssetType::Model}, {".dae", AssetType::Model},
        {".png", AssetType::Texture}, {".jpg", AssetType::Texture}, {".jpeg", AssetType::Texture},
        {".webp", AssetType::Texture}, {".tga", AssetType::Texture}, {".bmp", AssetType::Texture},
        {".wav", AssetType::Audio}, {".mp3", AssetType::Audio}, {".ogg", AssetType::Audio}, {".flac", AssetType::Audio},
        {".hscene", AssetType::Scene}, {".lua", AssetType::Script}, {".cs", AssetType::Script},
        {".hmat", AssetType::Material}, {".hprefab", AssetType::Prefab},
        {".json", AssetType::Data}, {".xml", AssetType::Data}, {".txt", AssetType::Data},
        {".ttf", AssetType::Font}, {".otf", AssetType::Font}, {".hanim", AssetType::Animation}, {".hctrl", AssetType::Animation},
        {".glsl", AssetType::Shader}, {".hshader", AssetType::Shader}};
    for (auto& p : map) if (e == p.first) return p.second;
    return AssetType::Unknown;
}

std::string ScanReport::summaryAr() const {
    std::string s = "جديد: " + std::to_string(added.size()) + " | معدّل: " + std::to_string(modified.size()) +
                    " | محذوف: " + std::to_string(removed.size()) + " | منقول: " + std::to_string(moved.size()) +
                    " | بلا تغيير: " + std::to_string(unchanged);
    if (!repairedMeta.empty()) s += " | ملفات meta مُصلحة: " + std::to_string(repairedMeta.size());
    if (!duplicateGuidFixed.empty()) s += " | معرّفات مكررة مُصلحة: " + std::to_string(duplicateGuidFixed.size());
    if (!skipped.empty()) s += " | متجاوَز: " + std::to_string(skipped.size());
    return s;
}

AssetDatabase::AssetDatabase(stdfs::path projectRoot) : root_(std::move(projectRoot)) {}

stdfs::path AssetDatabase::metaPathFor(const std::string& rel) const { return root_ / (rel + ".meta"); }
stdfs::path AssetDatabase::cachePath() const { return root_ / "Library" / "assetdb.json"; }

Result AssetDatabase::writeMeta(const std::string& rel, const Guid& g, AssetType t, const Json& settings) {
    Json m = Json::object();
    m.set("format", Json("hindmeta"));
    m.set("version", Json(1));
    m.set("guid", Json(g.toString()));
    m.set("type", Json(assetTypeName(t)));
    m.set("importSettings", settings.isObject() ? settings : Json::object());
    std::string err;
    if (!fs::writeFileAtomic(metaPathFor(rel), m.dump(2), &err)) return Result::Fail(err);
    return Result::Ok();
}

static int64_t mtimeOf(const stdfs::path& p) {
    std::error_code ec;
    auto t = stdfs::last_write_time(p, ec);
    return ec ? 0 : static_cast<int64_t>(t.time_since_epoch().count());
}

Result AssetDatabase::scan(ScanReport& rep) {
    rep = ScanReport();
    stdfs::path assets = root_ / "Assets";
    std::error_code ec;
    if (!stdfs::is_directory(assets, ec)) return Result::Fail("مجلد Assets غير موجود في المشروع");

    auto oldByGuid = byGuid_;
    std::unordered_map<Guid, AssetRecord> found;
    std::map<std::string, Guid> foundPaths;

    std::vector<std::string> files;
    for (stdfs::recursive_directory_iterator it(assets, stdfs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        const auto& e = *it;
        std::error_code ec2;
        std::string rel = stdfs::relative(e.path(), root_, ec2).generic_string();
        if (e.is_symlink(ec2)) { rep.skipped.push_back(rel + " (رابط رمزي)"); continue; }
        if (!e.is_regular_file(ec2)) continue;
        std::string fname = e.path().filename().string();
        if (fname.empty() || fname[0] == '.') continue;
        std::string ext = e.path().extension().string();
        if (ext == ".meta" || ext == ".tmp" || ext == ".bak") continue;
        files.push_back(rel);
    }
    if (ec) return Result::Fail("فشل مسح مجلد Assets");
    std::sort(files.begin(), files.end());

    for (const auto& rel : files) {
        stdfs::path full = root_ / rel;
        std::error_code ec3;
        uint64_t size = stdfs::file_size(full, ec3);
        if (ec3) { rep.skipped.push_back(rel + " (تعذّر قراءة الحجم)"); continue; }
        if (size > maxFileSize_) { rep.skipped.push_back(rel + " (أكبر من الحد المسموح)"); continue; }

        AssetType type = assetTypeFromExtension(stdfs::path(rel).extension().string());
        Guid guid;
        Json settings = Json::object();
        bool needWrite = false;

        stdfs::path mp = metaPathFor(rel);
        if (stdfs::exists(mp, ec3)) {
            std::string txt, perr;
            Json m;
            if (fs::readFile(mp, txt, nullptr, 4 * 1024 * 1024) && Json::parse(txt, m, &perr) &&
                m.at("format").asString() == "hindmeta" && Guid::parse(m.at("guid").asString(), guid) && !guid.isNull()) {
                if (m.at("importSettings").isObject()) settings = m.at("importSettings");
            } else {
                guid = Guid::generate();
                needWrite = true;
                rep.repairedMeta.push_back(rel);
            }
        } else {
            guid = Guid::generate();
            needWrite = true;
        }
        if (found.count(guid)) {  // ملف نُسخ مع meta الخاص به
            guid = Guid::generate();
            needWrite = true;
            rep.duplicateGuidFixed.push_back(rel);
        }
        if (needWrite) {
            Result r = writeMeta(rel, guid, type, settings);
            if (!r) return r;
        }

        AssetRecord rec;
        rec.guid = guid; rec.path = rel; rec.type = type; rec.size = size; rec.mtime = mtimeOf(full);

        auto prev = oldByGuid.find(guid);
        bool needHash = true;
        if (prev != oldByGuid.end() && prev->second.size == rec.size && prev->second.mtime == rec.mtime) {
            rec.hash = prev->second.hash;
            needHash = false;
        }
        if (needHash) {
            std::string herr;
            if (!fs::hashFile(full, rec.hash, &herr)) { rep.skipped.push_back(rel + " (تعذّر فحص المحتوى)"); continue; }
        }

        if (prev == oldByGuid.end()) rep.added.push_back(rel);
        else {
            if (prev->second.path != rel) rep.moved.push_back(prev->second.path + " -> " + rel);
            if (prev->second.hash != rec.hash) rep.modified.push_back(rel);
            else if (prev->second.path == rel) ++rep.unchanged;
        }
        found[guid] = rec;
        foundPaths[rel] = guid;
    }

    for (auto& kv : oldByGuid)
        if (!found.count(kv.first)) rep.removed.push_back(kv.second.path);
    std::sort(rep.removed.begin(), rep.removed.end());

    byGuid_ = std::move(found);
    byPath_ = std::move(foundPaths);
    for (auto it = deps_.begin(); it != deps_.end();) {  // تنظيف الاعتماديات اليتيمة
        if (!byGuid_.count(it->first)) { it = deps_.erase(it); continue; }
        auto& v = it->second;
        v.erase(std::remove_if(v.begin(), v.end(), [&](const Guid& g) { return !byGuid_.count(g); }), v.end());
        ++it;
    }
    return save();
}

Result AssetDatabase::save() {
    Json j = Json::object();
    j.set("version", Json(1));
    Json arr = Json::array();
    for (auto& r : all()) {
        Json a = Json::object();
        a.set("guid", Json(r.guid.toString())); a.set("path", Json(r.path)); a.set("type", Json(assetTypeName(r.type)));
        a.set("size", Json(r.size)); a.set("mtime", Json(std::to_string(r.mtime)));
        a.set("hash", Json(std::to_string(r.hash)));  // نص: الأرقام الكبيرة لا تتحمّلها double
        arr.push(std::move(a));
    }
    j.set("assets", std::move(arr));
    Json d = Json::array();
    for (auto& kv : deps_)
        for (auto& to : kv.second) {
            Json e = Json::object();
            e.set("from", Json(kv.first.toString())); e.set("to", Json(to.toString()));
            d.push(std::move(e));
        }
    j.set("deps", std::move(d));
    std::string err;
    if (!fs::writeFileAtomic(cachePath(), j.dump(), &err)) return Result::Fail(err);
    return Result::Ok();
}

Result AssetDatabase::load() {
    byGuid_.clear(); byPath_.clear(); deps_.clear();
    std::string txt;
    if (!stdfs::exists(cachePath()) || !fs::readFile(cachePath(), txt, nullptr, 256ull * 1024 * 1024)) return Result::Ok();
    Json j;
    if (!Json::parse(txt, j) || !j.at("assets").isArray()) {
        Log::warn("كاش قاعدة الأصول تالف وسيُعاد بناؤه");
        return Result::Ok();
    }
    for (auto& a : j.at("assets").items()) {
        AssetRecord r;
        if (!Guid::parse(a.at("guid").asString(), r.guid)) continue;
        r.path = a.at("path").asString();
        r.type = assetTypeFromName(a.at("type").asString());
        r.size = static_cast<uint64_t>(a.at("size").asNumber());
        r.mtime = std::strtoll(a.at("mtime").asString().c_str(), nullptr, 10);
        r.hash = std::strtoull(a.at("hash").asString().c_str(), nullptr, 10);
        byPath_[r.path] = r.guid;
        byGuid_[r.guid] = r;
    }
    for (auto& e : j.at("deps").items()) {
        Guid f, t;
        if (Guid::parse(e.at("from").asString(), f) && Guid::parse(e.at("to").asString(), t)) deps_[f].push_back(t);
    }
    return Result::Ok();
}

const AssetRecord* AssetDatabase::findByGuid(const Guid& g) const {
    auto it = byGuid_.find(g);
    return it == byGuid_.end() ? nullptr : &it->second;
}
const AssetRecord* AssetDatabase::findByPath(const std::string& rel) const {
    auto it = byPath_.find(rel);
    return it == byPath_.end() ? nullptr : findByGuid(it->second);
}
std::vector<AssetRecord> AssetDatabase::all() const {
    std::vector<AssetRecord> v;
    for (auto& kv : byPath_) { auto* r = findByGuid(kv.second); if (r) v.push_back(*r); }
    return v;
}
std::vector<AssetRecord> AssetDatabase::query(AssetType type, const std::string& sub) const {
    std::vector<AssetRecord> out;
    std::string low = sub;
    for (auto& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (auto& r : all()) {
        if (type != AssetType::Unknown && r.type != type) continue;
        std::string p = r.path;
        for (auto& c : p) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (!low.empty() && p.find(low) == std::string::npos) continue;
        out.push_back(r);
    }
    return out;
}

Json AssetDatabase::importSettings(const Guid& g) const {
    auto* r = findByGuid(g);
    if (!r) return Json::object();
    std::string txt;
    Json m;
    if (fs::readFile(metaPathFor(r->path), txt, nullptr, 4 * 1024 * 1024) && Json::parse(txt, m) && m.at("importSettings").isObject())
        return m.at("importSettings");
    return Json::object();
}

Result AssetDatabase::setImportSettings(const Guid& g, const Json& s) {
    auto* r = findByGuid(g);
    if (!r) return Result::Fail("الأصل غير موجود في القاعدة");
    if (!s.isObject()) return Result::Fail("إعدادات الاستيراد يجب أن تكون كائناً");
    return writeMeta(r->path, g, r->type, s);
}

Result AssetDatabase::setDependencies(const Guid& from, const std::vector<Guid>& to) {
    if (!findByGuid(from)) return Result::Fail("الأصل المصدر غير موجود");
    std::set<Guid> uniq;
    for (auto& g : to) {
        if (g == from) return Result::Fail("لا يمكن أن يعتمد الأصل على نفسه");
        if (!findByGuid(g)) return Result::Fail("اعتمادية على أصل غير موجود");
        uniq.insert(g);
    }
    deps_[from] = std::vector<Guid>(uniq.begin(), uniq.end());
    return save();
}
std::vector<Guid> AssetDatabase::dependenciesOf(const Guid& g) const {
    auto it = deps_.find(g);
    return it == deps_.end() ? std::vector<Guid>() : it->second;
}
std::vector<Guid> AssetDatabase::dependentsOf(const Guid& g) const {
    std::vector<Guid> out;
    for (auto& kv : deps_)
        if (std::find(kv.second.begin(), kv.second.end(), g) != kv.second.end()) out.push_back(kv.first);
    return out;
}

}  // namespace hind
