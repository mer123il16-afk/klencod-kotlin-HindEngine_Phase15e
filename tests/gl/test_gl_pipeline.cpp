// خط الأنابيب الكامل: مشروع حقيقي على القرص → أصول (خامة + نسيج PNG + نموذج محوّل) → مشهد → بكسلات GPU.
#include <fstream>

#include "../PngWriter.h"
#include "../TestFramework.h"
#include "GlTestUtil.h"
#include "hind/Component.h"
#include "hind/Project.h"
#include "hind/editor/EditorCamera.h"
#include "hind/import/ImportManager.h"
#include "hind/render/Builtin.h"
#include "hind/render/SceneRenderer.h"
#include "hind/render/RenderScene.h"

using namespace hind;
namespace stdfs = std::filesystem;
#define NEED_GL() do { if (!glCtx().ok) { std::printf("    SKIP (%s)\n", glCtx().info.c_str()); return; } } while (0)
static const int W = 65, H = 65;

static void writeFile(const stdfs::path& p, const std::string& s) { stdfs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << s; }
static void writeBytes(const stdfs::path& p, const std::vector<uint8_t>& b) { stdfs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary).write((const char*)b.data(), (std::streamsize)b.size()); }

struct World {
    TempDir dir; std::unique_ptr<Project> proj; Scene scene{"T"}; GlRenderer gl; std::unique_ptr<SceneRenderer> sr; bool ok = false;
    World() {
        if (!glCtx().ok) return;
        registerBuiltinComponents();
        if (!Project::create(dir.path / "p", "P", proj).ok) return;
        std::string e; if (!gl.init(&e)) { std::printf("    gl init: %s\n", e.c_str()); return; }
        sr = std::make_unique<SceneRenderer>(gl); sr->setProject(proj.get()); ok = true;
    }
    Guid rescan(const std::string& rel) { ScanReport r; proj->assets().scan(r); auto* a = proj->assets().findByPath(rel); return a ? a->guid : Guid(); }
};
// كاميرا في المشهد تنظر للأصل من (0,0,3)
static GameObject* addCam(Scene& s) { GameObject* c = s.createObject("Cam"); c->addComponent<Camera>(); c->transform.position = {0, 0, 3}; return c; }
static GameObject* addLight(Scene& s, float intensity = 3.0f) {
    GameObject* l = s.createObject("L"); auto* c = l->addComponent<Light>(); c->intensity = intensity; c->castShadows = false;  // يشير -z: نحو المشهد من الكاميرا
    return l;
}
static Vec3 center(unsigned w = W, unsigned h = H) { auto px = readPixels(w, h); return pxCol(px, w, w / 2, h / 2); }

