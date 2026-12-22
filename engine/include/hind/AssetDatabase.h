#pragma once
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "hind/FileSystem.h"
#include "hind/Ids.h"
#include "hind/Json.h"

namespace hind {

enum class AssetType { Unknown, Model, Texture, Audio, Scene, Script, Material, Prefab, Data, Font, Animation, Shader };

const char* assetTypeName(AssetType t);
AssetType assetTypeFromName(const std::string& n);
AssetType assetTypeFromExtension(std::string ext);  // مثل ".png" (غير حساس لحالة الأحرف)

struct AssetRecord {
    Guid guid;
    std::string path;  // نسبي من جذر المشروع، مثل Assets/Textures/a.png
    AssetType type = AssetType::Unknown;
    uint64_t size = 0;
    int64_t mtime = 0;
    uint64_t hash = 0;
};

struct ScanReport {
    std::vector<std::string> added, modified, removed, moved, repairedMeta, duplicateGuidFixed, skipped;
    size_t unchanged = 0;
    bool anyChange() const {
        return !(added.empty() && modified.empty() && removed.empty() && moved.empty() && repairedMeta.empty() &&
                 duplicateGuidFixed.empty());
    }
    std::string summaryAr() const;
};

// قاعدة الأصول: لكل ملف داخل Assets/ ملف <name>.meta يحمل المعرّف الثابت وإعدادات الاستيراد.
// الكاش (Library/assetdb.json) يمكن حذفه دون فقدان أي معرّف.
class AssetDatabase {
public:
    explicit AssetDatabase(std::filesystem::path projectRoot);

    void setMaxFileSize(uint64_t bytes) { maxFileSize_ = bytes; }

    Result load();   // يقرأ الكاش إن وُجد (كاش تالف يُتجاهل)
    Result save();   // يكتب الكاش
    Result scan(ScanReport& report);  // يزامن القاعدة مع القرص ثم يحفظ

    const AssetRecord* findByGuid(const Guid& g) const;
    const AssetRecord* findByPath(const std::string& rel) const;
    std::vector<AssetRecord> all() const;  // مرتبة حسب المسار
    std::vector<AssetRecord> query(AssetType type, const std::string& nameContains = "") const;
    size_t count() const { return byGuid_.size(); }

    // إعدادات الاستيراد تُحفظ في ملف .meta
    Json importSettings(const Guid& g) const;
    Result setImportSettings(const Guid& g, const Json& settings);

    // الاعتماديات (من يحتاج من)
    Result setDependencies(const Guid& from, const std::vector<Guid>& to);
    std::vector<Guid> dependenciesOf(const Guid& g) const;
    std::vector<Guid> dependentsOf(const Guid& g) const;

private:
    std::filesystem::path metaPathFor(const std::string& rel) const;
    Result writeMeta(const std::string& rel, const Guid& g, AssetType t, const Json& settings);
    std::filesystem::path cachePath() const;

    std::filesystem::path root_;
    uint64_t maxFileSize_ = 1024ull * 1024 * 1024;
    std::unordered_map<Guid, AssetRecord> byGuid_;
    std::map<std::string, Guid> byPath_;
    std::map<Guid, std::vector<Guid>> deps_;
};

}  // namespace hind
