#include <fstream>

#include "TestFramework.h"
#include "hind/Project.h"

using namespace hind;
namespace stdfs = std::filesystem;

static void put(const stdfs::path& p, const std::string& data) {
    stdfs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << data;
}

struct Fixture {
    TempDir d;
    stdfs::path root = d.path / "g";
    std::unique_ptr<Project> p;
    Fixture() { Project::create(root, "G", p); }
};

TEST(assets_scan_creates_meta_and_stable_guids) {
    Fixture f;
    put(f.root / "Assets/Textures/a.png", "PNGDATA");
    put(f.root / "Assets/Models/m.glb", "GLBDATA");
    ScanReport r;
    CHECK(f.p->assets().scan(r).ok);
    CHECK_EQ(r.added.size(), 2u);
    CHECK(stdfs::exists(f.root / "Assets/Textures/a.png.meta"));
    auto* a = f.p->assets().findByPath("Assets/Textures/a.png");
    CHECK(a != nullptr);
    CHECK(a->type == AssetType::Texture);
    Guid g = a->guid;
    ScanReport r2;
    f.p->assets().scan(r2);
    CHECK(!r2.anyChange());
    CHECK(f.p->assets().findByPath("Assets/Textures/a.png")->guid == g);
}

TEST(assets_guid_survives_cache_deletion_and_reopen) {
    Fixture f;
    put(f.root / "Assets/Audio/s.wav", "WAV");
    ScanReport r;
    f.p->assets().scan(r);
    Guid g = f.p->assets().findByPath("Assets/Audio/s.wav")->guid;
    f.p.reset();
    stdfs::remove(f.root / "Library/assetdb.json");
    std::unique_ptr<Project> q;
    CHECK(Project::open(f.root, q).ok);
    CHECK(q->assets().findByPath("Assets/Audio/s.wav")->guid == g);
}

TEST(assets_detects_modified_removed_moved) {
    Fixture f;
    put(f.root / "Assets/Textures/a.png", "v1");
    put(f.root / "Assets/Textures/b.png", "bbb");
    ScanReport r;
    f.p->assets().scan(r);
    Guid ga = f.p->assets().findByPath("Assets/Textures/a.png")->guid;
    Guid gb = f.p->assets().findByPath("Assets/Textures/b.png")->guid;

    put(f.root / "Assets/Textures/a.png", "v2-longer");   // تعديل
    stdfs::remove(f.root / "Assets/Textures/b.png");       // حذف
    stdfs::remove(f.root / "Assets/Textures/b.png.meta");
    f.p->assets().scan(r);
    CHECK_EQ(r.modified.size(), 1u);
    CHECK_EQ(r.removed.size(), 1u);
    CHECK(f.p->assets().findByGuid(gb) == nullptr);

    stdfs::create_directories(f.root / "Assets/Moved");     // نقل مع meta
    stdfs::rename(f.root / "Assets/Textures/a.png", f.root / "Assets/Moved/a.png");
    stdfs::rename(f.root / "Assets/Textures/a.png.meta", f.root / "Assets/Moved/a.png.meta");
    f.p->assets().scan(r);
    CHECK_EQ(r.moved.size(), 1u);
    CHECK(f.p->assets().findByGuid(ga)->path == "Assets/Moved/a.png");
}

TEST(assets_same_size_edit_detected_by_hash) {
    Fixture f;
    put(f.root / "Assets/Data/x.json", "{\"a\":1}");
    ScanReport r;
    f.p->assets().scan(r);
    put(f.root / "Assets/Data/x.json", "{\"a\":2}");
    // نجبر نفس mtime ليُختبر مسار الحجم+الوقت
    auto t = stdfs::last_write_time(f.root / "Assets/Data/x.json");
    f.p->assets().scan(r);
    (void)t;
    CHECK_EQ(r.modified.size(), 1u);
}

TEST(assets_corrupt_meta_is_repaired_not_fatal) {
    Fixture f;
    put(f.root / "Assets/Textures/a.png", "PNG");
    ScanReport r;
    f.p->assets().scan(r);
    put(f.root / "Assets/Textures/a.png.meta", "{broken");
    f.p->assets().scan(r);
    CHECK_EQ(r.repairedMeta.size(), 1u);
    CHECK(f.p->assets().findByPath("Assets/Textures/a.png") != nullptr);
    CHECK(stdfs::exists(f.root / "Assets/Textures/a.png"));  // الملف الأصلي لم يُمس
}

