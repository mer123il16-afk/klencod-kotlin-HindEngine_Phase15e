#pragma once
#include <string>
#include <vector>

#include "hind/FileSystem.h"

namespace hind {

struct TarLimits {
    uint32_t maxEntries = 400000;
    uint64_t maxTotalBytes = 4ull << 30;  // مجموع ما يُفك
    uint64_t maxFileBytes = 1ull << 30;
    uint32_t maxRatio = 200;              // نسبة فك/ضغط قصوى (بعد أول 8MiB)
};

struct UnityPackageInfo {
    int assets = 0, folders = 0, skipped = 0;
    std::vector<std::string> warnings;
};

// يفك .unitypackage (tar.gz بصيغة <guid>/asset|asset.meta|pathname) إلى destRoot/Assets/... كمشروع.
// لا يكتب شيئاً داخل destRoot عند الفشل. لا يثق بأي اسم داخل الأرشيف: يقبل <32hex>/اسم-معروف فقط،
// ويتحقق من كل pathname (يجب أن يكون تحت Assets/ وآمناً)، ويتجاهل الروابط الرمزية.
Result extractUnityPackage(const std::filesystem::path& pkg, const std::filesystem::path& destRoot,
                           UnityPackageInfo& info, const TarLimits& limits = TarLimits());

}  // namespace hind
