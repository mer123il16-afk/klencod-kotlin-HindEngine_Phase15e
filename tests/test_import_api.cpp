#include <fstream>

#include "TestFramework.h"
#include "hind/editor/EditorApi.h"

using namespace hind;
namespace stdfs = std::filesystem;

static Json call(EditorApi& api, const std::string& cmd, const Json& args = Json::object()) {
    Json out; std::string raw = api.call(cmd, args.dump());
    if (!Json::parse(raw, out)) { std::printf("    bad json from %s: %s\n", cmd.c_str(), raw.c_str()); return Json(); }
    return out;
}
static bool ok(const Json& j) { return j.at("ok").asBool(); }
static void put(const stdfs::path& p, const std::string& d) { stdfs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << d; }
static Json args1(const char* k, const std::string& v) { Json a = Json::object(); a.set(k, Json(v)); return a; }

struct ApiFx {
    TempDir d; EngineSession s; EditorApi api{s};
    ApiFx() { Json a = Json::object(); a.set("path", Json((d.path / "p").string())); a.set("name", Json("G")); call(api, "project.create", a); }
};
static const char* kObj = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";

TEST(importapi_requires_project) {
    EngineSession s; EditorApi api(s);
    CHECK(!ok(call(api, "import.analyze", args1("path", "/tmp/x"))));
}
TEST(importapi_analyze_run_flow) {
    ApiFx f; put(f.d.path / "kit/a.obj", kObj); put(f.d.path / "kit/w.xyz", "?");
    Json an = call(f.api, "import.analyze", args1("path", (f.d.path / "kit").string()));
    CHECK(ok(an)); std::string id = an.at("analysis").at("id").asString(); CHECK(!id.empty());
    CHECK_EQ(an.at("analysis").at("counts").at("Model").asInt(), 1);
    Json run = call(f.api, "import.run", args1("id", id)); CHECK(ok(run));
    CHECK_EQ(run.at("report").at("totals").at("imported").asInt(), 1);
    CHECK(!run.at("report").at("summary").asString().empty());
    Json list = call(f.api, "assets.list"); bool found = false;
    for (auto& a : list.at("assets").items()) if (a.at("path").asString().find("a.obj") != std::string::npos) found = true;
    CHECK(found);
}
TEST(importapi_cancel_then_run_fails) {
    ApiFx f; put(f.d.path / "kit/a.obj", kObj);
    Json an = call(f.api, "import.analyze", args1("path", (f.d.path / "kit").string()));
    std::string id = an.at("analysis").at("id").asString();
    CHECK(ok(call(f.api, "import.cancel", args1("id", id)))); CHECK(!ok(call(f.api, "import.run", args1("id", id))));
}
TEST(importapi_run_selected_items) {
    ApiFx f; put(f.d.path / "kit/a.obj", kObj); put(f.d.path / "kit/b.obj", kObj);
    Json an = call(f.api, "import.analyze", args1("path", (f.d.path / "kit").string()));
    Json a = Json::object(); a.set("id", Json(an.at("analysis").at("id").asString()));
    Json sel = Json::array(); sel.push(Json("a.obj")); a.set("selected", std::move(sel));
    Json run = call(f.api, "import.run", a); CHECK(ok(run));
    std::string dest = run.at("report").at("destFolder").asString();
    CHECK(stdfs::exists(f.d.path / "p" / dest / "a.obj")); CHECK(!stdfs::exists(f.d.path / "p" / dest / "b.obj"));
}
TEST(importapi_bad_args_are_errors) {
    ApiFx f;
    CHECK(!ok(call(f.api, "import.analyze"))); CHECK(!ok(call(f.api, "import.run"))); CHECK(!ok(call(f.api, "import.cancel")));
    CHECK(!ok(call(f.api, "import.analyze", args1("path", (f.d.path / "missing.zip").string()))));
}
TEST(importapi_preview_and_reimport) {
    ApiFx f; put(f.d.path / "kit/a.obj", kObj);
    Json an = call(f.api, "import.analyze", args1("path", (f.d.path / "kit").string()));
    Json run = call(f.api, "import.run", args1("id", an.at("analysis").at("id").asString()));
    std::string guid = run.at("report").at("items")[0].at("guid").asString(); CHECK(!guid.empty());
    Json pv = call(f.api, "assets.preview", args1("guid", guid)); CHECK(ok(pv));
    CHECK_EQ(pv.at("info").at("triangles").asInt(), 1); CHECK_EQ(pv.at("status").asString(), std::string("imported"));
    Json a = args1("guid", guid);
    Json r1 = call(f.api, "assets.reimport", a); CHECK(ok(r1)); CHECK(r1.at("result").at("skipped").asBool());
    a.set("force", Json(true)); Json r2 = call(f.api, "assets.reimport", a); CHECK(ok(r2)); CHECK(!r2.at("result").at("skipped").asBool());
}
TEST(importapi_reimport_all_picks_up_modified_files) {
    ApiFx f; put(f.d.path / "kit/a.obj", kObj);
    Json an = call(f.api, "import.analyze", args1("path", (f.d.path / "kit").string()));
    Json run = call(f.api, "import.run", args1("id", an.at("analysis").at("id").asString()));
    std::string dest = run.at("report").at("destFolder").asString();
    put(f.d.path / "p" / dest / "a.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nf 1 2 3\nf 2 4 3\n");
    CHECK(ok(call(f.api, "project.scan")));
    Json all = Json::object(); all.set("all", Json(true));
    Json r = call(f.api, "assets.reimport", all); CHECK(ok(r)); CHECK_EQ(r.at("reimported").asInt(), 1);
    Json r2 = call(f.api, "assets.reimport", all); CHECK_EQ(r2.at("reimported").asInt(), 0); CHECK_EQ(r2.at("skipped").asInt(), 1);
}
TEST(importapi_missing_refs_reports_absent_mtl_dependency) {
    ApiFx f; put(f.d.path / "kit/a.obj", std::string("mtllib gone.mtl\n") + kObj);
    Json an = call(f.api, "import.analyze", args1("path", (f.d.path / "kit").string()));
    call(f.api, "import.run", args1("id", an.at("analysis").at("id").asString()));
    Json m = call(f.api, "assets.missingRefs"); CHECK(ok(m)); CHECK(m.at("missing").size() >= 1);
}
