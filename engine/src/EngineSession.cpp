#include "hind/EngineSession.h"

#include "hind/Version.h"

namespace hind {

EngineSession::EngineSession() {
    editor_.onChanged = [this] {
        if (project_ && !scenePath_.empty()) project_->autosaveScene(scene_, scenePath_);
    };
}

Result EngineSession::loadDefault() {
    editor_.reset();
    recovered_ = false;
    scenePath_ = project_->info().defaultScene;
    // تخطيط المحرر المحفوظ للمشروع (تالف أو غائب => الافتراضي)
    layout_ = EditorLayout::defaults();
    std::string txt;
    Json lj;
    if (fs::readFile(project_->root() / "ProjectSettings" / "EditorLayout.json", txt, nullptr, 1024 * 1024) &&
        Json::parse(txt, lj))
        EditorLayout::fromJson(lj, layout_);
    if (scenePath_.empty()) return Result::Ok();
    if (project_->hasRecovery(scenePath_)) {
        Result r = project_->loadRecovery(scenePath_, scene_);
        if (r) { recovered_ = true; return r; }  // نسخة تلقائية أحدث: تبقى "غير محفوظة"
    }
    return project_->loadScene(scenePath_, scene_);
}

Result EngineSession::saveLayout() {
    if (!project_) return Result::Fail("لا يوجد مشروع مفتوح");
    std::string err;
    if (!fs::writeFileAtomic(project_->root() / "ProjectSettings" / "EditorLayout.json", layout_.toJson().dump(2), &err))
        return Result::Fail(err);
    return Result::Ok();
}

Result EngineSession::createProject(const std::string& path, const std::string& name) {
    closeProject();
    Result r = Project::create(path, name, project_);
    if (!r) return r;
    return loadDefault();
}

Result EngineSession::openProject(const std::string& path) {
    closeProject();
    Result r = Project::open(path, project_);
    if (!r) return r;
    Result l = loadDefault();
    if (!l) { project_.reset(); return l; }
    return l;
}

void EngineSession::closeProject() {
    project_.reset();
    scene_.fromJson(Scene("Empty").toJson());
    scenePath_.clear();
    editor_.reset();
    recovered_ = false;
}

Result EngineSession::addObject(const std::string& name, int parentIndex) {
    if (!project_) return Result::Fail("لا يوجد مشروع مفتوح");
    Guid parent;
    if (parentIndex >= 0) {
        auto all = scene_.traverse();
        if (static_cast<size_t>(parentIndex) >= all.size()) return Result::Fail("رقم الأب غير موجود");
        parent = all[parentIndex]->id();
    }
    return editor_.createObject(name, parent);
}

Result EngineSession::deleteObject(int index) {
    if (!project_) return Result::Fail("لا يوجد مشروع مفتوح");
    auto all = scene_.traverse();
    if (index < 0 || static_cast<size_t>(index) >= all.size()) return Result::Fail("رقم الكائن غير موجود");
    editor_.select(all[index]->id());
    return editor_.deleteSelection();
}

Result EngineSession::save() {
    if (!project_) return Result::Fail("لا يوجد مشروع مفتوح");
    Result r = project_->saveScene(scene_, scenePath_);
    if (r) { editor_.history.markClean(); recovered_ = false; saveLayout(); }
    return r;
}

Result EngineSession::scanAssets(std::string& summary) {
    if (!project_) return Result::Fail("لا يوجد مشروع مفتوح");
    ScanReport rep;
    Result r = project_->assets().scan(rep);
    summary = rep.summaryAr();
    return r;
}

std::string EngineSession::hierarchyText() const {
    std::string out;
    int idx = 0;
    std::function<void(const GameObject*, int)> walk = [&](const GameObject* g, int depth) {
        out += std::to_string(idx++) + ": " + std::string(static_cast<size_t>(depth) * 2, ' ') + g->name() + "\n";
        for (auto* c : g->children()) walk(c, depth + 1);
    };
    for (auto* r : scene_.roots()) walk(r, 0);
    return out;
}

std::string EngineSession::projectSummary() const {
    if (!project_) return std::string(HIND_ENGINE_NAME) + " " + HIND_ENGINE_VERSION + " — لا يوجد مشروع مفتوح";
    return std::string(HIND_ENGINE_NAME) + " " + HIND_ENGINE_VERSION + "\nالمشروع: " + project_->info().name +
           "\nالمشهد: " + scenePath_ + "\nالكائنات: " + std::to_string(scene_.objectCount()) +
           "\nالأصول: " + std::to_string(project_->assets().count());
}

}  // namespace hind
