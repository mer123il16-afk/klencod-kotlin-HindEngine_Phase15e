#include "hind/import/Zip.h"

#include <zlib.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>

namespace hind {
namespace stdfs = std::filesystem;

namespace {
uint16_t rd16(const unsigned char* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t rd32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }
}  // namespace

Result ZipArchive::open(const stdfs::path& file, const ZipLimits& limits) {
    entries_.clear(); ignored_.clear(); total_ = 0;
    file_ = file; limits_ = limits;
    std::error_code ec;
    fileSize_ = stdfs::file_size(file, ec);
    if (ec) return Result::Fail("تعذّر فتح الملف المضغوط");
    if (fileSize_ < 22) return Result::Fail("الملف ليس أرشيف ZIP صالحاً (صغير جداً)");
    std::ifstream f(file, std::ios::binary);
    if (!f) return Result::Fail("تعذّر فتح الملف المضغوط");

    // البحث عن نهاية الدليل المركزي (EOCD)
    size_t tail = static_cast<size_t>(std::min<uint64_t>(fileSize_, 22 + 65535));
    std::vector<unsigned char> buf(tail);
    f.seekg(static_cast<std::streamoff>(fileSize_ - tail));
    f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(tail));
    if (!f) return Result::Fail("فشلت قراءة الملف المضغوط");
    long eocd = -1;
    for (long i = static_cast<long>(tail) - 22; i >= 0; --i)
        if (rd32(&buf[i]) == 0x06054b50) { eocd = i; break; }
    if (eocd < 0) return Result::Fail("الملف ليس أرشيف ZIP صالحاً أو تالف (لا نهاية دليل)");
    const unsigned char* e = &buf[eocd];
    uint32_t count = rd16(e + 10), cdSize = rd32(e + 12), cdOff = rd32(e + 16);
    if (count == 0xFFFF || cdSize == 0xFFFFFFFFu || cdOff == 0xFFFFFFFFu)
        return Result::Fail("أرشيفات Zip64 غير مدعومة حالياً");
    if (count > limits.maxEntries) return Result::Fail("عدد الملفات داخل الأرشيف يتجاوز الحد المسموح");
    if (static_cast<uint64_t>(cdOff) + cdSize > fileSize_ || cdSize > 64u * 1024 * 1024)
        return Result::Fail("الدليل المركزي للأرشيف تالف");

    std::vector<unsigned char> cd(cdSize);
    f.seekg(cdOff);
    f.read(reinterpret_cast<char*>(cd.data()), cdSize);
    if (!f) return Result::Fail("فشلت قراءة الدليل المركزي");

    std::set<std::string> names, files;
    size_t pos = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (pos + 46 > cd.size() || rd32(&cd[pos]) != 0x02014b50) return Result::Fail("الدليل المركزي تالف");
        const unsigned char* p = &cd[pos];
        uint16_t madeBy = rd16(p + 4), flags = rd16(p + 8), method = rd16(p + 10);
        uint32_t crc = rd32(p + 16), csize = rd32(p + 20), usize = rd32(p + 24);
        uint16_t nlen = rd16(p + 28), xlen = rd16(p + 30), clen = rd16(p + 32);
        uint32_t ext = rd32(p + 38), loff = rd32(p + 42);
        if (pos + 46 + nlen + xlen + clen > cd.size()) return Result::Fail("الدليل المركزي تالف");
        if (nlen == 0 || nlen > limits.maxNameLen) return Result::Fail("اسم ملف غير صالح داخل الأرشيف");
        std::string name(reinterpret_cast<const char*>(p + 46), nlen);
        pos += 46 + nlen + xlen + clen;

        if (name.find('\0') != std::string::npos) return Result::Fail("الأرشيف يحتوي اسماً خبيثاً (NUL)");
        std::replace(name.begin(), name.end(), '\\', '/');
        bool isDir = !name.empty() && name.back() == '/';
        while (!name.empty() && name.back() == '/') name.pop_back();
        if (name.empty()) return Result::Fail("اسم ملف غير صالح داخل الأرشيف");
        if (!fs::isSafeRelativePath(name))
            return Result::Fail("الأرشيف يحتوي مسارات خطِرة (خروج من المجلد): \"" + name.substr(0, 80) + "\" — تم رفضه بالكامل");
        if (name.rfind("__MACOSX/", 0) == 0 || name == ".DS_Store" || (name.size() > 10 && name.compare(name.size() - 10, 10, "/.DS_Store") == 0)) {
            ignored_.push_back(name);
            continue;
        }
        if (!names.insert(name).second) return Result::Fail("الأرشيف يحتوي اسماً مكرراً: \"" + name.substr(0, 80) + "\"");

