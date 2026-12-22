#include <fstream>

#include "TestFramework.h"
#include "ZipWriter.h"
#include "hind/Component.h"
#include "hind/import/ImportManager.h"
#include "hind/Animation.h"
#include "hind/Prefab.h"

using namespace hind;
namespace stdfs = std::filesystem;

static void put(const stdfs::path& p, const std::string& data) {
    stdfs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << data;
}
static std::string slurp(const stdfs::path& p) { std::ifstream f(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); }
static void be32(std::string& s, uint32_t v) { for (int i = 3; i >= 0; --i) s.push_back(char((v >> (8 * i)) & 255)); }
static void le32(std::string& s, uint32_t v) { for (int i = 0; i < 4; ++i) s.push_back(char((v >> (8 * i)) & 255)); }
static void le16(std::string& s, uint16_t v) { s.push_back(char(v & 255)); s.push_back(char(v >> 8)); }
static std::string png(uint32_t w, uint32_t h) {
    std::string s("\x89PNG\r\n\x1a\n", 8); be32(s, 13); s += "IHDR"; be32(s, w); be32(s, h);
    s += std::string("\x08\x06\x00\x00\x00", 5); be32(s, 0); return s;
}
static std::string wav() {
    std::string s = "RIFF"; le32(s, 36 + 100); s += "WAVEfmt "; le32(s, 16); le16(s, 1); le16(s, 1); le32(s, 8000); le32(s, 16000);
    le16(s, 2); le16(s, 16); s += "data"; le32(s, 100); s += std::string(100, '\0'); return s;
}
static const char* kObj = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";

struct Fx {
    TempDir d;
    std::unique_ptr<Project> p;
    stdfs::path root() { return d.path / "proj"; }
    Fx() { Project::create(d.path / "proj", "P", p); }
    stdfs::path src(const std::string& n) { return d.path / "src" / n; }
};
static const ImportItem* findItem(const Analysis& a, const std::string& path) {
    for (auto& i : a.items) if (i.path == path) return &i;
    return nullptr;
}

