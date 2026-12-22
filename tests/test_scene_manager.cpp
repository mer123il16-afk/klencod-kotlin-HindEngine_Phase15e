#include <fstream>
#include "TestFramework.h"
#include "hind/Component.h"
#include "hind/Project.h"
#include "hind/SceneManager.h"

using namespace hind;

struct SmFx {
    TempDir d; std::unique_ptr<Project> p;
    SmFx() { registerBuiltinComponents(); Project::create(d.path / "g", "G", p); }
    void makeScene(const std::string& rel, int n) {
        Scene s(rel);
        for (int i = 0; i < n; ++i) s.createObject("O" + std::to_string(i));
        CHECK(p->saveScene(s, rel).ok);
    }
};

TEST(scenemgr_load_single_sets_active) {
    SmFx f; SceneManager m(*f.p);
    CHECK(m.load(f.p->info().defaultScene, false).ok);
    CHECK_EQ(m.count(), 1u); CHECK(m.active() != nullptr);
    CHECK(m.active()->findByName("Main Camera") != nullptr);
    CHECK_EQ(m.activePath(), f.p->info().defaultScene);
}
TEST(scenemgr_additive_keeps_both_and_active_unchanged) {
    SmFx f; f.makeScene("Assets/Scenes/B.hscene", 3); SceneManager m(*f.p);
    CHECK(m.load(f.p->info().defaultScene, false).ok); CHECK(m.load("Assets/Scenes/B.hscene", true).ok);
    CHECK_EQ(m.count(), 2u); CHECK_EQ(m.activePath(), f.p->info().defaultScene);
    CHECK(m.get("Assets/Scenes/B.hscene") != nullptr); CHECK_EQ(m.get("Assets/Scenes/B.hscene")->objectCount(), 3u);
    CHECK_EQ(m.totalObjects(), m.get(f.p->info().defaultScene)->objectCount() + 3);
}
TEST(scenemgr_non_additive_replaces_all) {
    SmFx f; f.makeScene("Assets/Scenes/B.hscene", 3); SceneManager m(*f.p);
    m.load(f.p->info().defaultScene, false); m.load("Assets/Scenes/B.hscene", true);
    CHECK(m.load("Assets/Scenes/B.hscene", false).ok);
    CHECK_EQ(m.count(), 1u); CHECK_EQ(m.activePath(), std::string("Assets/Scenes/B.hscene"));
    CHECK(m.get(f.p->info().defaultScene) == nullptr);
}
TEST(scenemgr_failed_load_keeps_existing_state) {
    SmFx f; SceneManager m(*f.p); m.load(f.p->info().defaultScene, false);
    CHECK(!m.load("Assets/Scenes/Missing.hscene", false).ok);
    CHECK(!m.load("../evil.hscene", false).ok);
    CHECK_EQ(m.count(), 1u); CHECK(m.active() != nullptr);
    { std::ofstream o(f.d.path / "g/Assets/Scenes/Bad.hscene"); o << "{oops"; }
    CHECK(!m.load("Assets/Scenes/Bad.hscene", false).ok); CHECK_EQ(m.count(), 1u);
    CHECK(m.active()->findByName("Main Camera") != nullptr);
}
TEST(scenemgr_additive_duplicate_rejected) {
    SmFx f; SceneManager m(*f.p); m.load(f.p->info().defaultScene, false);
    Result r = m.load(f.p->info().defaultScene, true); CHECK(!r.ok); CHECK(!r.error.empty()); CHECK_EQ(m.count(), 1u);
}
TEST(scenemgr_unload_promotes_next_active) {
    SmFx f; f.makeScene("Assets/Scenes/B.hscene", 1); SceneManager m(*f.p);
    m.load(f.p->info().defaultScene, false); m.load("Assets/Scenes/B.hscene", true);
    CHECK(m.unload(f.p->info().defaultScene).ok);
    CHECK_EQ(m.count(), 1u); CHECK_EQ(m.activePath(), std::string("Assets/Scenes/B.hscene"));
    CHECK(m.unload("Assets/Scenes/B.hscene").ok); CHECK_EQ(m.count(), 0u); CHECK(m.active() == nullptr); CHECK(m.activePath().empty());
    CHECK(!m.unload("Assets/Scenes/B.hscene").ok);
}
TEST(scenemgr_set_active) {
    SmFx f; f.makeScene("Assets/Scenes/B.hscene", 1); SceneManager m(*f.p);
    m.load(f.p->info().defaultScene, false); m.load("Assets/Scenes/B.hscene", true);
    CHECK(m.setActive("Assets/Scenes/B.hscene").ok); CHECK_EQ(m.activePath(), std::string("Assets/Scenes/B.hscene"));
    CHECK(!m.setActive("Assets/Scenes/Nope.hscene").ok); CHECK_EQ(m.activePath(), std::string("Assets/Scenes/B.hscene"));
}
TEST(scenemgr_scene_pointers_stay_valid_when_others_unload) {
    SmFx f; f.makeScene("Assets/Scenes/B.hscene", 2); SceneManager m(*f.p);
    m.load(f.p->info().defaultScene, false); m.load("Assets/Scenes/B.hscene", true);
    Scene* b = m.get("Assets/Scenes/B.hscene"); m.unload(f.p->info().defaultScene);
    CHECK(b == m.get("Assets/Scenes/B.hscene")); CHECK_EQ(b->objectCount(), 2u);
}
TEST(scenemgr_all_scenes_in_order_for_rendering) {
    SmFx f; f.makeScene("Assets/Scenes/B.hscene", 1); SceneManager m(*f.p);
    m.load(f.p->info().defaultScene, false); m.load("Assets/Scenes/B.hscene", true);
    auto v = m.all(); CHECK_EQ(v.size(), 2u); CHECK(v[0] == m.get(f.p->info().defaultScene)); CHECK(v[1] == m.get("Assets/Scenes/B.hscene"));
}
