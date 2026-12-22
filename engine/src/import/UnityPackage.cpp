#include "hind/import/UnityPackage.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <map>
#include <set>

namespace hind {
namespace stdfs = std::filesystem;
namespace {

bool isHex32(const std::string& s) {
    if (s.size() != 32) return false;
    for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

// محلّل tar متدفق. لا يحتفظ إلا بما يخص <guid>/asset|asset.meta|pathname.
struct TarParser {
    enum class St { Header, Data, Pad, End } st = St::Header;
    char hdr[512];
    size_t hdrFill = 0;
    uint64_t remaining = 0, pad = 0;
    bool keep = false;
    std::string kind, guid;
    std::ofstream out;
    std::string small;
    uint32_t entries = 0;
    std::map<std::string, std::string> pathnames;
    std::set<std::string> hasAsset, hasMeta;
    std::string err;
    stdfs::path tmp;
    const TarLimits* lim = nullptr;

    bool fail(const std::string& e) { err = e; return false; }

    bool beginEntry() {
        bool allZero = true;
        for (char c : hdr) if (c) { allZero = false; break; }
        if (allZero) { st = St::End; return true; }
        unsigned sum = 0;
        for (int i = 0; i < 512; ++i) sum += (i >= 148 && i < 156) ? 32u : static_cast<unsigned char>(hdr[i]);
        unsigned stored = 0;
        for (int i = 148; i < 156; ++i) {
            char c = hdr[i];
            if (c == ' ' || c == '\0') { if (stored) break; continue; }
            if (c < '0' || c > '7') return fail("رأس tar تالف (مجموع التحقق)");
            stored = stored * 8 + static_cast<unsigned>(c - '0');
        }
        if (stored != sum) return fail("رأس tar تالف (مجموع التحقق غير مطابق)");
        uint64_t size = 0;
        if (static_cast<unsigned char>(hdr[124]) & 0x80) return fail("حجم tar بصيغة غير مدعومة");
        for (int i = 124; i < 136; ++i) {
            char c = hdr[i];
            if (c == ' ' || c == '\0') { if (size) break; else continue; }
            if (c < '0' || c > '7') return fail("حجم tar غير صالح");
            size = size * 8 + static_cast<uint64_t>(c - '0');
            if (size > (1ull << 50)) return fail("حجم tar غير منطقي");
        }
        char type = hdr[156];
        std::string name(hdr, strnlen(hdr, 100));
        std::string prefix(hdr + 345, strnlen(hdr + 345, 155));
        if (++entries > lim->maxEntries) return fail("عدد عناصر الحزمة يتجاوز الحد المسموح");
        keep = false;
        if ((type == '0' || type == '\0') && prefix.empty()) {
            if (name.rfind("./", 0) == 0) name = name.substr(2);
            size_t slash = name.find('/');
            if (slash == 32 && isHex32(name.substr(0, 32))) {
                std::string k = name.substr(33);
                if (k == "asset" || k == "asset.meta" || k == "pathname") { keep = true; kind = k; guid = name.substr(0, 32); }
            }
        }
        remaining = size;
        pad = (512 - size % 512) % 512;
        if (keep) {
            if (size > lim->maxFileBytes) return fail("ملف داخل الحزمة أكبر من الحد المسموح");
            small.clear();
            if (kind == "asset" || kind == "asset.meta") {
                out.open(tmp / (guid + (kind == "asset" ? ".asset" : ".meta")), std::ios::binary | std::ios::trunc);
                if (!out) return fail("تعذّر إنشاء ملف مؤقت");
                (kind == "asset" ? hasAsset : hasMeta).insert(guid);
            } else if (size > 4096) keep = false;  // pathname أطول من المعقول: يُهمل (يُبلَّغ لاحقاً بغياب المسار)
        }
        st = remaining ? St::Data : (pad ? St::Pad : St::Header);
        if (!remaining) finishEntry();
        return true;
    }
    void finishEntry() {
        if (keep && out.is_open()) out.close();
        if (keep && kind == "pathname") pathnames[guid] = small;
        keep = false;
    }
    bool feed(const unsigned char* p, size_t n) {
        while (n) {
            switch (st) {
                case St::End: return true;
                case St::Header: {
                    size_t take = std::min(n, 512 - hdrFill);
                    std::memcpy(hdr + hdrFill, p, take); hdrFill += take; p += take; n -= take;
                    if (hdrFill == 512) { hdrFill = 0; if (!beginEntry()) return false; }
                    break;
                }
                case St::Data: {
                    size_t take = static_cast<size_t>(std::min<uint64_t>(n, remaining));
                    if (keep) {
                        if (out.is_open()) { out.write(reinterpret_cast<const char*>(p), static_cast<std::streamsize>(take)); if (!out) return fail("فشل الكتابة (المساحة ممتلئة؟)"); }
                        else small.append(reinterpret_cast<const char*>(p), take);
                    }
                    p += take; n -= take; remaining -= take;
                    if (!remaining) { finishEntry(); st = pad ? St::Pad : St::Header; }
                    break;
                }
                case St::Pad: {
                    size_t take = static_cast<size_t>(std::min<uint64_t>(n, pad));
                    p += take; n -= take; pad -= take;
                    if (!pad) st = St::Header;
                    break;
                }
            }
        }
        return true;
    }
    bool cleanEnd() const { return (st == St::End) || (st == St::Header && hdrFill == 0); }
};

}  // namespace

Result extractUnityPackage(const stdfs::path& pkg, const stdfs::path& destRoot, UnityPackageInfo& info, const TarLimits& limits) {
    info = UnityPackageInfo();
    std::error_code ec;
    bool destExisted = stdfs::exists(destRoot, ec);
    stdfs::path tmp = destRoot / ".pkgtmp";
    stdfs::create_directories(tmp, ec);
    if (ec) return Result::Fail("تعذّر إنشاء مجلد مؤقت: " + ec.message());
    auto cleanup = [&]() {
        std::error_code e2; stdfs::remove_all(tmp, e2);
        if (!destExisted) { stdfs::remove(destRoot, e2); }
    };
    auto fail = [&](const std::string& m) { cleanup(); return Result::Fail(m); };

    std::ifstream in(pkg, std::ios::binary);
    if (!in) return fail("تعذّر فتح الحزمة");
    z_stream z{};
    if (inflateInit2(&z, 16 + MAX_WBITS) != Z_OK) return fail("تعذّر تهيئة فك الضغط");
    TarParser tp; tp.tmp = tmp; tp.lim = &limits;
    std::vector<unsigned char> inBuf(1 << 16), outBuf(1 << 16);
    uint64_t totalIn = 0, totalOut = 0;
    bool streamEnd = false, anyInput = false;
    while (!streamEnd) {
        in.read(reinterpret_cast<char*>(inBuf.data()), static_cast<std::streamsize>(inBuf.size()));
        size_t got = static_cast<size_t>(in.gcount());
        if (got == 0) break;
        anyInput = true; totalIn += got;
        z.next_in = inBuf.data(); z.avail_in = static_cast<uInt>(got);
        while (z.avail_in > 0 && !streamEnd) {
            z.next_out = outBuf.data(); z.avail_out = static_cast<uInt>(outBuf.size());
            int rc = inflate(&z, Z_NO_FLUSH);
            if (rc != Z_OK && rc != Z_STREAM_END) { inflateEnd(&z); return fail(rc == Z_DATA_ERROR ? "الحزمة ليست ملف gzip صالحاً أو تالفة" : "فشل فك ضغط الحزمة"); }
            size_t produced = outBuf.size() - z.avail_out;
            totalOut += produced;
            if (totalOut > limits.maxTotalBytes) { inflateEnd(&z); return fail("الحجم بعد الفك يتجاوز الحد المسموح"); }
            if (totalOut > (8ull << 20) && totalOut / std::max<uint64_t>(totalIn, 1) > limits.maxRatio) { inflateEnd(&z); return fail("الحزمة تبدو قنبلة ضغط (نسبة غير طبيعية)"); }
            if (!tp.feed(outBuf.data(), produced)) { inflateEnd(&z); return fail(tp.err); }
            if (rc == Z_STREAM_END) streamEnd = true;
            else if (produced == 0 && z.avail_in == 0) break;
        }
    }
    inflateEnd(&z);
    if (!anyInput) return fail("ملف الحزمة فارغ");
    if (!streamEnd) return fail("الحزمة مقطوعة (انتهى ملف gzip قبل اكتماله)");
    if (!tp.cleanEnd()) return fail("الحزمة مقطوعة (tar غير مكتمل)");

    // ---- ربط guid ↔ pathname ثم النقل (لا شيء يُكتب في destRoot قبل هذه النقطة)
    struct Item { std::string guid, path; };
    std::vector<Item> items;
    std::set<std::string> guids;
    for (auto& g : tp.hasAsset) guids.insert(g);
    for (auto& g : tp.hasMeta) guids.insert(g);
    for (auto& kv : tp.pathnames) guids.insert(kv.first);
    std::set<std::string> seen;
    for (auto& g : guids) {
        auto pn = tp.pathnames.find(g);
        bool hasA = tp.hasAsset.count(g) != 0, hasM = tp.hasMeta.count(g) != 0;
        if (pn == tp.pathnames.end()) { if (hasA) { info.skipped++; info.warnings.push_back("أصل بلا pathname: " + g); } continue; }
        if (!hasA && !hasM) continue;
        std::string p = pn->second;
        size_t nl = p.find_first_of("\r\n"); if (nl != std::string::npos) p.resize(nl);
        if (p.rfind("Assets/", 0) != 0 || p.size() <= 7 || !fs::isSafeRelativePath(p) || p.back() == '/') {
            info.skipped++; info.warnings.push_back("مسار مرفوض داخل الحزمة: \"" + p.substr(0, 80) + "\"");
            continue;
        }
        if (!seen.insert(p).second) { info.skipped++; info.warnings.push_back("مسار مكرر في الحزمة (تُرك الأول): " + p); continue; }
        items.push_back({g, p});
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.path < b.path; });
    bool any = false;
    for (auto& it : items) if (tp.hasAsset.count(it.guid)) any = true; else if (tp.hasMeta.count(it.guid)) any = true;
    if (items.empty() || !any) return fail("الحزمة لا تحتوي أصولاً صالحة" + (info.warnings.empty() ? std::string() : " (" + info.warnings[0] + ")"));