TEST(import_analyze_folder_classifies_honestly) {
    Fx f; auto s = f.src("kit");
    put(s / "m/a.obj", kObj); put(s / "t/a.png", png(8, 8)); put(s / "s/a.wav", wav());
    put(s / "m/b.fbx", "fbx"); put(s / "x/weird.xyz", "?"); put(s / "readme.txt", "hi");
    ImportManager im(*f.p); Analysis a; CHECK(im.analyze(s, a).ok);
    CHECK_EQ(a.kind, std::string("folder")); CHECK(!a.unityProject);
    CHECK(findItem(a, "m/a.obj") && findItem(a, "m/a.obj")->status == ImportStatus::Imported);
    CHECK(findItem(a, "m/b.fbx") && findItem(a, "m/b.fbx")->status == ImportStatus::NeedsConversion);
    CHECK(findItem(a, "x/weird.xyz") && findItem(a, "x/weird.xyz")->status == ImportStatus::Unsupported);
    CHECK_EQ(a.counts["Model"], 2); CHECK_EQ(a.counts["Texture"], 1); CHECK_EQ(a.counts["Audio"], 1);
    CHECK(a.bytesNeeded > 0); CHECK(!a.id.empty());
}
static void makeUnityZip(const stdfs::path& z, const std::string& wrap = "") {
    TestZip t;
    t.add(wrap + "ProjectSettings/ProjectVersion.txt", "m_EditorVersion: 2022.3.10f1\n");
    t.add(wrap + "Assets/Models/a.obj", kObj); t.add(wrap + "Assets/Models/a.obj.meta", "guid: abc");
    t.add(wrap + "Assets/Tex/a.png", png(4, 4), true); t.add(wrap + "Assets/Scenes/S.unity", "%YAML 1.1");
    t.add(wrap + "Assets/Scripts/A.cs", "class A{}"); t.add(wrap + "Library/cache.bin", "zzz"); t.add(wrap + "Temp/x", "t");
    t.save(z);
}
TEST(import_analyze_unity_zip) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makeUnityZip(f.src("u.zip"));
    ImportManager im(*f.p); Analysis a; CHECK(im.analyze(f.src("u.zip"), a).ok);
    CHECK(a.unityProject); CHECK_EQ(a.unityVersion, std::string("2022.3.10f1")); CHECK_EQ(a.kind, std::string("zip"));
    CHECK(findItem(a, "Models/a.obj") != nullptr);
    CHECK(findItem(a, "Scenes/S.unity") && findItem(a, "Scenes/S.unity")->status == ImportStatus::NeedsConversion);
    CHECK(findItem(a, "Scripts/A.cs") && findItem(a, "Scripts/A.cs")->status == ImportStatus::NeedsConversion);
    CHECK(findItem(a, "Models/a.obj.meta") == nullptr); CHECK(findItem(a, "Library/cache.bin") == nullptr);
    CHECK(a.counts["ignored"] >= 3);
}
TEST(import_analyze_unity_zip_with_wrapper_folder) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makeUnityZip(f.src("u.zip"), "MyGame/");
    ImportManager im(*f.p); Analysis a; CHECK(im.analyze(f.src("u.zip"), a).ok);
    CHECK(a.unityProject); CHECK(findItem(a, "Models/a.obj") != nullptr);
}
TEST(import_run_zip_copies_converts_and_reports) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makeUnityZip(f.src("u.zip"));
    ImportManager im(*f.p); Analysis a; CHECK(im.analyze(f.src("u.zip"), a).ok);
    ImportReport r; Result rr = im.run(a.id, {}, r); CHECK(rr.ok);
    CHECK(!r.destFolder.empty());
    CHECK(stdfs::exists(f.root() / r.destFolder / "Models/a.obj"));
    CHECK(stdfs::exists(f.root() / r.destFolder / "Tex/a.png"));
    CHECK(!stdfs::exists(f.root() / r.destFolder / "Models/a.obj.meta.meta.meta"));
    CHECK(!stdfs::exists(f.root() / "Assets/Library")); CHECK(!stdfs::exists(f.root() / r.destFolder / "Library"));
    CHECK(r.totals["imported"] >= 2); CHECK(r.totals["needsConversion"] >= 2);
    auto* rec = f.p->assets().findByPath(r.destFolder + "/Models/a.obj");
    CHECK(rec != nullptr);
    if (rec) CHECK(stdfs::exists(f.root() / "Library/Converted" / (rec->guid.toString() + "_0.hmesh")));
    CHECK(!im.hasPending(a.id));
    CHECK(!stdfs::exists(f.root() / "Library/ImportStaging" / a.id));
}
TEST(import_second_run_never_overwrites_first) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makeUnityZip(f.src("u.zip"));
    ImportManager im(*f.p);
    Analysis a1; im.analyze(f.src("u.zip"), a1); ImportReport r1; CHECK(im.run(a1.id, {}, r1).ok);
    put(f.root() / r1.destFolder / "Models/a.obj", "# user edited\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    Analysis a2; im.analyze(f.src("u.zip"), a2); ImportReport r2; CHECK(im.run(a2.id, {}, r2).ok);
    CHECK(r1.destFolder != r2.destFolder);
    CHECK(slurp(f.root() / r1.destFolder / "Models/a.obj").rfind("# user edited", 0) == 0);
}
TEST(import_unsupported_not_copied_and_source_untouched) {
    Fx f; auto s = f.src("kit"); put(s / "a.obj", kObj); put(s / "weird.xyz", "?");
    ImportManager im(*f.p); Analysis a; im.analyze(s, a); ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    CHECK(!stdfs::exists(f.root() / r.destFolder / "weird.xyz")); CHECK(r.totals["unsupported"] == 1);
    CHECK(stdfs::exists(s / "weird.xyz")); CHECK(stdfs::exists(s / "a.obj"));
}
TEST(import_selected_subset_only) {
    Fx f; auto s = f.src("kit"); put(s / "a.obj", kObj); put(s / "b.obj", kObj);
    ImportManager im(*f.p); Analysis a; im.analyze(s, a); ImportReport r; CHECK(im.run(a.id, {"b.obj"}, r).ok);
    CHECK(stdfs::exists(f.root() / r.destFolder / "b.obj")); CHECK(!stdfs::exists(f.root() / r.destFolder / "a.obj"));
}
TEST(import_selected_unknown_path_is_error) {
    Fx f; auto s = f.src("kit"); put(s / "a.obj", kObj);
    ImportManager im(*f.p); Analysis a; im.analyze(s, a); ImportReport r; CHECK(!im.run(a.id, {"nope.obj"}, r).ok);
    CHECK(!stdfs::exists(f.root() / "Assets/Imported"));
}
TEST(import_single_file) {
    Fx f; put(f.src("tex.png"), png(16, 16));
    ImportManager im(*f.p); Analysis a; CHECK(im.analyze(f.src("tex.png"), a).ok); CHECK_EQ(a.kind, std::string("file"));
    ImportReport r; CHECK(im.run(a.id, {}, r).ok); CHECK(stdfs::exists(f.root() / r.destFolder / "tex.png"));
}
TEST(import_cancel_discards_pending) {
    Fx f; auto s = f.src("kit"); put(s / "a.obj", kObj);
    ImportManager im(*f.p); Analysis a; im.analyze(s, a); CHECK(im.hasPending(a.id));
    CHECK(im.cancel(a.id).ok); CHECK(!im.hasPending(a.id));
    ImportReport r; CHECK(!im.run(a.id, {}, r).ok); CHECK(!stdfs::exists(f.root() / "Assets/Imported"));
}
TEST(import_malicious_zip_rejected_and_nothing_written) {
    Fx f; stdfs::create_directories(f.d.path / "src"); TestZip t; t.add("Assets/ok.obj", kObj); t.add("../../evil.txt", "x"); t.save(f.src("bad.zip"));
    ImportManager im(*f.p); Analysis a; CHECK(!im.analyze(f.src("bad.zip"), a).ok);
    CHECK(!stdfs::exists(f.root() / "Assets/Imported")); CHECK(!stdfs::exists(f.d.path / "evil.txt"));
}
TEST(import_missing_source_fails_clearly) {
    Fx f; ImportManager im(*f.p); Analysis a; Result r = im.analyze(f.d.path / "nothing.zip", a);
    CHECK(!r.ok); CHECK(!r.error.empty());
}
TEST(import_corrupt_png_reported_failed_but_file_kept) {
    Fx f; auto s = f.src("kit"); put(s / "bad.png", "not a png");
    ImportManager im(*f.p); Analysis a; im.analyze(s, a); ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    CHECK(r.totals["failed"] == 1); CHECK(stdfs::exists(f.root() / r.destFolder / "bad.png"));
}
TEST(import_glb_with_animation_reported_partial) {
    // GLB بسيط مع animations => Partial (نص JSON فقط يكفي لاختبار الحالة)
    Fx f; auto s = f.src("kit");
    std::string j = "{\"asset\":{\"version\":\"2.0\"},\"animations\":[{\"channels\":[],\"samplers\":[]}],\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6}],\"buffers\":[{\"byteLength\":44}]}";
    std::string b; float v[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0}; b.append((char*)v, 36); le16(b, 0); le16(b, 1); le16(b, 2); le16(b, 0);
    while (j.size() % 4) j.push_back(' ');
    std::string g = "glTF"; le32(g, 2); le32(g, 12 + 8 + j.size() + 8 + b.size()); le32(g, j.size()); g += "JSON"; g += j; le32(g, b.size()); g += std::string("BIN\0", 4); g += b;
    put(s / "a.glb", g);
    ImportManager im(*f.p); Analysis a; im.analyze(s, a); ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    CHECK_EQ(r.totals["partial"], 1);
}
TEST(import_asset_skips_when_unchanged_and_reimports_when_changed) {
    Fx f; auto s = f.src("kit"); put(s / "a.obj", kObj);
    ImportManager im(*f.p); Analysis a; im.analyze(s, a); ImportReport r; im.run(a.id, {}, r);
    auto* rec = f.p->assets().findByPath(r.destFolder + "/a.obj"); CHECK(rec != nullptr);
    AssetRecord copy = *rec;
    AssetImportResult x = importAsset(*f.p, copy); CHECK(x.skipped); CHECK(x.status == ImportStatus::Imported);
    put(f.root() / copy.path, "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nf 1 2 3\nf 2 4 3\n");
    ScanReport sr; f.p->assets().scan(sr);
    auto* rec2 = f.p->assets().findByPath(copy.path); CHECK(rec2 != nullptr);
    AssetImportResult y = importAsset(*f.p, *rec2); CHECK(!y.skipped); CHECK_EQ(y.info.at("triangles").asInt(0), 2);
}
TEST(import_asset_force_ignores_cache) {
    Fx f; auto s = f.src("kit"); put(s / "a.obj", kObj);
    ImportManager im(*f.p); Analysis a; im.analyze(s, a); ImportReport r; im.run(a.id, {}, r);
    auto* rec = f.p->assets().findByPath(r.destFolder + "/a.obj"); AssetRecord c = *rec;
    CHECK(!importAsset(*f.p, c, true).skipped);
}
TEST(import_converted_cache_deleted_triggers_reimport) {
    Fx f; auto s = f.src("kit"); put(s / "a.obj", kObj);
    ImportManager im(*f.p); Analysis a; im.analyze(s, a); ImportReport r; im.run(a.id, {}, r);
    auto* rec = f.p->assets().findByPath(r.destFolder + "/a.obj"); AssetRecord c = *rec;
    stdfs::remove(f.root() / "Library/Converted" / (c.guid.toString() + "_0.hmesh"));
    CHECK(!importAsset(*f.p, c).skipped);
    CHECK(stdfs::exists(f.root() / "Library/Converted" / (c.guid.toString() + "_0.hmesh")));
}
TEST(import_report_json_and_arabic_summary) {
    Fx f; auto s = f.src("kit"); put(s / "a.obj", kObj); put(s / "w.xyz", "?");
    ImportManager im(*f.p); Analysis a; im.analyze(s, a); ImportReport r; im.run(a.id, {}, r);
    Json j = r.toJson(); CHECK(j.at("items").isArray()); CHECK(!r.summaryAr().empty());
    CHECK(a.toJson().at("counts").isObject());
}