        ZipEntry en;
        en.name = name; en.isDir = isDir; en.method = method; en.crc = crc;
        en.compSize = csize; en.size = usize; en.localOffset = loff;
        if (!isDir) {
            if (csize == 0xFFFFFFFFu || usize == 0xFFFFFFFFu) return Result::Fail("أرشيفات Zip64 غير مدعومة حالياً");
            if (static_cast<uint64_t>(loff) + 30 + csize > fileSize_) return Result::Fail("إزاحة ملف خارج حدود الأرشيف: " + name.substr(0, 80));
            if (usize > limits.maxFileBytes) return Result::Fail("ملف داخل الأرشيف أكبر من الحد المسموح: " + name.substr(0, 80));
            total_ += usize;
            if (total_ > limits.maxTotalBytes) return Result::Fail("الحجم الكلي بعد الفك يتجاوز الحد المسموح");
            if (usize > (1u << 20) && csize > 0 && usize / csize > limits.maxRatio)
                return Result::Fail("الأرشيف يبدو قنبلة ضغط (نسبة ضغط غير طبيعية): " + name.substr(0, 80));
            if (usize > (1u << 20) && csize == 0) return Result::Fail("بيانات أرشيف غير متسقة: " + name.substr(0, 80));
            bool symlink = (madeBy >> 8) == 3 && ((ext >> 16) & 0xF000) == 0xA000;
            if (symlink) { en.extractable = false; en.skipReason = "رابط رمزي"; }
            else if (flags & 1) { en.extractable = false; en.skipReason = "ملف مشفّر"; }
            else if (method != 0 && method != 8) { en.extractable = false; en.skipReason = "طريقة ضغط غير مدعومة"; }
            else if (method == 0 && csize != usize) return Result::Fail("بيانات أرشيف غير متسقة: " + name.substr(0, 80));
            files.insert(name);
        }
        entries_.push_back(std::move(en));
    }
    // تعارض ملف/مجلد: ملف "a" مع "a/b"
    for (auto& n : names) {
        for (size_t s = n.find('/'); s != std::string::npos; s = n.find('/', s + 1))
            if (files.count(n.substr(0, s))) return Result::Fail("الأرشيف يحتوي تعارضاً بين ملف ومجلد: " + n.substr(0, 80));
    }
    return Result::Ok();
}

