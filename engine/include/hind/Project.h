#pragma once
#include <memory>
#include <string>

#include "hind/AssetDatabase.h"
#include "hind/FileSystem.h"
#include "hind/Scene.h"

namespace hind {

struct ProjectInfo {
    std::string name;
    std::string engineVersion;
    int formatVersion = 1;
    std::string defaultScene;  // نسبي، مثل Assets/Scenes/Main.hscene
};

class Project {
public:
    static Result create(const std::filesystem::path& root, const std::string& name, std::unique_ptr<Project>& out);
    static Result open(const std::filesystem::path& root, std::unique_ptr<Project>& out);
    ~Project();
    Project(const Project&) = delete;
    Project& operator=(const Project&) = delete;

    const ProjectInfo& info() const { return info_; }
    const std::filesystem::path& root() const { return root_; }
    AssetDatabase& assets() { return assets_; }
    // true إذا كانت الجلسة السابقة انتهت بانهيار (بقي ملف القفل)
    bool crashedLastSession() const { return crashed_; }

    Result saveScene(const Scene& s, const std::string& relPath);   // يحفظ ذرّياً مع نسخة .bak
    Result loadScene(const std::string& relPath, Scene& out);
    Result autosaveScene(const Scene& s, const std::string& relPath);
    bool hasRecovery(const std::string& relPath) const;             // نسخة تلقائية أحدث من الملف
    Result loadRecovery(const std::string& relPath, Scene& out);
    Result discardRecovery(const std::string& relPath);

private:
    Project() : assets_(std::filesystem::path()) {}
    Result initOpen();
    Result acquireLock();
    std::optional<std::filesystem::path> scenePath(const std::string& rel, std::string& err) const;
    std::filesystem::path recoveryPath(const std::string& rel) const;

    std::filesystem::path root_;
    ProjectInfo info_;
    AssetDatabase assets_;
    bool crashed_ = false;
    bool locked_ = false;
};

}  // namespace hind