#include "TarWriter.h"
static const char* PG1 = "0123456789abcdef0123456789abcdef";
static const char* PG2 = "fedcba9876543210fedcba9876543210";
static void makePackage(const stdfs::path& p) {
    TestTar t; t.unityAsset(PG1, "Assets/Models/a.obj", kObj); t.unityAsset(PG2, "Assets/Scripts/A.cs", "public class A : MonoBehaviour {}");
    t.save(p);
}
TEST(import_analyze_unitypackage) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makePackage(f.src("kit.unitypackage"));
    ImportManager im(*f.p); Analysis a; Result r = im.analyze(f.src("kit.unitypackage"), a); CHECK(r.ok);
    CHECK_EQ(a.kind, std::string("unitypackage")); CHECK(a.unityProject);
    CHECK(findItem(a, "Models/a.obj") && findItem(a, "Models/a.obj")->status == ImportStatus::Imported);
    CHECK(findItem(a, "Scripts/A.cs") && findItem(a, "Scripts/A.cs")->status == ImportStatus::NeedsConversion);
    CHECK_EQ(a.name, std::string("kit"));
}
TEST(import_run_unitypackage_end_to_end_and_staging_cleaned) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makePackage(f.src("kit.unitypackage"));
    ImportManager im(*f.p); Analysis a; im.analyze(f.src("kit.unitypackage"), a);
    ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    CHECK(stdfs::exists(f.root() / r.destFolder / "Models/a.obj")); CHECK(r.totals["imported"] >= 1);
    size_t left = 0; if (stdfs::exists(f.root() / "Library/ImportStaging")) for (auto& e : stdfs::directory_iterator(f.root() / "Library/ImportStaging")) { (void)e; ++left; }
    CHECK_EQ(left, 0u);
}
TEST(import_cancel_unitypackage_cleans_staging) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makePackage(f.src("kit.unitypackage"));
    ImportManager im(*f.p); Analysis a; im.analyze(f.src("kit.unitypackage"), a); CHECK(im.cancel(a.id).ok);
    size_t left = 0; if (stdfs::exists(f.root() / "Library/ImportStaging")) for (auto& e : stdfs::directory_iterator(f.root() / "Library/ImportStaging")) { (void)e; ++left; }
    CHECK_EQ(left, 0u);
}
TEST(import_bad_unitypackage_fails_and_leaves_no_staging) {
    Fx f; stdfs::create_directories(f.d.path / "src"); put(f.src("bad.unitypackage"), "not gzip");
    ImportManager im(*f.p); Analysis a; CHECK(!im.analyze(f.src("bad.unitypackage"), a).ok);
    size_t left = 0; if (stdfs::exists(f.root() / "Library/ImportStaging")) for (auto& e : stdfs::directory_iterator(f.root() / "Library/ImportStaging")) { (void)e; ++left; }
    CHECK_EQ(left, 0u);
}
TEST(import_manager_removes_stale_staging_on_construction) {
    Fx f; put(f.root() / "Library/ImportStaging/old_x/out/a.txt", "stale");
    ImportManager im(*f.p); CHECK(!stdfs::exists(f.root() / "Library/ImportStaging/old_x"));
}

