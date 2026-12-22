#include <fstream>

#include "TestFramework.h"
#include "ZipWriter.h"
#include "hind/import/Zip.h"

using namespace hind;
namespace stdfs = std::filesystem;

static std::string slurp(const stdfs::path& p) { std::ifstream f(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); }

TEST(zip_extracts_stored_and_deflate) {
    TempDir d; TestZip z;
    z.add("Assets/a.txt", "hello");
    z.add("Assets/sub/b.txt", std::string(5000, 'x'), true);
    z.save(d.path / "t.zip");
    ZipArchive a; CHECK(a.open(d.path / "t.zip").ok);
    ExtractReport rep; CHECK(a.extractAll(d.path / "out", rep).ok);
    CHECK_EQ(rep.files, 2u);
    CHECK_EQ(slurp(d.path / "out/Assets/a.txt"), std::string("hello"));
    CHECK_EQ(slurp(d.path / "out/Assets/sub/b.txt"), std::string(5000, 'x'));
}
TEST(zip_rejects_dotdot_traversal) {
    TempDir d; TestZip z; z.add("ok.txt", "1"); z.add("../evil.txt", "x"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(!a.open(d.path / "t.zip").ok);
    CHECK(!stdfs::exists(d.path / "evil.txt"));
}
TEST(zip_rejects_nested_traversal) {
    TempDir d; TestZip z; z.add("a/../../evil.txt", "x"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(!a.open(d.path / "t.zip").ok);
}
TEST(zip_rejects_absolute_path) {
    TempDir d; TestZip z; z.add("/etc/evil.txt", "x"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(!a.open(d.path / "t.zip").ok);
}
TEST(zip_rejects_backslash_traversal) {
    TempDir d; TestZip z; z.add("..\\evil.txt", "x"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(!a.open(d.path / "t.zip").ok);
}
TEST(zip_rejects_drive_letter) {
    TempDir d; TestZip z; z.add("C:/evil.txt", "x"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(!a.open(d.path / "t.zip").ok);
}
TEST(zip_rejects_nul_in_name) {
    TempDir d; TestZip z; z.add(std::string("a\0b.txt", 7), "x"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(!a.open(d.path / "t.zip").ok);
}
TEST(zip_rejects_duplicate_names) {
    TempDir d; TestZip z; z.add("a.txt", "1"); z.add("a.txt", "2"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(!a.open(d.path / "t.zip").ok);
}
TEST(zip_rejects_file_dir_conflict) {
    TempDir d; TestZip z; z.add("a", "file"); z.add("a/b.txt", "x"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(!a.open(d.path / "t.zip").ok);
}
TEST(zip_rejects_zip_bomb_ratio) {
    TempDir d; TestZip z; z.add("bomb.bin", std::string(8 << 20, '\0'), true); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(!a.open(d.path / "t.zip").ok);
}
TEST(zip_respects_total_size_limit) {
    TempDir d; TestZip z; z.add("a.bin", std::string(2000, 'a')); z.add("b.bin", std::string(2000, 'b')); z.save(d.path / "t.zip");
    ZipLimits l; l.maxTotalBytes = 3000;
    ZipArchive a; CHECK(!a.open(d.path / "t.zip", l).ok);
}
TEST(zip_respects_entry_count_limit) {
    TempDir d; TestZip z; for (int i = 0; i < 5; ++i) z.add("f" + std::to_string(i), "x"); z.save(d.path / "t.zip");
    ZipLimits l; l.maxEntries = 3;
    ZipArchive a; CHECK(!a.open(d.path / "t.zip", l).ok);
}
TEST(zip_detects_crc_mismatch_and_leaves_no_file) {
    TempDir d; TestZip z; z.add("a.txt", "hello"); z.entries[0].crcOverride = 12345; z.save(d.path / "t.zip");
    ZipArchive a; CHECK(a.open(d.path / "t.zip").ok);
    ExtractReport rep; CHECK(!a.extractAll(d.path / "out", rep).ok);
    CHECK(!stdfs::exists(d.path / "out/a.txt"));
}
TEST(zip_detects_lying_declared_size) {
    TempDir d; TestZip z; z.add("a.txt", std::string(100, 'q'), true); z.entries[0].declaredSize = 10; z.save(d.path / "t.zip");
    ZipArchive a;
    Result o = a.open(d.path / "t.zip");
    if (o.ok) { ExtractReport rep; CHECK(!a.extractAll(d.path / "out", rep).ok); }
    CHECK(!stdfs::exists(d.path / "out/a.txt"));
}
TEST(zip_truncated_archive_fails) {
    TempDir d; TestZip z; z.add("a.txt", "hello world"); std::string b = z.bytes();
    std::ofstream(d.path / "t.zip", std::ios::binary) << b.substr(0, b.size() / 2);
    ZipArchive a; CHECK(!a.open(d.path / "t.zip").ok);
}
TEST(zip_garbage_and_empty_files_fail) {
    TempDir d; std::ofstream(d.path / "g.zip") << "this is not a zip file at all"; std::ofstream(d.path / "e.zip").flush();
    ZipArchive a, b; CHECK(!a.open(d.path / "g.zip").ok); CHECK(!b.open(d.path / "e.zip").ok);
}
TEST(zip_symlink_entry_is_skipped_not_extracted) {
    TempDir d; TestZip z; z.add("link", "/etc/passwd"); z.entries[0].externalAttr = (0120777u << 16); z.add("ok.txt", "1"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(a.open(d.path / "t.zip").ok);
    ExtractReport rep; CHECK(a.extractAll(d.path / "out", rep).ok);
    CHECK(!stdfs::exists(d.path / "out/link")); CHECK(stdfs::exists(d.path / "out/ok.txt"));
    bool flagged = false; for (auto& e : a.entries()) if (e.name == "link") flagged = !e.extractable && !e.skipReason.empty();
    CHECK(flagged);
}
TEST(zip_encrypted_entry_is_skipped) {
    TempDir d; TestZip z; z.add("s.txt", "secret"); z.entries[0].flags = 1; z.add("ok.txt", "1"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(a.open(d.path / "t.zip").ok);
    ExtractReport rep; CHECK(a.extractAll(d.path / "out", rep).ok);
    CHECK(!stdfs::exists(d.path / "out/s.txt")); CHECK(stdfs::exists(d.path / "out/ok.txt"));
}
TEST(zip_ignores_macosx_and_dsstore) {
    TempDir d; TestZip z; z.add("__MACOSX/._a", "x"); z.add("Assets/.DS_Store", "x"); z.add("Assets/a.txt", "1"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(a.open(d.path / "t.zip").ok);
    ExtractReport rep; CHECK(a.extractAll(d.path / "out", rep).ok);
    CHECK_EQ(rep.files, 1u); CHECK(a.ignored().size() == 2u);
}
TEST(zip_extract_filter_selects_subset) {
    TempDir d; TestZip z; z.add("a.txt", "1"); z.add("b.txt", "2"); z.save(d.path / "t.zip");
    ZipArchive a; CHECK(a.open(d.path / "t.zip").ok);
    ExtractReport rep; CHECK(a.extractAll(d.path / "out", rep, [](const ZipEntry& e) { return e.name == "b.txt"; }).ok);
    CHECK(!stdfs::exists(d.path / "out/a.txt")); CHECK(stdfs::exists(d.path / "out/b.txt"));
}