    // مسارات تُستخدم كمجلدات يجب ألا تكون ملفات
    std::set<std::string> asFile;
    for (auto& it : items) if (tp.hasAsset.count(it.guid)) asFile.insert(it.path);
    for (auto& it : items) {
        auto dest = fs::resolveInside(destRoot, it.path);
        if (!dest) { info.skipped++; info.warnings.push_back("مسار خطِر: " + it.path); continue; }
        bool conflict = false;
        for (stdfs::path q = stdfs::path(it.path).parent_path(); !q.empty() && q != "Assets"; q = q.parent_path())
            if (asFile.count(q.generic_string())) conflict = true;
        if (conflict) { info.skipped++; info.warnings.push_back("تعارض ملف/مجلد: " + it.path); continue; }
        if (tp.hasAsset.count(it.guid)) {
            stdfs::create_directories(dest->parent_path(), ec);
            stdfs::rename(tmp / (it.guid + ".asset"), *dest, ec);
            if (ec) { std::string m = "تعذّر نقل " + it.path + ": " + ec.message(); std::error_code e3; stdfs::remove_all(destRoot / "Assets", e3); return fail(m); }
            if (tp.hasMeta.count(it.guid)) stdfs::rename(tmp / (it.guid + ".meta"), stdfs::path(dest->string() + ".meta"), ec);
            info.assets++;
        } else {
            stdfs::create_directories(*dest, ec);
            info.folders++;
        }
    }
    if (info.assets == 0) { std::error_code e3; stdfs::remove_all(destRoot / "Assets", e3); return fail("الحزمة لا تحتوي أصولاً صالحة"); }
    std::error_code e4; stdfs::remove_all(tmp, e4);
    return Result::Ok();
}

}  // namespace hind