// ---------------------------------------------------------------- هجرة Unity (المرحلة 4)
static const char* UT_TEX = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
static const char* UT_MAT = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
static const char* UT_OBJ = "cccccccccccccccccccccccccccccccc";
static const char* UT_CS  = "dddddddddddddddddddddddddddddddd";
static std::string meta(const std::string& g) { return "fileFormatVersion: 2\nguid: " + g + "\n"; }
static std::string utMat() {
    return std::string("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!21 &2100000\nMaterial:\n  m_Name: Red\n  m_Shader: {fileID: 46, guid: 0000000000000000f000000000000000, type: 0}\n  m_SavedProperties:\n    m_TexEnvs:\n    - _MainTex:\n        m_Texture: {fileID: 2800000, guid: ") + UT_TEX +
        ", type: 3}\n        m_Scale: {x: 1, y: 1}\n        m_Offset: {x: 0, y: 0}\n    m_Floats:\n    - _Metallic: 0.5\n    m_Colors:\n    - _Color: {r: 1, g: 0, b: 0, a: 1}\n";
}
static std::string utScene() {
    return std::string("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!1 &10\nGameObject:\n  m_Component:\n  - component: {fileID: 11}\n  - component: {fileID: 12}\n  - component: {fileID: 13}\n  m_Layer: 0\n  m_Name: Thing\n  m_TagString: Untagged\n  m_IsActive: 1\n"
        "--- !u!4 &11\nTransform:\n  m_GameObject: {fileID: 10}\n  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}\n  m_LocalPosition: {x: 1, y: 2, z: 3}\n  m_LocalScale: {x: 1, y: 1, z: 1}\n  m_Children: []\n  m_Father: {fileID: 0}\n"
        "--- !u!33 &12\nMeshFilter:\n  m_GameObject: {fileID: 10}\n  m_Mesh: {fileID: 4300000, guid: ") + UT_OBJ + ", type: 3}\n"
        "--- !u!23 &13\nMeshRenderer:\n  m_GameObject: {fileID: 10}\n  m_Materials:\n  - {fileID: 2100000, guid: " + UT_MAT + ", type: 2}\n";
}
static const char* kCs = "using System.IO;\npublic class Player : MonoBehaviour {\n public float speed;\n void Start() {}\n void Update() { File.ReadAllText(\"x\"); }\n}\n";
static void makeUnityProjectZip(const stdfs::path& z) {
    TestZip t;
    t.add("ProjectSettings/ProjectVersion.txt", "m_EditorVersion: 2022.3.10f1\n");
    t.add("Assets/Tex/a.png", png(8, 8)); t.add("Assets/Tex/a.png.meta", meta(UT_TEX));
    t.add("Assets/Mats/red.mat", utMat()); t.add("Assets/Mats/red.mat.meta", meta(UT_MAT));
    t.add("Assets/Models/a.obj", kObj); t.add("Assets/Models/a.obj.meta", meta(UT_OBJ));
    t.add("Assets/Scenes/S.unity", utScene()); t.add("Assets/Scenes/S.unity.meta", meta("eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"));
    t.add("Assets/Scripts/Player.cs", kCs); t.add("Assets/Scripts/Player.cs.meta", meta(UT_CS));
    t.save(z);
}
static std::string readAll(const stdfs::path& p) { return slurp(p); }

