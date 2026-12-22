#include "hind/SceneManager.h"

namespace hind {

Result SceneManager::load(const std::string& relPath, bool additive) {
    if (additive && get(relPath)) return Result::Fail("المشهد محمّل مسبقاً: " + relPath);
    auto s = std::make_unique<Scene>(relPath);
    Result r = project_.loadScene(relPath, *s);   // يرفض المسارات الخطرة ويتحقق من الصيغة
    if (!r.ok) return r;
    if (!additive) { entries_.clear(); active_.clear(); }
    entries_.push_back({relPath, std::move(s)});
    if (active_.empty()) active_ = relPath;
    return Result::Ok();
}

Result SceneManager::unload(const std::string& relPath) {
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].path != relPath) continue;
        entries_.erase(entries_.begin() + i);
        if (active_ == relPath) active_ = entries_.empty() ? std::string() : entries_.front().path;
        return Result::Ok();
    }
    return Result::Fail("المشهد غير محمّل: " + relPath);
}

Result SceneManager::setActive(const std::string& relPath) {
    if (!get(relPath)) return Result::Fail("المشهد غير محمّل: " + relPath);
    active_ = relPath;
    return Result::Ok();
}

Scene* SceneManager::active() const { return get(active_); }

Scene* SceneManager::get(const std::string& relPath) const {
    for (auto& e : entries_) if (e.path == relPath) return e.scene.get();
    return nullptr;
}

std::vector<Scene*> SceneManager::all() const {
    std::vector<Scene*> v; for (auto& e : entries_) v.push_back(e.scene.get()); return v;
}

size_t SceneManager::totalObjects() const {
    size_t n = 0; for (auto& e : entries_) n += e.scene->objectCount(); return n;
}

}  // namespace hind
