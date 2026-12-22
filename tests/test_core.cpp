#include <fstream>

#include "TestFramework.h"
#include "hind/FileSystem.h"
#include "hind/Ids.h"
#include "hind/Json.h"
#include "hind/Math.h"

using namespace hind;

TEST(math_quat_rotate) {
    Quat q = Quat::fromAxisAngle({0, 1, 0}, 90 * kDeg2Rad);
    Vec3 v = q.rotate({0, 0, 1});
    CHECK_NEAR(v.x, 1, 1e-5); CHECK_NEAR(v.y, 0, 1e-5); CHECK_NEAR(v.z, 0, 1e-5);
}

TEST(math_trs_and_inverse) {
    Quat q = Quat::fromEulerDeg({30, 45, 60});
    Mat4 m = Mat4::trs({1, 2, 3}, q, {2, 3, 4});
    Mat4 inv;
    CHECK(m.inverse(inv));
    Vec3 p = inv.transformPoint(m.transformPoint({5, -6, 7}));
    CHECK_NEAR(p.x, 5, 1e-4); CHECK_NEAR(p.y, -6, 1e-4); CHECK_NEAR(p.z, 7, 1e-4);
    Mat4 singular = Mat4::trs({0, 0, 0}, Quat(), {0, 1, 1});
    Mat4 dummy;
    CHECK(!singular.inverse(dummy));
}

TEST(math_decompose_roundtrip) {
    Quat q = Quat::fromEulerDeg({20, -70, 15});
    Mat4 m = Mat4::trs({4, 5, 6}, q, {1.5f, 2, 0.5f});
    Vec3 p, s; Quat r;
    m.decompose(p, r, s);
    CHECK_NEAR(p.x, 4, 1e-5); CHECK_NEAR(s.x, 1.5, 1e-5); CHECK_NEAR(s.z, 0.5, 1e-5);
    Vec3 a = q.rotate({1, 2, 3}), b = r.rotate({1, 2, 3});
    CHECK_NEAR(a.x, b.x, 1e-4); CHECK_NEAR(a.y, b.y, 1e-4); CHECK_NEAR(a.z, b.z, 1e-4);
}

TEST(guid_roundtrip_and_uniqueness) {
    Guid a = Guid::generate(), b = Guid::generate(), c;
    CHECK(a != b);
    CHECK_EQ(a.toString().size(), 32u);
    CHECK(Guid::parse(a.toString(), c));
    CHECK(a == c);
    CHECK(!Guid::parse("xyz", c));
    CHECK(!Guid::parse(std::string(32, 'g'), c));
}

TEST(json_roundtrip) {
    Json j;
    std::string err;
    CHECK(Json::parse(R"({"a":[1,2.5,-3e2,true,false,null],"s":"h\u00e9llo \u0627\n","o":{}})", j, &err));
    CHECK_EQ(j.at("a").size(), 6u);
    CHECK_NEAR(j.at("a")[2].asNumber(), -300, 1e-9);
    CHECK_EQ(j.at("s").asString(), std::string("h\xC3\xA9llo \xD8\xA7\n"));
    Json k;
    CHECK(Json::parse(j.dump(2), k, &err));
    CHECK_EQ(j.dump(), k.dump());
}

TEST(json_float_is_short) {
    Json j = Json(0.1f);
    CHECK_EQ(j.dump(), std::string("0.1"));
    CHECK_EQ(Json(3).dump(), std::string("3"));
}

TEST(json_rejects_malformed) {
    Json j;
    for (const char* bad : {"", "{", "[1,]", "{\"a\":1,}", "{'a':1}", "[1] x", "01", "1.", "\"abc", "\"\\ud800\"", "nul",
                            "[\"a\tb\"]", "{\"a\" 1}", "1e999"}) {
        std::string err;
        CHECK(!Json::parse(bad, j, &err));
        CHECK(!err.empty());
    }
}

TEST(json_depth_limit) {
    std::string deep(1000, '[');
    deep += std::string(1000, ']');
    Json j;
    CHECK(!Json::parse(deep, j));
    std::string ok(30, '[');
    ok += std::string(30, ']');
    CHECK(Json::parse(ok, j));
}

TEST(path_safety) {
    CHECK(fs::isSafeRelativePath("Assets/a/b.png"));
    CHECK(!fs::isSafeRelativePath("../x"));
    CHECK(!fs::isSafeRelativePath("a/../../x"));
    CHECK(!fs::isSafeRelativePath("/etc/passwd"));
    CHECK(!fs::isSafeRelativePath("C:/x"));
    CHECK(!fs::isSafeRelativePath("a\\b"));
    CHECK(!fs::isSafeRelativePath(""));
    CHECK(!fs::isSafeRelativePath("a//b"));
    CHECK(!fs::isSafeRelativePath(std::string("a\0b", 3)));
}

TEST(resolve_inside_blocks_symlink_escape) {
    TempDir root, outside;
    std::filesystem::create_directories(root.path / "Assets");
    std::error_code ec;
    std::filesystem::create_directory_symlink(outside.path, root.path / "Assets" / "evil", ec);
    CHECK(!ec);
    CHECK(fs::resolveInside(root.path, "Assets/ok.txt").has_value());
    CHECK(!fs::resolveInside(root.path, "Assets/evil/x.txt").has_value());
}

TEST(atomic_write_and_backup) {
    TempDir d;
    auto p = d.path / "sub" / "f.txt";
    std::string err, out;
    CHECK(fs::writeFileAtomic(p, "one", &err, true));
    CHECK(fs::writeFileAtomic(p, "two", &err, true));
    CHECK(fs::readFile(p, out)); CHECK_EQ(out, std::string("two"));
    auto bak = p; bak += ".bak";
    CHECK(fs::readFile(bak, out)); CHECK_EQ(out, std::string("one"));
    auto tmp = p; tmp += ".tmp";
    CHECK(!std::filesystem::exists(tmp));
}

TEST(read_file_size_limit) {
    TempDir d;
    fs::writeFileAtomic(d.path / "big", std::string(1000, 'x'));
    std::string out, err;
    CHECK(!fs::readFile(d.path / "big", out, &err, 100));
    CHECK(!err.empty());
}

TEST(hash_detects_change) {
    TempDir d;
    fs::writeFileAtomic(d.path / "a", "hello");
    uint64_t h1, h2;
    CHECK(fs::hashFile(d.path / "a", h1));
    fs::writeFileAtomic(d.path / "a", "hellp");
    CHECK(fs::hashFile(d.path / "a", h2));
    CHECK(h1 != h2);
}