TEST(unity_import_converts_materials_and_scenes_with_resolved_references) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makeUnityProjectZip(f.src("u.zip"));
    ImportManager im(*f.p); Analysis a; CHECK(im.analyze(f.src("u.zip"), a).ok);
    ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    stdfs::path dest = f.root() / r.destFolder;
    CHECK(stdfs::exists(dest / "Mats/red.hmat")); CHECK(stdfs::exists(dest / "Scenes/S.hscene"));
    CHECK(stdfs::exists(dest / "Mats/red.mat")); CHECK(stdfs::exists(dest / "Scenes/S.unity"));  // الأصل محفوظ
    ScanReport sr; f.p->assets().scan(sr);
    auto* tex = f.p->assets().findByPath(r.destFolder + "/Tex/a.png"); auto* hm = f.p->assets().findByPath(r.destFolder + "/Mats/red.hmat");
    auto* obj = f.p->assets().findByPath(r.destFolder + "/Models/a.obj"); auto* hs = f.p->assets().findByPath(r.destFolder + "/Scenes/S.hscene");
    CHECK(tex && hm && obj && hs); if (!(tex && hm && obj && hs)) return;
    Json mj; CHECK(Json::parse(readAll(dest / "Mats/red.hmat"), mj));
    CHECK_EQ(mj.at("textures").at("baseColor").asString(), tex->guid.toString());
    Json sj; CHECK(Json::parse(readAll(dest / "Scenes/S.hscene"), sj)); registerBuiltinComponents();
    Scene sc; CHECK(sc.fromJson(sj).ok); CHECK_EQ(sc.objectCount(), 1u);
    auto* mr = sc.roots()[0]->getComponent<MeshRenderer>(); CHECK(mr != nullptr);
    if (mr) { CHECK_EQ(mr->mesh.toString(), obj->guid.toString()); CHECK_EQ(mr->material.toString(), hm->guid.toString()); }
    CHECK_NEAR(sc.roots()[0]->transform.position.z, 3, 1e-6);
}
TEST(unity_import_report_statuses_for_converted_items) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makeUnityProjectZip(f.src("u.zip"));
    ImportManager im(*f.p); Analysis a; im.analyze(f.src("u.zip"), a); ImportReport r; im.run(a.id, {}, r);
    auto st = [&](const std::string& src) { for (auto& i : r.items) if (i.source == src) return i.status; return ImportStatus::Ignored; };
    CHECK(st("Mats/red.mat") == ImportStatus::Imported); CHECK(st("Scenes/S.unity") == ImportStatus::Imported);
    CHECK(st("Scripts/Player.cs") == ImportStatus::NeedsConversion); CHECK(st("Models/a.obj") == ImportStatus::Imported);
    CHECK_EQ(r.totals["failed"], 0);
}
TEST(unity_import_csharp_analyzed_never_executed_and_risk_reported) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makeUnityProjectZip(f.src("u.zip"));
    ImportManager im(*f.p); Analysis a; im.analyze(f.src("u.zip"), a); ImportReport r; im.run(a.id, {}, r);
    std::string note; for (auto& i : r.items) if (i.source == "Scripts/Player.cs") note = i.note;
    CHECK(note.find("Player") != std::string::npos); CHECK(note.find("Update") != std::string::npos);
    bool risk = false; for (auto& w : r.warnings) if (w.find("System.IO") != std::string::npos) risk = true; CHECK(risk);
    auto* rec = f.p->assets().findByPath(r.destFolder + "/Scripts/Player.cs"); CHECK(rec != nullptr);
    if (rec) { auto pv = readAll(f.root() / "Library/ImportInfo" / (rec->guid.toString() + ".json")); CHECK(pv.find("Player") != std::string::npos); }
}
TEST(unity_import_persists_guid_map) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makeUnityProjectZip(f.src("u.zip"));
    ImportManager im(*f.p); Analysis a; im.analyze(f.src("u.zip"), a); ImportReport r; im.run(a.id, {}, r);
    std::string folder = stdfs::path(r.destFolder).filename().string();
    Json j; CHECK(Json::parse(readAll(f.root() / "Library/UnityGuidMap" / (folder + ".json")), j));
    CHECK_EQ(j.at(UT_TEX).asString(), r.destFolder + "/Tex/a.png");
}
TEST(unity_import_missing_meta_gives_warning_not_failure) {
    Fx f; stdfs::create_directories(f.d.path / "src"); TestZip t;
    t.add("ProjectSettings/ProjectVersion.txt", "m_EditorVersion: 2022.3.10f1\n"); t.add("Assets/Mats/red.mat", utMat()); t.add("Assets/Tex/a.png", png(4, 4)); t.save(f.src("u.zip"));
    ImportManager im(*f.p); Analysis a; im.analyze(f.src("u.zip"), a); ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    CHECK(stdfs::exists(f.root() / r.destFolder / "Mats/red.hmat")); bool warned = false;
    for (auto& w : r.warnings) if (w.find(UT_TEX) != std::string::npos) warned = true; CHECK(warned);
}
TEST(unity_import_binary_scene_reports_needs_conversion_with_hint_and_keeps_file) {
    Fx f; stdfs::create_directories(f.d.path / "src"); TestZip t;
    t.add("ProjectSettings/ProjectVersion.txt", "m_EditorVersion: 2022.3.10f1\n"); t.add("Assets/S.unity", std::string("UnityFS\0\0\0\x08", 11) + std::string(50, '\x01')); t.add("Assets/a.obj", kObj); t.save(f.src("u.zip"));
    ImportManager im(*f.p); Analysis a; im.analyze(f.src("u.zip"), a); ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    ImportedItem* s = nullptr; for (auto& i : r.items) if (i.source == "S.unity") s = &i;
    CHECK(s != nullptr); if (s) { CHECK(s->status == ImportStatus::NeedsConversion); CHECK(s->note.find("Force Text") != std::string::npos); }
    CHECK(stdfs::exists(f.root() / r.destFolder / "S.unity")); CHECK(!stdfs::exists(f.root() / r.destFolder / "S.hscene"));
}
TEST(unity_import_does_not_convert_in_non_unity_sources) {
    Fx f; auto s = f.src("kit"); put(s / "red.mat", utMat());
    ImportManager im(*f.p); Analysis a; im.analyze(s, a); ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    CHECK(!stdfs::exists(f.root() / r.destFolder / "red.hmat")); CHECK_EQ(r.totals["needsConversion"], 1);
}
TEST(unity_import_from_unitypackage_converts_too) {
    Fx f; stdfs::create_directories(f.d.path / "src"); TestTar t;
    t.unityAsset("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "Assets/Tex/a.png", png(8, 8)); t.unityAsset("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "Assets/Mats/red.mat", utMat());
    t.save(f.src("k.unitypackage"));
    ImportManager im(*f.p); Analysis a; CHECK(im.analyze(f.src("k.unitypackage"), a).ok); ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    CHECK(stdfs::exists(f.root() / r.destFolder / "Mats/red.hmat"));
    Json mj; Json::parse(readAll(f.root() / r.destFolder / "Mats/red.hmat"), mj); CHECK(mj.at("textures").find("baseColor") != nullptr);
}
TEST(unity_import_second_import_keeps_separate_guid_maps_and_hmat) {
    Fx f; stdfs::create_directories(f.d.path / "src"); makeUnityProjectZip(f.src("u.zip"));
    ImportManager im(*f.p);
    Analysis a1; im.analyze(f.src("u.zip"), a1); ImportReport r1; im.run(a1.id, {}, r1);
    Analysis a2; im.analyze(f.src("u.zip"), a2); ImportReport r2; CHECK(im.run(a2.id, {}, r2).ok);
    CHECK(r1.destFolder != r2.destFolder); CHECK(stdfs::exists(f.root() / r2.destFolder / "Mats/red.hmat"));
    Json sj; Json::parse(readAll(f.root() / r2.destFolder / "Scenes/S.hscene"), sj); Scene sc; registerBuiltinComponents(); CHECK(sc.fromJson(sj).ok);
    ScanReport sr; f.p->assets().scan(sr);
    auto* obj2 = f.p->assets().findByPath(r2.destFolder + "/Models/a.obj"); auto* mr = sc.roots()[0]->getComponent<MeshRenderer>();
    CHECK(obj2 && mr); if (obj2 && mr) CHECK_EQ(mr->mesh.toString(), obj2->guid.toString());  // مشهد النسخة الثانية يشير لأصول نسخته لا الأولى
}

