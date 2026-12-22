#include <fstream>
#include "TestFramework.h"
#include "hind/Component.h"
#include "hind/Ship.h"

using namespace hind;
namespace fsys = std::filesystem;

namespace {
std::vector<uint8_t> B(const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); }
std::string slurp(const fsys::path& p) { std::ifstream i(p, std::ios::binary); return std::string((std::istreambuf_iterator<char>(i)), {}); }
}

TEST(pack_roundtrip_and_empty) {
    std::vector<PackEntry> in = {{"Assets/a.txt", B("hello")}, {"Assets/sub/b.bin", B(std::string("\0\1\2", 3))}, {"empty.dat", {}}};
    std::vector<uint8_t> bytes; CHECK(packBuild(in, bytes).ok);
    std::vector<PackEntry> out; CHECK(packParse(bytes, out).ok); CHECK_EQ(out.size(), 3u);
    CHECK(out[0].path == "Assets/a.txt" && out[0].data == B("hello")); CHECK(out[2].data.empty());
    std::vector<uint8_t> e; CHECK(packBuild({}, e).ok); std::vector<PackEntry> o2; CHECK(packParse(e, o2).ok); CHECK(o2.empty());
}
TEST(pack_detects_corruption_truncation_and_garbage) {
    std::vector<uint8_t> bytes; packBuild({{"a.txt", B("hello world")}}, bytes);
    std::vector<PackEntry> out;
    auto c = bytes; c[c.size() - 3] ^= 0x55; CHECK(!packParse(c, out).ok);                 // CRC
    auto t = bytes; t.resize(t.size() - 4); CHECK(!packParse(t, out).ok);                  // مبتور
    auto m = bytes; m[0] = 'X'; CHECK(!packParse(m, out).ok);                              // magic
    CHECK(!packParse({}, out).ok); CHECK(!packParse(B("HPAK"), out).ok);
    auto cnt = bytes; cnt[8] = 0xFF; cnt[9] = 0xFF; cnt[10] = 0xFF; cnt[11] = 0x7F; CHECK(!packParse(cnt, out).ok);   // عدد مبالغ فيه
}
TEST(pack_rejects_unsafe_and_duplicate_paths) {
    std::vector<uint8_t> o;
    CHECK(!packBuild({{"../x", B("a")}}, o).ok); CHECK(!packBuild({{"/abs", B("a")}}, o).ok); CHECK(!packBuild({{"a\\b", B("a")}}, o).ok);
    CHECK(!packBuild({{"a.txt", B("1")}, {"a.txt", B("2")}}, o).ok); CHECK(!packBuild({{"", B("1")}}, o).ok);
    std::vector<uint8_t> ok; packBuild({{"ab/c.t", B("zz")}}, ok);                           // نعدّل الاسم داخل الأرشيف إلى مسار خبيث بنفس الطول
    std::string s(ok.begin(), ok.end()); size_t p = s.find("ab/c.t"); CHECK(p != std::string::npos);
    s.replace(p, 6, "../c.t"); std::vector<uint8_t> evil(s.begin(), s.end()); std::vector<PackEntry> out; CHECK(!packParse(evil, out).ok);
}
TEST(pack_directory_unpack_roundtrip_and_never_overwrites) {
    TempDir d; fsys::create_directories(d.path / "src/Assets/x"); { std::ofstream(d.path / "src/Assets/x/f.txt") << "data1"; std::ofstream(d.path / "src/top.txt") << "t"; }
    { std::ofstream(d.path / "src/Assets/x/f.txt.bak") << "skip"; }
    CHECK(packDirectory(d.path / "src", d.path / "g.hindpack").ok);
    CHECK(unpackTo(d.path / "g.hindpack", d.path / "dst").ok);
    CHECK(slurp(d.path / "dst/Assets/x/f.txt") == "data1"); CHECK(slurp(d.path / "dst/top.txt") == "t"); CHECK(!fsys::exists(d.path / "dst/Assets/x/f.txt.bak"));
    CHECK(!unpackTo(d.path / "g.hindpack", d.path / "dst").ok);   // الملفات موجودة: لا استبدال
    CHECK(!unpackTo(d.path / "missing.hindpack", d.path / "dst2").ok); CHECK(!packDirectory(d.path / "nope", d.path / "z").ok);
}
TEST(templates_create_openable_projects) {
    registerBuiltinComponents(); auto ids = projectTemplateIds();
    CHECK(std::find(ids.begin(), ids.end(), "empty") != ids.end()); CHECK(std::find(ids.begin(), ids.end(), "basic3d") != ids.end()); CHECK(std::find(ids.begin(), ids.end(), "physics") != ids.end());
    for (const auto& id : ids) {
        TempDir d; std::unique_ptr<Project> p; CHECK(createFromTemplate(d.path / "p", "T", id, p).ok);
        Scene s; CHECK(p->loadScene(p->info().defaultScene, s).ok);
        if (id != "empty") CHECK(s.objectCount() >= 3u);
        p.reset(); std::unique_ptr<Project> q; CHECK(Project::open(d.path / "p", q).ok);
    }
    TempDir d; std::unique_ptr<Project> p; CHECK(createFromTemplate(d.path / "p", "T", "physics", p).ok);
    Scene s; p->loadScene(p->info().defaultScene, s); bool rb = false; for (auto* g : s.traverse()) if (g->getComponent<Rigidbody>()) rb = true; CHECK(rb);
    std::unique_ptr<Project> bad; CHECK(!createFromTemplate(d.path / "q", "T", "nonexistent", bad).ok); CHECK(!fsys::exists(d.path / "q"));
}
TEST(export_package_name_validation) {
    CHECK(validatePackageName("com.hind.mygame").ok); CHECK(validatePackageName("com.studio.game_2").ok);
    for (const char* bad : {"", "game", "1com.x", "com..x", "com.x.", "com.class.x", "com.my game", "com.x-y", ".com.x", "com.Ünï.x"}) CHECK(!validatePackageName(bad).ok);
    CHECK(!validatePackageName(std::string(300, 'a') + ".b").ok);
}
TEST(export_generates_pack_manifest_workflow_and_never_claims_apk) {
    registerBuiltinComponents(); TempDir d; std::unique_ptr<Project> p; CHECK(createFromTemplate(d.path / "p", "My Game", "basic3d", p).ok);
    ExportOptions o; o.packageName = "com.hind.mygame"; o.appName = "My Game"; ExportReport rep;
    CHECK(exportGame(*p, d.path / "out", o, rep).ok);
    CHECK(fsys::exists(d.path / "out/game.hindpack")); CHECK(fsys::exists(d.path / "out/export.json")); CHECK(fsys::exists(d.path / "out/README_AR.txt")); CHECK(fsys::exists(d.path / "out/.github/workflows/build-apk.yml"));
    CHECK(!rep.apkBuilt); CHECK(!rep.notes.empty()); CHECK(rep.files >= 1u);
    Json j; CHECK(Json::parse(slurp(d.path / "out/export.json"), j)); CHECK_EQ(j.at("package").asString(), std::string("com.hind.mygame")); CHECK_EQ(j.at("apkBuilt").asBool(true), false);
    CHECK_EQ(j.at("startScene").asString(), p->info().defaultScene);
    std::vector<PackEntry> ents; { std::string raw = slurp(d.path / "out/game.hindpack"); CHECK(packParse(std::vector<uint8_t>(raw.begin(), raw.end()), ents).ok); }
    bool scene = false; for (auto& e : ents) if (e.path == p->info().defaultScene) scene = true; CHECK(scene);
    CHECK(!exportGame(*p, d.path / "out", o, rep).ok);           // لا استبدال لمجلد موجود
    ExportOptions bad = o; bad.packageName = "x"; CHECK(!exportGame(*p, d.path / "out2", bad, rep).ok); CHECK(!fsys::exists(d.path / "out2"));
}
TEST(export_refuses_missing_start_scene) {
    registerBuiltinComponents(); TempDir d; std::unique_ptr<Project> p; CHECK(createFromTemplate(d.path / "p", "G", "empty", p).ok);
    fsys::remove(d.path / "p" / p->info().defaultScene);
    ExportOptions o; o.packageName = "com.hind.g"; ExportReport r; CHECK(!exportGame(*p, d.path / "out", o, r).ok);
}
TEST(profiler_stats_window_and_bad_values) {
    Profiler pr(100); CHECK_EQ(pr.count(), 0u); CHECK_NEAR(pr.avgMs(), 0, 1e-9);
    for (int i = 1; i <= 100; ++i) pr.record(static_cast<float>(i));
    CHECK_NEAR(pr.avgMs(), 50.5, 1e-3); CHECK_NEAR(pr.maxMs(), 100, 1e-6); CHECK_NEAR(pr.p95Ms(), 95, 1.01); CHECK_NEAR(pr.fps(), 1000.0 / 50.5, 0.05);
    pr.record(NAN); pr.record(-5); pr.record(1e9f); CHECK_EQ(pr.count(), 100u); CHECK_NEAR(pr.maxMs(), 100, 1e-6);   // غير الصالح يُهمل
    for (int i = 0; i < 100; ++i) pr.record(2); CHECK_NEAR(pr.avgMs(), 2, 1e-6);                                     // نافذة متحركة
    pr.reset(); CHECK_EQ(pr.count(), 0u);
}