TEST(pipe_builtin_cube_with_hmat_and_png_texture) {
    NEED_GL(); World w; CHECK(w.ok); if (!w.ok) return;
    // نسيج PNG حقيقي 1×1 (sRGB 200,100,50)
    writeBytes(w.dir.path / "p/Assets/t.png", testpng::encode(1, 1, 8, 6, {200, 100, 50, 255}, 4));
    Guid tex = w.rescan("Assets/t.png"); CHECK(!tex.isNull());
    writeFile(w.dir.path / "p/Assets/m.hmat", std::string("{\"format\":\"hindmaterial\",\"version\":1,\"baseColor\":[1,1,1,1],\"metallic\":0,\"roughness\":0.9,\"textures\":{\"baseColor\":\"") + tex.toString() + "\"}}");
    Guid mat = w.rescan("Assets/m.hmat"); CHECK(!mat.isNull());
    addCam(w.scene); addLight(w.scene);
    GameObject* cube = w.scene.createObject("Cube"); auto* mr = cube->addComponent<MeshRenderer>(); mr->mesh = builtinMeshGuid(BuiltinMesh::Cube); mr->material = mat;
    SceneRenderInfo info; CHECK(w.sr->renderGame(w.scene, W, H, 0, &info));
    CHECK_EQ(info.objects, 1); CHECK_EQ(info.missingMeshes, 0); CHECK(info.warnings.empty());
    Vec3 got = center();
    // الوجه الأمامي: ناظم +z، الضوء نحو -z، العين على المحور؛ الأساس = ملمس sRGB
    Vec3 base = {pbr::srgbToLinear(200 / 255.f), pbr::srgbToLinear(100 / 255.f), pbr::srgbToLinear(50 / 255.f)};
    Vec3 want = display(pbr::shadeDirect({0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {3, 3, 3}, base, 0, 0.9f) + Vec3(0.12f, 0.12f, 0.12f) * 0.0f);
    // الإضاءة المحيطة الافتراضية للعرض تُضاف أيضاً
    Vec3 amb = {w.sr->gameAmbient().x * base.x, w.sr->gameAmbient().y * base.y, w.sr->gameAmbient().z * base.z};
    want = display(pbr::shadeDirect({0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {3, 3, 3}, base, 0, 0.9f) + amb);
    if (!near3(got, want, 4.0f / 255)) dump("cube", got, want);
    CHECK(near3(got, want, 4.0f / 255));
    CHECK_EQ((int)glGetError(), (int)GL_NO_ERROR);
}
TEST(pipe_missing_mesh_and_material_reported_not_crashed) {
    NEED_GL(); World w; if (!w.ok) return;
    addCam(w.scene); addLight(w.scene);
    GameObject* a = w.scene.createObject("A"); a->addComponent<MeshRenderer>()->mesh = Guid::generate();
    GameObject* b = w.scene.createObject("B"); auto* mb = b->addComponent<MeshRenderer>(); mb->mesh = builtinMeshGuid(BuiltinMesh::Cube); mb->material = Guid::generate();
    SceneRenderInfo info; CHECK(w.sr->renderGame(w.scene, W, H, 0, &info));
    CHECK_EQ(info.missingMeshes, 1); CHECK_EQ(info.objects, 1); CHECK_EQ(info.warnings.size(), 2u);
    Vec3 c = center(); CHECK(c.x > 0.1f && c.y < c.x && c.z > c.y * 0.5f);   // أرجواني مضاء
}
TEST(pipe_corrupt_texture_png_falls_back_with_warning) {
    NEED_GL(); World w; if (!w.ok) return;
    writeBytes(w.dir.path / "p/Assets/bad.png", {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 1, 2, 3});
    Guid tex = w.rescan("Assets/bad.png");
    writeFile(w.dir.path / "p/Assets/m.hmat", std::string("{\"format\":\"hindmaterial\",\"baseColor\":[0.5,0.5,0.5,1],\"textures\":{\"baseColor\":\"") + tex.toString() + "\"}}");
    Guid mat = w.rescan("Assets/m.hmat");
    addCam(w.scene); addLight(w.scene);
    GameObject* c = w.scene.createObject("C"); auto* mr = c->addComponent<MeshRenderer>(); mr->mesh = builtinMeshGuid(BuiltinMesh::Cube); mr->material = mat;
    SceneRenderInfo info; CHECK(w.sr->renderGame(w.scene, W, H, 0, &info));
    CHECK_EQ(info.objects, 1); CHECK(!info.warnings.empty());
    CHECK(center().x > 0.1f);  // رُسم بلون الخامة دون نسيج
}
TEST(pipe_converted_hmesh_asset_renders) {
    NEED_GL(); World w; if (!w.ok) return;
    // نموذج OBJ حقيقي → استيراد عبر ImportManager ثم رسمه من Library/Converted
    writeFile(w.dir.path / "p/Assets/tri.obj", "v -1 -1 0\nv 1 -1 0\nv 1 1 0\nv -1 1 0\nvn 0 0 1\nf 1//1 2//1 3//1 4//1\n");
    Guid g = w.rescan("Assets/tri.obj"); CHECK(!g.isNull());
    const AssetRecord* rec = w.proj->assets().findByGuid(g); CHECK(rec != nullptr);
    auto res = importAsset(*w.proj, *rec, true); CHECK(res.status == ImportStatus::Imported);
    addCam(w.scene); addLight(w.scene);
    GameObject* c = w.scene.createObject("Quad"); auto* mr = c->addComponent<MeshRenderer>(); mr->mesh = g;
    SceneRenderInfo info; CHECK(w.sr->renderGame(w.scene, W, H, 0, &info));
    CHECK_EQ(info.objects, 1); CHECK_EQ(info.missingMeshes, 0);
    CHECK(center().x > 0.1f);
}
TEST(pipe_no_scene_camera_renderGame_returns_false_but_clears) {
    NEED_GL(); World w; if (!w.ok) return;
    SceneRenderInfo info; CHECK(!w.sr->renderGame(w.scene, W, H, 0, &info)); CHECK(!info.error.empty());
}
TEST(pipe_editor_camera_view_uses_default_light_when_scene_has_none) {
    NEED_GL(); World w; if (!w.ok) return;
    GameObject* c = w.scene.createObject("Cube"); auto* mr = c->addComponent<MeshRenderer>(); mr->mesh = builtinMeshGuid(BuiltinMesh::Cube);
    EditorCamera cam; SceneRenderInfo info;
    CHECK(w.sr->renderEditor(w.scene, cam, W, H, 0, &info));
    CHECK_EQ(info.objects, 1); CHECK_EQ(info.lights, 1);   // الضوء الافتراضي الاحتياطي
    auto px = readPixels(W, H);
    int lit = 0; for (int i = 0; i < W * H; ++i) if (px[i * 4] > 40) ++lit;
    CHECK(lit > 50);  // المكعب ظاهر وليس أسود بالكامل
}
TEST(pipe_cache_reuse_and_clear) {
    NEED_GL(); World w; if (!w.ok) return;
    addCam(w.scene); addLight(w.scene);
    GameObject* c = w.scene.createObject("C"); c->addComponent<MeshRenderer>()->mesh = builtinMeshGuid(BuiltinMesh::Sphere);
    SceneRenderInfo info; w.sr->renderGame(w.scene, W, H, 0, &info); size_t n1 = w.gl.meshCount();
    for (int i = 0; i < 5; ++i) w.sr->renderGame(w.scene, W, H, 0, &info);
    CHECK_EQ(w.gl.meshCount(), n1);            // لا رفع متكرر للشبكة
    w.sr->clearCache(); CHECK_EQ((int)w.gl.meshCount(), 0);
    w.sr->renderGame(w.scene, W, H, 0, &info); CHECK_EQ(w.gl.meshCount(), n1);
}
TEST(pipe_shadows_from_scene_light) {
    NEED_GL(); World w; if (!w.ok) return;
    // أرض (مستوى) وصندوق فوقها؛ كاميرا علوية. الضوء يميل فيلقي الظل على الأرض.
    GameObject* cam = w.scene.createObject("Cam"); auto* cc = cam->addComponent<Camera>(); cc->orthographic = true; cc->orthoSize = 3;
    cam->transform.position = {0, 6, 0}; cam->transform.rotation = Quat::fromEulerDeg({-90, 0, 0});  // ينظر للأسفل
    GameObject* l = w.scene.createObject("L"); auto* lc = l->addComponent<Light>(); lc->intensity = 4; lc->castShadows = true;
    l->transform.rotation = Quat::fromEulerDeg({-45, 90, 0});  // الاتجاه الناتج: نحو -x ونحو الأسفل
    GameObject* fl = w.scene.createObject("Floor"); auto* fm = fl->addComponent<MeshRenderer>(); fm->mesh = builtinMeshGuid(BuiltinMesh::Plane); fl->transform.scale = {6, 1, 6};
    GameObject* bx = w.scene.createObject("Box"); auto* bm = bx->addComponent<MeshRenderer>(); bm->mesh = builtinMeshGuid(BuiltinMesh::Cube); bx->transform.position = {0, 1.0f, 0};
    SceneRenderInfo info; CHECK(w.sr->renderGame(w.scene, W, H, 0, &info));
    CHECK(info.stats.shadowPass); CHECK(info.stats.shadowCasters >= 2);
    auto px = readPixels(W, H);
    // الأرض المضاءة تعطي قيمة عالية، ومنطقة الظل لا يصلها إلا المحيطي (أغمق بوضوح). نعدّ القيم المميزة.
    int lo = 255, hi = 0, nLo = 0, nHi = 0;
    for (int i = 0; i < W * H; ++i) { int v = px[i * 4]; lo = std::min(lo, v); hi = std::max(hi, v); }
    for (int i = 0; i < W * H; ++i) { int v = px[i * 4]; if (v < lo + (hi - lo) / 4) ++nLo; if (v > hi - (hi - lo) / 4) ++nHi; }
    std::printf("    lo %d hi %d nLo %d nHi %d\n", lo, hi, nLo, nHi);
    CHECK(hi - lo > 60);          // فرق واضح بين المضيء والمظلل
    CHECK(nLo > 30 && nHi > 200); // منطقة ظل فعلية ومنطقة مضاءة واسعة
}