// ---------------------------------------------------------------- Prefab من Unity (المرحلة 6)
TEST(unity_import_converts_prefab_with_resolved_refs_and_instantiates) {
    Fx f; stdfs::create_directories(f.d.path / "src");
    { TestZip t;
      t.add("ProjectSettings/ProjectVersion.txt", "m_EditorVersion: 2022.3.10f1\n");
      t.add("Assets/Mats/red.mat", utMat()); t.add("Assets/Mats/red.mat.meta", meta(UT_MAT));
      t.add("Assets/Tex/a.png", png(8, 8)); t.add("Assets/Tex/a.png.meta", meta(UT_TEX));
      t.add("Assets/Models/a.obj", kObj); t.add("Assets/Models/a.obj.meta", meta(UT_OBJ));
      t.add("Assets/Prefabs/Thing.prefab", utScene()); t.add("Assets/Prefabs/Thing.prefab.meta", meta("ffffffffffffffffffffffffffffffff"));
      t.save(f.src("u.zip")); }
    ImportManager im(*f.p); Analysis a; CHECK(im.analyze(f.src("u.zip"), a).ok);
    ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    stdfs::path dest = f.root() / r.destFolder;
    CHECK(stdfs::exists(dest / "Prefabs/Thing.hprefab")); CHECK(stdfs::exists(dest / "Prefabs/Thing.prefab"));   // الأصل محفوظ
    ScanReport sr; f.p->assets().scan(sr);
    auto* ph = f.p->assets().findByPath(r.destFolder + "/Prefabs/Thing.hprefab"); CHECK(ph != nullptr);
    if (ph) CHECK(ph->type == AssetType::Prefab);
    auto* obj = f.p->assets().findByPath(r.destFolder + "/Models/a.obj"); auto* hm = f.p->assets().findByPath(r.destFolder + "/Mats/red.hmat");
    Json pj; CHECK(Json::parse(readAll(dest / "Prefabs/Thing.hprefab"), pj)); CHECK(validatePrefab(pj).ok);
    registerBuiltinComponents(); Scene sc; GameObject* inst = nullptr; CHECK(instantiatePrefab(sc, pj, nullptr, Guid(), inst).ok);
    CHECK_EQ(inst->name(), std::string("Thing")); CHECK_NEAR(inst->transform.position.z, 3, 1e-6);
    auto* mr = inst->getComponent<MeshRenderer>(); CHECK(mr != nullptr);
    if (mr && obj && hm) { CHECK_EQ(mr->mesh.toString(), obj->guid.toString()); CHECK_EQ(mr->material.toString(), hm->guid.toString()); }
    bool prefabItemOk = false; for (auto& it : r.items) if (it.source.find("Thing.prefab") != std::string::npos && it.status == ImportStatus::Imported) prefabItemOk = true;
    CHECK(prefabItemOk);
}
TEST(unity_import_prefab_binary_or_broken_reports_needs_conversion_and_keeps_file) {
    Fx f; stdfs::create_directories(f.d.path / "src");
    { TestZip t; t.add("ProjectSettings/ProjectVersion.txt", "m_EditorVersion: 2022.3.10f1\n");
      t.add("Assets/Prefabs/Bin.prefab", std::string("\x00\x01\x02\x03 binary", 12)); t.add("Assets/Prefabs/Bin.prefab.meta", meta("99999999999999999999999999999999"));
      t.save(f.src("u.zip")); }
    ImportManager im(*f.p); Analysis a; CHECK(im.analyze(f.src("u.zip"), a).ok);
    ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    CHECK(stdfs::exists(f.root() / r.destFolder / "Prefabs/Bin.prefab")); CHECK(!stdfs::exists(f.root() / r.destFolder / "Prefabs/Bin.hprefab"));
    bool nc = false; for (auto& it : r.items) if (it.source.find("Bin.prefab") != std::string::npos && it.status == ImportStatus::NeedsConversion && !it.note.empty()) nc = true;
    CHECK(nc);
}

