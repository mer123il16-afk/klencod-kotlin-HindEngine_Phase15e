#include "TestFramework.h"
#include "hind/import/UnityYaml.h"

using namespace hind;

static const char* kHeader = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";
static std::vector<UnityDoc> parseOk(const std::string& body) {
    std::vector<UnityDoc> d; Result r = parseUnityYaml(std::string(kHeader) + body, d);
    if (!r.ok) std::printf("    parse error: %s\n", r.error.c_str());
    return d;
}

TEST(yaml_basic_document_header_and_fields) {
    auto d = parseOk("--- !u!1 &1234567890123\nGameObject:\n  m_ObjectHideFlags: 0\n  m_Name: Cube\n  m_IsActive: 1\n");
    CHECK_EQ(d.size(), 1u); CHECK_EQ(d[0].classId, 1); CHECK_EQ(d[0].fileId, 1234567890123ll); CHECK_EQ(d[0].className, std::string("GameObject"));
    CHECK_EQ(d[0].body.at("m_Name").str(), std::string("Cube")); CHECK(d[0].body.at("m_IsActive").boolean());
}
TEST(yaml_negative_and_huge_fileid) {
    auto d = parseOk("--- !u!4 &-9223372036854775000\nTransform:\n  x: 1\n");
    CHECK_EQ(d.size(), 1u); CHECK_EQ(d[0].fileId, -9223372036854775000ll);
}
TEST(yaml_multiple_documents_and_stripped) {
    auto d = parseOk("--- !u!1 &1\nGameObject:\n  m_Name: A\n--- !u!4 &2 stripped\nTransform:\n  m_Name: B\n");
    CHECK_EQ(d.size(), 2u); CHECK(!d[0].stripped); CHECK(d[1].stripped); CHECK_EQ(d[1].classId, 4);
}
TEST(yaml_flow_mapping_vector_and_color) {
    auto d = parseOk("--- !u!4 &2\nTransform:\n  m_LocalRotation: {x: 0, y: 0.5, z: -0.25, w: 1}\n  m_LocalPosition: {x: 1, y: 2, z: 3}\n");
    auto& r = d[0].body.at("m_LocalRotation");
    CHECK_NEAR(r.at("y").num(), 0.5, 1e-9); CHECK_NEAR(r.at("z").num(), -0.25, 1e-9); CHECK_NEAR(d[0].body.at("m_LocalPosition").at("z").num(), 3, 1e-9);
}
TEST(yaml_sequence_of_flow_maps_indented) {
    auto d = parseOk("--- !u!1 &1\nGameObject:\n  m_Component:\n  - component: {fileID: 4}\n  - component: {fileID: 23}\n  m_Name: X\n");
    auto& c = d[0].body.at("m_Component"); CHECK(c.isSeq()); CHECK_EQ(c.size(), 2u);
    CHECK_EQ(c[1].at("component").at("fileID").i64(), 23); CHECK_EQ(d[0].body.at("m_Name").str(), std::string("X"));
}
TEST(yaml_sequence_deeper_indent_and_item_mapping) {
    auto d = parseOk("--- !u!21 &2100000\nMaterial:\n  m_SavedProperties:\n    m_Floats:\n      - _Metallic: 0.3\n      - _Glossiness: 0.7\n    m_Colors:\n      - _Color: {r: 1, g: 0.5, b: 0, a: 1}\n");
    auto& f = d[0].body.at("m_SavedProperties").at("m_Floats"); CHECK_EQ(f.size(), 2u);
    CHECK_NEAR(f[1].at("_Glossiness").num(), 0.7, 1e-9);
    CHECK_NEAR(d[0].body.at("m_SavedProperties").at("m_Colors")[0].at("_Color").at("g").num(), 0.5, 1e-9);
}
TEST(yaml_sequence_item_with_multiple_keys) {
    auto d = parseOk("--- !u!1 &1\nGameObject:\n  items:\n  - a: 1\n    b: 2\n  - a: 3\n    b: 4\n");
    auto& it = d[0].body.at("items"); CHECK_EQ(it.size(), 2u); CHECK_EQ(it[0].at("b").i64(), 2); CHECK_EQ(it[1].at("a").i64(), 3);
}
TEST(yaml_scalar_sequence_and_empty_collections) {
    auto d = parseOk("--- !u!1 &1\nGameObject:\n  list:\n  - 1\n  - two\n  none: []\n  nomap: {}\n  empty:\n  after: 5\n");
    auto& b = d[0].body; CHECK_EQ(b.at("list").size(), 2u); CHECK_EQ(b.at("list")[1].str(), std::string("two"));
    CHECK(b.at("none").isSeq() && b.at("none").size() == 0); CHECK(b.at("nomap").isMap()); CHECK(b.at("empty").isNull()); CHECK_EQ(b.at("after").i64(), 5);
}
TEST(yaml_guid_of_digits_is_not_corrupted) {
    auto d = parseOk("--- !u!1 &1\nGameObject:\n  ref: {fileID: 0, guid: 00000000000000000000000000000000, type: 3}\n  big: {guid: 12345678901234567890123456789012}\n");
    CHECK_EQ(d[0].body.at("ref").at("guid").str(), std::string("00000000000000000000000000000000"));
    CHECK_EQ(d[0].body.at("big").at("guid").str(), std::string("12345678901234567890123456789012"));
}
TEST(yaml_quoted_strings_and_escapes) {
    auto d = parseOk("--- !u!1 &1\nGameObject:\n  a: 'it''s'\n  b: \"line\\nnext \\\"q\\\" \\u0645\"\n  c: 'x: y'\n");
    CHECK_EQ(d[0].body.at("a").str(), std::string("it's")); CHECK_EQ(d[0].body.at("b").str(), std::string("line\nnext \"q\" \xD9\x85"));
    CHECK_EQ(d[0].body.at("c").str(), std::string("x: y"));
}
TEST(yaml_multiline_quoted_scalar_is_folded) {
    auto d = parseOk("--- !u!1 &1\nGameObject:\n  m_Text: 'first line\n    second line'\n  next: 1\n");
    CHECK_EQ(d[0].body.at("m_Text").str(), std::string("first line second line")); CHECK_EQ(d[0].body.at("next").i64(), 1);
}
TEST(yaml_value_with_colon_inside_plain_scalar) {
    auto d = parseOk("--- !u!1 &1\nGameObject:\n  m_Name: Foo: Bar\n  url: http://x.y/z\n");
    CHECK_EQ(d[0].body.at("m_Name").str(), std::string("Foo: Bar")); CHECK_EQ(d[0].body.at("url").str(), std::string("http://x.y/z"));
}
TEST(yaml_crlf_line_endings) {
    auto d = parseOk("--- !u!1 &1\r\nGameObject:\r\n  m_Name: Win\r\n  v: {x: 1, y: 2}\r\n");
    CHECK_EQ(d[0].body.at("m_Name").str(), std::string("Win")); CHECK_NEAR(d[0].body.at("v").at("y").num(), 2, 1e-9);
}
TEST(yaml_numbers_scientific_and_bool) {
    auto d = parseOk("--- !u!1 &1\nGameObject:\n  a: 1e-05\n  b: -2.5\n  c: 0\n  d: true\n");
    CHECK_NEAR(d[0].body.at("a").num(), 1e-5, 1e-12); CHECK_NEAR(d[0].body.at("b").num(), -2.5, 1e-9); CHECK(!d[0].body.at("c").boolean()); CHECK(d[0].body.at("d").boolean());
}
TEST(yaml_missing_key_returns_safe_null) {
    auto d = parseOk("--- !u!1 &1\nGameObject:\n  a: 1\n");
    CHECK(d[0].body.at("nope").at("deeper").isNull()); CHECK_EQ(d[0].body.at("nope").i64(7), 7); CHECK(d[0].body.at("a")[3].isNull());
}
TEST(yaml_binary_file_rejected_with_clear_message) {
    std::string bin = std::string("UnityFS\0\0\0\0\x08", 12) + std::string(100, '\x01');
    std::vector<UnityDoc> d; Result r = parseUnityYaml(bin, d); CHECK(!r.ok); CHECK(r.error.find("Force Text") != std::string::npos);
}
TEST(yaml_empty_or_no_documents_fail) {
    std::vector<UnityDoc> d; CHECK(!parseUnityYaml("", d).ok); CHECK(!parseUnityYaml(std::string(kHeader), d).ok);
}
TEST(yaml_deep_nesting_rejected_not_crashed) {
    std::string deep = "--- !u!1 &1\nGameObject:\n  a: "; for (int i = 0; i < 500; ++i) deep += "["; for (int i = 0; i < 500; ++i) deep += "]"; deep += "\n";
    std::vector<UnityDoc> d; CHECK(!parseUnityYaml(std::string(kHeader) + deep, d).ok);
    std::string blk = "--- !u!1 &1\nGameObject:\n"; for (int i = 1; i < 300; ++i) blk += std::string(i * 2, ' ') + "k:\n"; blk += std::string(600, ' ') + "v: 1\n";
    CHECK(!parseUnityYaml(std::string(kHeader) + blk, d).ok);
}
TEST(yaml_unterminated_flow_and_quote_fail) {
    std::vector<UnityDoc> d;
    CHECK(!parseUnityYaml(std::string(kHeader) + "--- !u!1 &1\nGameObject:\n  a: {x: 1, y: 2\n", d).ok);
    CHECK(!parseUnityYaml(std::string(kHeader) + "--- !u!1 &1\nGameObject:\n  a: 'never closed\n", d).ok);
}
TEST(yaml_document_limit_enforced) {
    std::string s = kHeader; for (int i = 0; i < 10; ++i) s += "--- !u!1 &" + std::to_string(i + 1) + "\nGameObject:\n  m_Name: X\n";
    std::vector<UnityDoc> d; CHECK(!parseUnityYaml(s, d, 5).ok);
}
TEST(yaml_meta_file_parses) {
    std::vector<UnityDoc> d; std::string meta = "fileFormatVersion: 2\nguid: 0123456789abcdef0123456789abcdef\nTextureImporter:\n  serializedVersion: 11\n  mipmaps:\n    enableMipMap: 1\n";
    // .meta ليست مستندات "---": الواجهة العامة تدعمها كمستند وحيد بلا ترويسة
    Result r = parseUnityYaml(meta, d); CHECK(r.ok);
    if (r.ok) { CHECK_EQ(d.size(), 1u); CHECK_EQ(d[0].body.at("guid").str(), std::string("0123456789abcdef0123456789abcdef")); CHECK_EQ(d[0].body.at("TextureImporter").at("serializedVersion").i64(), 11); }
}
