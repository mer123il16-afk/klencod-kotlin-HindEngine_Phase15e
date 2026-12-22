#include <fstream>

#include "TestFramework.h"
#include "hind/Project.h"

using namespace hind;
namespace stdfs = std::filesystem;

static std::unique_ptr<Project> makeProject(const stdfs::path& root) {
    std::unique_ptr<Project> p;
    Result r = Project::create(root, "TestGame", p);
    if (!r) std::printf("    create failed: %s\n", r.error.c_str());
    return p;
}

TEST(project_create_layout) {
    TempDir d;
    auto root = d.path / "game";
    auto p = makeProject(root);
    CHECK(p != nullptr);
    CHECK(stdfs::exists(root / "project.hind.json"));
    CHECK(stdfs::exists(root / "Assets/Scenes/Main.hscene"));
    CHECK(stdfs::exists(root / "Assets/Scenes/Main.hscene.meta"));
    CHECK(stdfs::exists(root / "ProjectSettings/ProjectSettings.json"));
    CHECK_EQ(p->info().name, std::string("TestGame"));
    Scene s;
    CHECK(p->loadScene(p->info().defaultScene, s).ok);
    CHECK(s.findByName("Main Camera") != nullptr);
    CHECK(s.findByName("Directional Light") != nullptr);
}

TEST(project_create_validation) {
    TempDir d;
    std::unique_ptr<Project> p;
    CHECK(!Project::create(d.path / "a", "", p).ok);
    CHECK(!Project::create(d.path / "a", std::string(100, 'x'), p).ok);
    stdfs::create_directories(d.path / "full");
    std::ofstream(d.path / "full" / "x.txt") << "x";
    CHECK(!Project::create(d.path / "full", "G", p).ok);  // لا نكتب فوق مجلد غير فارغ
    CHECK(stdfs::exists(d.path / "full" / "x.txt"));
}

TEST(project_double_open_blocked_and_lock_released) {
    TempDir d;
    auto root = d.path / "g";
    {
        auto p = makeProject(root);
        std::unique_ptr<Project> q;
        Result r = Project::open(root, q);
        CHECK(!r.ok);  // مفتوح بالفعل
    }
    std::unique_ptr<Project> q;
    CHECK(Project::open(root, q).ok);  // القفل أُزيل عند الإغلاق
    CHECK(!q->crashedLastSession());
}

TEST(project_detects_crash_from_stale_lock) {
    TempDir d;
    auto root = d.path / "g";
    makeProject(root).reset();
    std::ofstream(root / "Library/session.lock") << "999999999";  // pid غير موجود
    std::unique_ptr<Project> q;
    CHECK(Project::open(root, q).ok);
    CHECK(q->crashedLastSession());
}

TEST(project_save_load_scene_with_backup) {
    TempDir d;
    auto root = d.path / "g";
    auto p = makeProject(root);
    Scene s("Main");
    s.createObject("One");
    CHECK(p->saveScene(s, "Assets/Scenes/Main.hscene").ok);
    s.createObject("Two");
    CHECK(p->saveScene(s, "Assets/Scenes/Main.hscene").ok);
    CHECK(stdfs::exists(root / "Assets/Scenes/Main.hscene.bak"));
    Scene t;
    CHECK(p->loadScene("Assets/Scenes/Main.hscene", t).ok);
    CHECK_EQ(t.objectCount(), 2u);
}

TEST(project_rejects_unsafe_scene_paths) {
    TempDir d;
    auto p = makeProject(d.path / "g");
    Scene s;
    for (const char* bad : {"../evil.hscene", "/tmp/evil.hscene", "Assets/../../evil.hscene", "Assets/x.txt",
                            "Library/x.hscene", "Assets\\x.hscene"}) {
        CHECK(!p->saveScene(s, bad).ok);
        CHECK(!p->loadScene(bad, s).ok);
    }
    CHECK(!stdfs::exists(d.path / "evil.hscene"));
}

TEST(project_corrupt_scene_gives_clear_error_and_keeps_file) {
    TempDir d;
    auto root = d.path / "g";
    auto p = makeProject(root);
    std::ofstream(root / "Assets/Scenes/Bad.hscene") << "{ not json";
    Scene s;
    s.createObject("keep");
    Result r = p->loadScene("Assets/Scenes/Bad.hscene", s);
    CHECK(!r.ok);
    CHECK(!r.error.empty());
    CHECK_EQ(s.objectCount(), 1u);
    CHECK(stdfs::exists(root / "Assets/Scenes/Bad.hscene"));  // لا نحذف ملفات المستخدم
}

TEST(project_open_rejects_bad_or_future_projects) {
    TempDir d;
    std::unique_ptr<Project> p;
    CHECK(!Project::open(d.path / "nothing", p).ok);
    stdfs::create_directories(d.path / "x/Assets");
    std::ofstream(d.path / "x/project.hind.json") << R"({"format":"hindproject","formatVersion":99,"name":"N"})";
    CHECK(!Project::open(d.path / "x", p).ok);
    std::ofstream(d.path / "x/project.hind.json") << "garbage";
    CHECK(!Project::open(d.path / "x", p).ok);
}

TEST(project_autosave_and_recovery) {
    TempDir d;
    auto root = d.path / "g";
    const std::string rel = "Assets/Scenes/Main.hscene";
    {
        auto p = makeProject(root);
        Scene s("Main");
        s.createObject("Saved");
        CHECK(p->saveScene(s, rel).ok);
        CHECK(!p->hasRecovery(rel));
        s.createObject("Unsaved work");
        CHECK(p->autosaveScene(s, rel).ok);
        CHECK(p->hasRecovery(rel));
    }
    // محاكاة انهيار: نعيد القفل
    std::ofstream(root / "Library/session.lock") << "999999999";
    std::unique_ptr<Project> q;
    CHECK(Project::open(root, q).ok);
    CHECK(q->crashedLastSession());
    CHECK(q->hasRecovery(rel));
    Scene rec;
    CHECK(q->loadRecovery(rel, rec).ok);
    CHECK(rec.findByName("Unsaved work") != nullptr);
    Scene disk;
    CHECK(q->loadScene(rel, disk).ok);
    CHECK(disk.findByName("Unsaved work") == nullptr);  // الملف الأصلي سليم
    CHECK(q->saveScene(rec, rel).ok);
    CHECK(!q->hasRecovery(rel));  // الحفظ ينظف الاسترداد
}
