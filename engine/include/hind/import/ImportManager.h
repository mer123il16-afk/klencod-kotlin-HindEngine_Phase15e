#pragma once
#include <map>
#include <string>
#include <vector>

#include "hind/Project.h"

namespace hind {

// حالات صادقة: لا نُظهر "نجاح" إلا لما تم فعلاً.
enum class ImportStatus { Imported, Partial, NeedsConversion, Unsupported, Failed, Ignored };
const char* importStatusName(ImportStatus s);

constexpr int kImporterVersion = 1;

// ---------------- استيراد أصل واحد (تحويل + كاش)
struct AssetImportResult {
    ImportStatus status = ImportStatus::Failed;
    std::string note;        // ملاحظة عربية
    bool skipped = false;    // لم يتغير المصدر منذ آخر استيراد ناجح
    Json info;               // معلومات (عدد مثلثات، أبعاد، مدة...)
    std::vector<std::string> warnings;
};

// يستورد أصلاً موجوداً في قاعدة الأصول: يحوّل النماذج إلى Library/Converted/<guid>_<i>.hmesh
// ويكتب Library/ImportInfo/<guid>.json (هاش المصدر + إصدار المستورد) لتجنب إعادة الاستيراد بلا داعٍ.
AssetImportResult importAsset(Project& p, const AssetRecord& rec, bool force = false);

// ---------------- تحليل ما قبل الاستيراد
struct ImportItem {
    std::string path;        // نسبي لجذر الاستيراد (لمشروع Unity: بعد إزالة Assets/)
    AssetType type = AssetType::Unknown;
    ImportStatus status = ImportStatus::Imported;  // "Imported" هنا تعني "مدعوم ويُتوقع نجاحه"
    std::string note;
    uint64_t size = 0;
};

struct Analysis {
    std::string id, source, kind;   // kind: zip | folder | file | unitypackage
    bool unityProject = false;
    std::string unityVersion;
    std::string name;               // اسم مجلد الوجهة المقترح
    std::map<std::string, int> counts;  // لكل نوع أصل + "ignored" + "unsupported"
    std::vector<ImportItem> items;
    std::vector<std::string> warnings;
    uint64_t bytesNeeded = 0;
    Json toJson() const;
};

struct ImportedItem {
    std::string source, dest;       // dest نسبي من جذر المشروع
    ImportStatus status = ImportStatus::Failed;
    std::string note;
    std::string guid;
};

struct ImportReport {
    std::string id, destFolder;
    std::vector<ImportedItem> items;
    std::map<std::string, int> totals;  // imported/partial/needsConversion/unsupported/failed
    std::vector<std::string> warnings;
    std::string summaryAr() const;
    Json toJson() const;
};

class ImportManager {
public:
    explicit ImportManager(Project& p);  // يمسح بقايا Library/ImportStaging من جلسات سابقة
    Result analyze(const std::filesystem::path& source, Analysis& out);
    // selected فارغ = كل المدعوم. لا يكتب شيئاً داخل Assets/ إلا عند نجاح الفك كاملاً.
    Result run(const std::string& id, const std::vector<std::string>& selected, ImportReport& out);
    Result cancel(const std::string& id);
    bool hasPending(const std::string& id) const { return pending_.count(id) != 0; }

private:
    struct Pending {
        Analysis a;
        std::filesystem::path source;
        std::filesystem::path pkgStaging;  // مشروع مفكوك من .unitypackage (يُحذف عند الإنهاء/الإلغاء)
        std::map<std::string, std::string> srcOf;  // item.path -> اسم الملف داخل المصدر (zip entry أو مسار نسبي)
    };
    Project& p_;
    std::map<std::string, Pending> pending_;
    int counter_ = 0;
};

}  // namespace hind