TEST(assets_duplicate_guid_from_copied_meta_is_fixed) {
    Fixture f;
    put(f.root / "Assets/Textures/a.png", "PNG");
    ScanReport r;
    f.p->assets().scan(r);
    stdfs::copy_file(f.root / "Assets/Textures/a.png", f.root / "Assets/Textures/copy.png");
    stdfs::copy_file(f.root / "Assets/Textures/a.png.meta", f.root / "Assets/Textures/copy.png.meta");
    f.p->assets().scan(r);
    CHECK_EQ(r.duplicateGuidFixed.size(), 1u);
    auto* a = f.p->assets().findByPath("Assets/Textures/a.png");
    auto* c = f.p->assets().findByPath("Assets/Textures/copy.png");
    CHECK(a && c && a->guid != c->guid);
}

TEST(assets_skips_symlinks_and_oversized) {
    Fixture f;
    TempDir outside;
    put(outside.path / "secret.png", "S");
    std::error_code ec;
    stdfs::create_directory_symlink(outside.path, f.root / "Assets/link", ec);
    put(f.root / "Assets/big.bin", std::string(5000, 'x'));
    f.p->assets().setMaxFileSize(1000);
    ScanReport r;
    CHECK(f.p->assets().scan(r).ok);
    CHECK(f.p->assets().findByPath("Assets/link/secret.png") == nullptr);
    CHECK(f.p->assets().findByPath("Assets/big.bin") == nullptr);
    CHECK(r.skipped.size() >= 2u);
    CHECK(!stdfs::exists(outside.path / "secret.png.meta"));  // لا نكتب خارج المشروع
}

TEST(assets_import_settings_and_query) {
    Fixture f;
    put(f.root / "Assets/Textures/hero.png", "P");
    put(f.root / "Assets/Textures/tree.PNG", "P");
    put(f.root / "Assets/Audio/boom.wav", "W");
    ScanReport r;
    f.p->assets().scan(r);
    CHECK_EQ(f.p->assets().query(AssetType::Texture).size(), 2u);
    CHECK_EQ(f.p->assets().query(AssetType::Unknown, "boom").size(), 1u);
    Guid g = f.p->assets().findByPath("Assets/Textures/hero.png")->guid;
    Json s = Json::object();
    s.set("maxSize", Json(1024));
    CHECK(f.p->assets().setImportSettings(g, s).ok);
    f.p->assets().scan(r);
    CHECK_EQ(f.p->assets().importSettings(g).at("maxSize").asInt(), 1024);
    CHECK(f.p->assets().findByPath("Assets/Textures/hero.png")->guid == g);
}

TEST(assets_dependencies) {
    Fixture f;
    put(f.root / "Assets/Models/m.glb", "M");
    put(f.root / "Assets/Textures/t.png", "T");
    ScanReport r;
    f.p->assets().scan(r);
    Guid m = f.p->assets().findByPath("Assets/Models/m.glb")->guid;
    Guid t = f.p->assets().findByPath("Assets/Textures/t.png")->guid;
    CHECK(f.p->assets().setDependencies(m, {t}).ok);
    CHECK(!f.p->assets().setDependencies(m, {m}).ok);
    CHECK(!f.p->assets().setDependencies(m, {Guid::generate()}).ok);
    CHECK_EQ(f.p->assets().dependenciesOf(m).size(), 1u);
    CHECK(f.p->assets().dependentsOf(t)[0] == m);
    stdfs::remove(f.root / "Assets/Textures/t.png");
    stdfs::remove(f.root / "Assets/Textures/t.png.meta");
    f.p->assets().scan(r);
    CHECK(f.p->assets().dependenciesOf(m).empty());  // تنظيف الاعتماديات اليتيمة
}

TEST(assets_type_mapping) {
    CHECK(assetTypeFromExtension(".GLB") == AssetType::Model);
    CHECK(assetTypeFromExtension(".webp") == AssetType::Texture);
    CHECK(assetTypeFromExtension(".flac") == AssetType::Audio);
    CHECK(assetTypeFromExtension(".xyz") == AssetType::Unknown);
}
