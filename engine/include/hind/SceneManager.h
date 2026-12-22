#pragma once
// إدارة عدة مشاهد مفتوحة معاً (تحميل إضافي Additive / إلغاء تحميل / مشهد فعّال).
#include <memory>
#include <string>
#include <vector>

#include "hind/FileSystem.h"
#include "hind/Project.h"
#include "hind/Scene.h"

namespace hind {

class SceneManager {
public:
    explicit SceneManager(Project& project) : project_(project) {}

    // additive=false: يستبدل كل المشاهد المحمّلة. عند الفشل تبقى الحالة كما هي.
    Result load(const std::string& relPath, bool additive);
    Result unload(const std::string& relPath);
    Result setActive(const std::string& relPath);

    size_t count() const { return entries_.size(); }
    Scene* active() const;
    const std::string& activePath() const { return active_; }
    Scene* get(const std::string& relPath) const;
    std::vector<Scene*> all() const;      // بترتيب التحميل
    size_t totalObjects() const;

private:
    struct Entry { std::string path; std::unique_ptr<Scene> scene; };
    Project& project_;
    std::vector<Entry> entries_;
    std::string active_;
};

}  // namespace hind
