#pragma once
#include <functional>
#include <memory>
#include <string>

#include "hind/Project.h"
#include "hind/editor/Editor.h"
#include "hind/editor/Layout.h"

namespace hind {

// واجهة الجلسة التي يستدعيها JNI (وتُختبر على الحاسوب بدون أندرويد).
class EngineSession {
public:
    EngineSession();
    Result createProject(const std::string& path, const std::string& name);
    Result openProject(const std::string& path);
    void closeProject();
    bool hasProject() const { return project_ != nullptr; }

    Result addObject(const std::string& name, int parentIndex = -1);  // parentIndex: ترتيب العنصر في hierarchyText
    Result deleteObject(int index);
    Result save();
    Result scanAssets(std::string& summary);

    std::string hierarchyText() const;  // شجرة نصية بمسافات
    std::string projectSummary() const;
    Scene& scene() { return scene_; }
    Editor& editor() { return editor_; }
    EditorLayout& layout() { return layout_; }
    Result saveLayout();
    bool dirty() const { return editor_.dirty() || recovered_; }
    const std::string& scenePath() const { return scenePath_; }
    Project* project() { return project_.get(); }

private:
    Result loadDefault();
    std::unique_ptr<Project> project_;
    Scene scene_{"Main"};
    Editor editor_{scene_};
    EditorLayout layout_ = EditorLayout::defaults();
    std::string scenePath_;
    bool recovered_ = false;
};

}  // namespace hind
