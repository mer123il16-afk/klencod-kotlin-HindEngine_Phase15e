#include <fstream>
#include "TestFramework.h"
#include "hind/EngineSession.h"

using namespace hind;

TEST(session_full_flow) {
    TempDir d;
    EngineSession s;
    CHECK(!s.addObject("x").ok);  // بدون مشروع
    CHECK(s.createProject((d.path / "p").string(), "Demo").ok);
    CHECK(s.hasProject());
    std::string h = s.hierarchyText();
    CHECK(h.find("Main Camera") != std::string::npos);
    CHECK(s.addObject("Player").ok);
    CHECK(s.addObject("Weapon", 2).ok);  // ابن Player؟ فهرس 2 = Player
    CHECK(s.save().ok);
    s.closeProject();
    CHECK(!s.hasProject());

    EngineSession s2;
    CHECK(s2.openProject((d.path / "p").string()).ok);
    std::string h2 = s2.hierarchyText();
    CHECK(h2.find("Player") != std::string::npos);
    CHECK(h2.find("  Weapon") != std::string::npos);  // مزاح تحت Player
    CHECK(s2.deleteObject(2).ok);                      // يحذف Player وابنه
    CHECK(s2.hierarchyText().find("Weapon") == std::string::npos);
    CHECK(!s2.deleteObject(99).ok);
    CHECK(!s2.addObject("", -1).ok);
    CHECK(!s2.addObject("x", 99).ok);
}

TEST(session_recovers_unsaved_work_after_crash) {
    TempDir d;
    auto path = (d.path / "p").string();
    {
        EngineSession s;
        CHECK(s.createProject(path, "Demo").ok);
        CHECK(s.addObject("Unsaved").ok);  // autosave فقط، بدون save()
        // محاكاة انهيار: نُبقي القفل بتحرير الجلسة دون إغلاق نظيف
        std::filesystem::path lock = d.path / "p/Library/session.lock";
        s.closeProject();
        std::ofstream(lock) << "999999999";
    }
    EngineSession s2;
    CHECK(s2.openProject(path).ok);
    CHECK(s2.hierarchyText().find("Unsaved") != std::string::npos);
}
