#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "hind/FileSystem.h"

namespace hind {

struct ZipLimits {
    uint32_t maxEntries = 100000;
    uint64_t maxTotalBytes = 4ull << 30;   // مجموع الأحجام بعد الفك
    uint64_t maxFileBytes = 1ull << 30;    // أكبر ملف
    uint32_t maxRatio = 200;               // نسبة الضغط القصوى للملفات > 1MiB (قنبلة ضغط)
    uint32_t maxNameLen = 512;
};

struct ZipEntry {
    std::string name;       // مسار مُطبَّع بشرطات مائلة، بلا "/" أخيرة
    uint64_t compSize = 0, size = 0, localOffset = 0;
    uint32_t crc = 0;
    uint16_t method = 0;    // 0 مخزّن، 8 deflate
    bool isDir = false;
    bool extractable = true;
    std::string skipReason; // سبب عدم الفك (رابط رمزي، مشفّر، طريقة غير مدعومة)
};

struct ExtractReport {
    size_t files = 0;
    uint64_t bytes = 0;
};

// قارئ ZIP آمن. يرفض الأرشيف كله عند أي مسار خطِر (.. أو مطلق أو تعارض ملف/مجلد)
// أو حدود مخترقة، ولا يثق بالأحجام المعلنة عند الفك الفعلي.
class ZipArchive {
public:
    Result open(const std::filesystem::path& file, const ZipLimits& limits = ZipLimits());
    const std::vector<ZipEntry>& entries() const { return entries_; }
    uint64_t totalSize() const { return total_; }
    const std::vector<std::string>& ignored() const { return ignored_; }  // __MACOSX وما شابه

    // يفك ملفاً واحداً إلى مسار محدد (ينشئ المجلدات، يتحقق من CRC والحجم الفعلي)
    Result extractEntry(const ZipEntry& e, const std::filesystem::path& dest, uint64_t* actualBytes = nullptr);
    // يفك الكل (أو ما يطابق المرشّح) داخل destDir
    Result extractAll(const std::filesystem::path& destDir, ExtractReport& rep,
                      const std::function<bool(const ZipEntry&)>& filter = nullptr);

private:
    std::filesystem::path file_;
    ZipLimits limits_;
    std::vector<ZipEntry> entries_;
    std::vector<std::string> ignored_;
    uint64_t total_ = 0, fileSize_ = 0;
};

}  // namespace hind
