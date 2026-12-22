#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace hind {

struct Result {
    bool ok = true;
    std::string error;  // رسالة عربية واضحة عند الفشل
    static Result Ok() { return {}; }
    static Result Fail(std::string e) { return {false, std::move(e)}; }
    explicit operator bool() const { return ok; }
};

namespace fs {

// مسار نسبي آمن: غير فارغ، بلا NUL، بلا "\" ولا "..", غير مطلق، ولا حرف قرص (C:).
bool isSafeRelativePath(const std::string& rel);

// يدمج root/rel ويتأكد أن الناتج داخل root فعلاً (يتحقق من الروابط الرمزية أيضاً).
std::optional<std::filesystem::path> resolveInside(const std::filesystem::path& root, const std::string& rel);

bool readFile(const std::filesystem::path& p, std::string& out, std::string* err = nullptr,
              uint64_t maxBytes = 256ull * 1024 * 1024);

// كتابة ذرّية: ملف مؤقت ثم إعادة تسمية. عند keepBackup يُحفظ الإصدار السابق باسم .bak
bool writeFileAtomic(const std::filesystem::path& p, const std::string& data, std::string* err = nullptr,
                     bool keepBackup = false);

uint64_t fnv1a64(const void* data, size_t len, uint64_t seed = 14695981039346656037ull);
bool hashFile(const std::filesystem::path& p, uint64_t& out, std::string* err = nullptr);

}  // namespace fs
}  // namespace hind
