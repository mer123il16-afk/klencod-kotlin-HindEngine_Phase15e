#include <fstream>

#include "TarWriter.h"
#include "TestFramework.h"
#include "hind/import/UnityPackage.h"

using namespace hind;
namespace stdfs = std::filesystem;

static std::string slurp(const stdfs::path& p) { std::ifstream f(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); }
static const char* G1 = "0123456789abcdef0123456789abcdef";
static const char* G2 = "fedcba9876543210fedcba9876543210";
static const char* G3 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

TEST(upkg_extracts_assets_and_metas) {
    TempDir d; TestTar t; t.unityAsset(G1, "Assets/Models/a.obj", "v 0 0 0\n"); t.unityAsset(G2, "Assets/Tex/b.png", "PNGDATA");
    t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; Result r = extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info);
    CHECK(r.ok); CHECK_EQ(info.assets, 2);
    CHECK_EQ(slurp(d.path / "out/Assets/Models/a.obj"), std::string("v 0 0 0\n"));
    CHECK_EQ(slurp(d.path / "out/Assets/Tex/b.png"), std::string("PNGDATA"));
    CHECK(slurp(d.path / "out/Assets/Models/a.obj.meta").find(G1) != std::string::npos);
}
TEST(upkg_pathname_may_come_before_asset) {
    TempDir d; TestTar t; t.unityAsset(G1, "Assets/a.txt", "hi", true); t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; CHECK(extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info).ok);
    CHECK_EQ(slurp(d.path / "out/Assets/a.txt"), std::string("hi"));
}
TEST(upkg_pathname_with_trailing_newline_and_extra_lines) {
    TempDir d; TestTar t; t.add(std::string(G1) + "/asset", "x"); t.add(std::string(G1) + "/pathname", "Assets/n.txt\n00\n");
    t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; CHECK(extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info).ok);
    CHECK(stdfs::exists(d.path / "out/Assets/n.txt"));
}
TEST(upkg_traversal_pathname_skipped_and_nothing_escapes) {
    TempDir d; TestTar t; t.unityAsset(G1, "Assets/ok.txt", "ok"); t.unityAsset(G2, "Assets/../../evil.txt", "evil");
    t.unityAsset(G3, "/etc/evil2.txt", "evil"); t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; CHECK(extractUnityPackage(d.path / "p.unitypackage", d.path / "sub/out", info).ok);
    CHECK_EQ(info.assets, 1); CHECK(info.skipped >= 2);
    CHECK(!stdfs::exists(d.path / "evil.txt")); CHECK(!stdfs::exists(d.path / "sub/evil.txt")); CHECK(!stdfs::exists("/etc/evil2.txt.hind"));
}
TEST(upkg_pathname_outside_assets_skipped) {
    TempDir d; TestTar t; t.unityAsset(G1, "Packages/x/y.txt", "p"); t.unityAsset(G2, "Assets/y.txt", "a"); t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; CHECK(extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info).ok);
    CHECK_EQ(info.assets, 1); CHECK(!stdfs::exists(d.path / "out/Packages"));
}
TEST(upkg_unknown_or_malicious_tar_names_ignored) {
    TempDir d; TestTar t; t.add("../../evil/asset", "x"); t.add("notaguid/asset", "x"); t.add(std::string(G1) + "/../asset", "x");
    t.unityAsset(G2, "Assets/ok.txt", "ok"); t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; CHECK(extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info).ok); CHECK_EQ(info.assets, 1);
}
TEST(upkg_symlink_entries_ignored) {
    TempDir d; TestTar t; t.add(std::string(G1) + "/asset", "/etc/passwd", '2'); t.add(std::string(G1) + "/pathname", "Assets/link.txt");
    t.unityAsset(G2, "Assets/ok.txt", "ok"); t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; CHECK(extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info).ok);
    CHECK(!stdfs::exists(d.path / "out/Assets/link.txt"));
}
TEST(upkg_duplicate_pathnames_second_skipped) {
    TempDir d; TestTar t; t.unityAsset(G1, "Assets/a.txt", "first"); t.unityAsset(G2, "Assets/a.txt", "second"); t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; CHECK(extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info).ok);
    CHECK_EQ(slurp(d.path / "out/Assets/a.txt"), std::string("first")); CHECK(!info.warnings.empty());
}
TEST(upkg_folder_entries_create_directories) {
    TempDir d; TestTar t; t.add(std::string(G1) + "/pathname", "Assets/Empty"); t.add(std::string(G1) + "/asset.meta", "fileFormatVersion: 2\nfolderAsset: yes\n");
    t.unityAsset(G2, "Assets/Empty/x.txt", "x"); t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; CHECK(extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info).ok);
    CHECK(stdfs::is_directory(d.path / "out/Assets/Empty")); CHECK_EQ(info.folders, 1);
}
TEST(upkg_total_size_limit_enforced_and_nothing_left) {
    TempDir d; TestTar t; t.unityAsset(G1, "Assets/a.bin", std::string(3000, 'a')); t.save(d.path / "p.unitypackage");
    TarLimits l; l.maxTotalBytes = 1000; UnityPackageInfo info;
    CHECK(!extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info, l).ok); CHECK(!stdfs::exists(d.path / "out/Assets"));
}
TEST(upkg_file_size_limit_enforced) {
    TempDir d; TestTar t; t.unityAsset(G1, "Assets/a.bin", std::string(3000, 'a')); t.save(d.path / "p.unitypackage");
    TarLimits l; l.maxFileBytes = 1000; UnityPackageInfo info;
    CHECK(!extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info, l).ok);
}
TEST(upkg_gzip_bomb_ratio_rejected) {
    TempDir d; TestTar t; t.unityAsset(G1, "Assets/z.bin", std::string(40 << 20, '\0')); t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; CHECK(!extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info).ok); CHECK(!stdfs::exists(d.path / "out/Assets"));
}
TEST(upkg_garbage_not_gzip_fails) {
    TempDir d; std::ofstream(d.path / "p.unitypackage") << "this is definitely not gzip data";
    UnityPackageInfo info; CHECK(!extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info).ok);
}
TEST(upkg_truncated_gzip_fails_and_leaves_nothing) {
    TempDir d; TestTar t; t.unityAsset(G1, "Assets/a.bin", std::string(50000, 'q') ); std::string b = t.bytes();
    std::ofstream(d.path / "p.unitypackage", std::ios::binary) << b.substr(0, b.size() / 2);
    UnityPackageInfo info; CHECK(!extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info).ok); CHECK(!stdfs::exists(d.path / "out/Assets"));
}
TEST(upkg_lying_tar_size_fails) {
    TempDir d; TestTar t; t.unityAsset(G1, "Assets/a.txt", "abc"); t.entries[0].declaredSize = 100000000; t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; CHECK(!extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info).ok);
}
TEST(upkg_empty_package_fails_clearly) {
    TempDir d; TestTar t; t.save(d.path / "p.unitypackage");
    UnityPackageInfo info; Result r = extractUnityPackage(d.path / "p.unitypackage", d.path / "out", info); CHECK(!r.ok); CHECK(!r.error.empty());
}