Result ZipArchive::extractEntry(const ZipEntry& en, const stdfs::path& dest, uint64_t* actual) {
    if (actual) *actual = 0;
    if (en.isDir) { std::error_code ec; stdfs::create_directories(dest, ec); return Result::Ok(); }
    if (!en.extractable) return Result::Fail("لا يمكن فك \"" + en.name + "\": " + en.skipReason);
    std::ifstream f(file_, std::ios::binary);
    if (!f) return Result::Fail("تعذّر فتح الأرشيف");
    unsigned char lh[30];
    f.seekg(static_cast<std::streamoff>(en.localOffset));
    f.read(reinterpret_cast<char*>(lh), 30);
    if (!f || rd32(lh) != 0x04034b50) return Result::Fail("ترويسة الملف تالفة: " + en.name);
    uint64_t dataOff = en.localOffset + 30 + rd16(lh + 26) + rd16(lh + 28);
    if (dataOff + en.compSize > fileSize_) return Result::Fail("بيانات الملف خارج حدود الأرشيف: " + en.name);
    f.seekg(static_cast<std::streamoff>(dataOff));

    std::error_code ec;
    if (dest.has_parent_path()) stdfs::create_directories(dest.parent_path(), ec);
    if (stdfs::exists(dest, ec)) return Result::Fail("الملف موجود مسبقاً: " + dest.filename().string());
    stdfs::path tmp = dest;
    tmp += ".part";
    FILE* out = std::fopen(tmp.string().c_str(), "wb");
    if (!out) return Result::Fail("تعذّر إنشاء الملف: " + dest.filename().string());
    auto fail = [&](const std::string& msg) { std::fclose(out); stdfs::remove(tmp, ec); return Result::Fail(msg); };

    uLong crc = crc32(0L, Z_NULL, 0);
    uint64_t written = 0, remaining = en.compSize;
    std::vector<unsigned char> in(64 * 1024), o(64 * 1024);
    z_stream zs;
    std::memset(&zs, 0, sizeof(zs));
    bool inflating = en.method == 8;
    if (inflating && inflateInit2(&zs, -15) != Z_OK) return fail("فشل تهيئة فك الضغط");
    bool streamEnd = !inflating;
    auto emit = [&](const unsigned char* d, size_t n) -> bool {
        written += n;
        if (written > en.size) return false;  // الحجم الفعلي أكبر من المعلن
        crc = crc32(crc, d, static_cast<uInt>(n));
        return std::fwrite(d, 1, n, out) == n;
    };
    while (remaining > 0 || (inflating && !streamEnd)) {
        size_t n = static_cast<size_t>(std::min<uint64_t>(remaining, in.size()));
        if (n) {
            f.read(reinterpret_cast<char*>(in.data()), static_cast<std::streamsize>(n));
            if (!f) { if (inflating) inflateEnd(&zs); return fail("الأرشيف مقطوع: " + en.name); }
            remaining -= n;
        }
        if (!inflating) { if (!emit(in.data(), n)) return fail("بيانات الملف غير متسقة: " + en.name); continue; }
        zs.next_in = in.data(); zs.avail_in = static_cast<uInt>(n);
        do {
            zs.next_out = o.data(); zs.avail_out = static_cast<uInt>(o.size());
            int rc = inflate(&zs, Z_NO_FLUSH);
            if (rc != Z_OK && rc != Z_STREAM_END && rc != Z_BUF_ERROR) { inflateEnd(&zs); return fail("بيانات مضغوطة تالفة: " + en.name); }
            size_t produced = o.size() - zs.avail_out;
            if (produced && !emit(o.data(), produced)) { inflateEnd(&zs); return fail("حجم الملف الفعلي لا يطابق المعلن (أرشيف مشبوه): " + en.name); }
            if (rc == Z_STREAM_END) { streamEnd = true; break; }
            if (rc == Z_BUF_ERROR && zs.avail_in == 0) break;
        } while (zs.avail_out == 0);
        if (n == 0 && !streamEnd) { inflateEnd(&zs); return fail("بيانات مضغوطة ناقصة: " + en.name); }
    }
    if (inflating) inflateEnd(&zs);
    if (!streamEnd || written != en.size) return fail("حجم الملف بعد الفك لا يطابق المعلن: " + en.name);
    if (static_cast<uint32_t>(crc) != en.crc) return fail("فحص CRC فشل (ملف تالف): " + en.name);
    if (std::fflush(out) != 0 || std::fclose(out) != 0) { stdfs::remove(tmp, ec); return Result::Fail("فشلت الكتابة (المساحة ممتلئة؟)"); }
    stdfs::rename(tmp, dest, ec);
    if (ec) { stdfs::remove(tmp, ec); return Result::Fail("تعذّر إنهاء كتابة الملف: " + en.name); }
    if (actual) *actual = written;
    return Result::Ok();
}

Result ZipArchive::extractAll(const stdfs::path& destDir, ExtractReport& rep, const std::function<bool(const ZipEntry&)>& filter) {
    rep = ExtractReport();
    std::error_code ec;
    stdfs::create_directories(destDir, ec);
    auto sp = stdfs::space(destDir, ec);
    if (!ec && sp.available < total_ + total_ / 10 + (1u << 20)) return Result::Fail("مساحة التخزين غير كافية لفك الأرشيف");
    uint64_t budget = limits_.maxTotalBytes;
    for (auto& en : entries_) {
        if (filter && !filter(en)) continue;
        if (!en.extractable) continue;
        auto dest = fs::resolveInside(destDir, en.name);
        if (!dest) return Result::Fail("مسار خطِر أثناء الفك: " + en.name);
        uint64_t got = 0;
        Result r = extractEntry(en, *dest, &got);
        if (!r) return r;
        if (!en.isDir) {
            if (got > budget) return Result::Fail("الحجم الفعلي بعد الفك يتجاوز الحد المسموح");
            budget -= got;
            ++rep.files; rep.bytes += got;
        }
    }
    return Result::Ok();
}

}  // namespace hind
