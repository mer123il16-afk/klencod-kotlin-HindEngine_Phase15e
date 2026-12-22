#pragma once
// الشحن (المراحل 13–15): أرشيف .hindpack، قوالب المشاريع، تصدير اللعبة (بيانات + manifest، بدون APK)، وProfiler.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "hind/FileSystem.h"
#include "hind/Project.h"

namespace hind {

// ---- .hindpack: "HPAK" | u32 version=1 | u32 count | { u16 pathLen | path | u64 size | u32 crc32 | data }* ----
struct PackEntry { std::string path; std::vector<uint8_t> data; };
Result packBuild(const std::vector<PackEntry>& in, std::vector<uint8_t>& out);
Result packParse(const std::vector<uint8_t>& bytes, std::vector<PackEntry>& out);   // يتحقق من CRC والمسارات والحدود
Result packDirectory(const std::filesystem::path& dir, const std::filesystem::path& outFile);   // يتجاوز Library/Temp/.bak/الروابط
Result unpackTo(const std::filesystem::path& packFile, const std::filesystem::path& destDir);   // لا يستبدل ملفاً موجوداً

// ---- قوالب المشاريع ----
std::vector<std::string> projectTemplateIds();   // empty, basic3d, physics
Result createFromTemplate(const std::filesystem::path& root, const std::string& name, const std::string& templateId, std::unique_ptr<Project>& out);

// ---- التصدير ----
struct ExportOptions { std::string packageName = "com.hindgame.mygame", appName = "HIND Game", versionName = "1.0"; int versionCode = 1; };
struct ExportReport { bool apkBuilt = false; size_t files = 0; uint64_t packBytes = 0; std::vector<std::string> notes; };
Result validatePackageName(const std::string& pkg);
// ينتج outDir/{game.hindpack, export.json, README_AR.txt, .github/workflows/build-apk.yml}. لا يبني APK ولا يدّعي ذلك.
Result exportGame(Project& project, const std::filesystem::path& outDir, const ExportOptions& opts, ExportReport& rep);

// ---- Profiler: نافذة متحركة لأزمنة الإطارات (مللي ثانية) ----
class Profiler {
public:
    explicit Profiler(size_t window = 300) : window_(window < 1 ? 1 : (window > 100000 ? 100000 : window)) {}
    void record(float ms);          // القيم غير المنتهية أو السالبة أو > 60000 تُهمل
    void reset() { v_.clear(); head_ = 0; }
    size_t count() const { return v_.size(); }
    double avgMs() const;
    double maxMs() const;
    double p95Ms() const;
    double fps() const { double a = avgMs(); return a > 0 ? 1000.0 / a : 0; }
private:
    size_t window_, head_ = 0;
    std::vector<float> v_;
};

}  // namespace hind