TEST(unity_import_converts_anim_to_hanim_and_keeps_controller_as_needs_conversion) {
    Fx f; stdfs::create_directories(f.d.path / "src");
    std::string anim = "--- !u!74 &7400000\nAnimationClip:\n  m_Name: Spin\n  m_EulerCurves:\n  - curve:\n      m_Curve:\n      - time: 0\n        value: {x: 0, y: 0, z: 0}\n      - time: 1\n        value: {x: 0, y: 180, z: 0}\n    path: \"\"\n"
                       "  m_AnimationClipSettings:\n    m_StopTime: 1\n    m_LoopTime: 1\n";
    { TestZip t;
      t.add("ProjectSettings/ProjectVersion.txt", "m_EditorVersion: 2022.3.10f1\n");
      t.add("Assets/Anim/Spin.anim", anim); t.add("Assets/Anim/Spin.anim.meta", meta("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
      t.add("Assets/Anim/Hero.controller", "--- !u!91 &9100000\nAnimatorController:\n  m_Name: Hero\n"); t.add("Assets/Anim/Hero.controller.meta", meta("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"));
      t.save(f.src("a.zip")); }
    ImportManager im(*f.p); Analysis a; CHECK(im.analyze(f.src("a.zip"), a).ok);
    ImportReport r; CHECK(im.run(a.id, {}, r).ok);
    stdfs::path dest = f.root() / r.destFolder;
    CHECK(stdfs::exists(dest / "Anim/Spin.hanim")); CHECK(stdfs::exists(dest / "Anim/Spin.anim"));
    Json j; CHECK(Json::parse(readAll(dest / "Anim/Spin.hanim"), j)); AnimationClip c; std::string e; CHECK(AnimationClip::fromJson(j, c, &e));
    CHECK(c.loop); CHECK_EQ(c.tracks.size(), 3u);
    ScanReport sr; f.p->assets().scan(sr);
    auto* rec = f.p->assets().findByPath(r.destFolder + "/Anim/Spin.hanim"); CHECK(rec != nullptr); if (rec) CHECK(rec->type == AssetType::Animation);
    bool animOk = false, ctrlNeeds = false;
    for (auto& it : r.items) {
        if (it.source.find("Spin.anim") != std::string::npos && it.status == ImportStatus::Imported) animOk = true;
        if (it.source.find("Hero.controller") != std::string::npos && it.status == ImportStatus::NeedsConversion) ctrlNeeds = true;
    }
    CHECK(animOk); CHECK(ctrlNeeds); CHECK(!stdfs::exists(dest / "Anim/Hero.hctrl"));   // لا ندّعي تحويل المتحكم
}
