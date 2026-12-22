#include "hind/FileSystem.h"

#include <cstdio>
#include <fstream>
#include <system_error>
#if !defined(_WIN32)
#include <unistd.h>
#endif

namespace hind {
namespace fs {

namespace stdfs = std::filesystem;

bool isSafeRelativePath(const std::string& rel) {
    if (rel.empty() || rel.size() > 1024) return false;
    if (rel.find('\0') != std::string::npos) return false;
    if (rel.find('\\') != std::string::npos) return false;
    if (rel[0] == '/') return false;
    if (rel.size() >= 2 && rel[1] == ':') return false;  // C:
    size_t start = 0;
    while (start <= rel.size()) {
        size_t end = rel.find('/', start);
        if (end == std::string::npos) end = rel.size();
        std::string comp = rel.substr(start, end - start);
        if (comp.empty() && end != rel.size()) return false;  // "a//b"
        if (comp == "..") return false;
        start = end + 1;
    }
    return true;
}

std::optional<stdfs::path> resolveInside(const stdfs::path& root, const std::string& rel) {
    if (!isSafeRelativePath(rel)) return std::nullopt;
    std::error_code ec;
    stdfs::path canonRoot = stdfs::weakly_canonical(root, ec);
    if (ec) return std::nullopt;
    stdfs::path full = canonRoot / stdfs::path(rel);
    stdfs::path canonFull = stdfs::weakly_canonical(full, ec);  // يحلّ الروابط الرمزية الموجودة
    if (ec) return std::nullopt;
    stdfs::path relToRoot = canonFull.lexically_relative(canonRoot);
    if (relToRoot.empty() || *relToRoot.begin() == "..") return std::nullopt;
    return full;
}

bool readFile(const stdfs::path& p, std::string& out, std::string* err, uint64_t maxBytes) {
    std::error_code ec;
    auto size = stdfs::file_size(p, ec);
    if (ec) { if (err) *err = "تعذّر قراءة حجم الملف: " + p.string(); return false; }
    if (size > maxBytes) { if (err) *err = "الملف أكبر من الحد المسموح: " + p.string(); return false; }
    std::ifstream f(p, std::ios::binary);
    if (!f) { if (err) *err = "تعذّر فتح الملف: " + p.string(); return false; }
    out.resize(static_cast<size_t>(size));
    if (size) f.read(&out[0], static_cast<std::streamsize>(size));
    if (!f && size) { if (err) *err = "فشلت قراءة الملف: " + p.string(); return false; }
    return true;
}

bool writeFileAtomic(const stdfs::path& p, const std::string& data, std::string* err, bool keepBackup) {
    std::error_code ec;
    if (p.has_parent_path()) {
        stdfs::create_directories(p.parent_path(), ec);
        if (ec) { if (err) *err = "تعذّر إنشاء المجلد: " + p.parent_path().string(); return false; }
    }
    stdfs::path tmp = p;
    tmp += ".tmp";
    FILE* f = std::fopen(tmp.string().c_str(), "wb");
    if (!f) { if (err) *err = "تعذّر إنشاء ملف مؤقت: " + tmp.string(); return false; }
    bool ok = data.empty() || std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = (std::fflush(f) == 0) && ok;
#if !defined(_WIN32)
    if (ok) ok = (fsync(fileno(f)) == 0);
#endif
    ok = (std::fclose(f) == 0) && ok;
    if (!ok) {
        stdfs::remove(tmp, ec);
        if (err) *err = "فشلت الكتابة على القرص (ربما المساحة ممتلئة): " + p.string();
        return false;
    }
    if (keepBackup && stdfs::exists(p, ec)) {
        stdfs::path bak = p;
        bak += ".bak";
        stdfs::copy_file(p, bak, stdfs::copy_options::overwrite_existing, ec);  // فشل النسخ الاحتياطي لا يمنع الحفظ
    }
    stdfs::rename(tmp, p, ec);
    if (ec) {
        stdfs::remove(tmp, ec);
        if (err) *err = "فشل استبدال الملف: " + p.string();
        return false;
    }
    return true;
}

uint64_t fnv1a64(const void* data, size_t len, uint64_t h) {
    const unsigned char* b = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < len; ++i) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}

bool hashFile(const stdfs::path& p, uint64_t& out, std::string* err) {
    std::ifstream f(p, std::ios::binary);
    if (!f) { if (err) *err = "تعذّر فتح الملف للفحص: " + p.string(); return false; }
    char buf[64 * 1024];
    uint64_t h = 14695981039346656037ull;
    while (f) {
        f.read(buf, sizeof(buf));
        std::streamsize n = f.gcount();
        if (n > 0) h = fnv1a64(buf, static_cast<size_t>(n), h);
    }
    if (f.bad()) { if (err) *err = "فشلت قراءة الملف: " + p.string(); return false; }
    out = h;
    return true;
}

}  // namespace fs
}  // namespace hind
