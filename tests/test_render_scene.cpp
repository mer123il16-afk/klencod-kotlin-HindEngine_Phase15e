#include "TestFramework.h"
#include "hind/Component.h"
#include "hind/Scene.h"
#include "hind/render/Builtin.h"
#include "hind/render/Material.h"
#include "hind/render/RenderMath.h"
#include "hind/render/RenderScene.h"

using namespace hind;

// ---------- مجسّمات مدمجة ----------
static bool outwardFacing(const MeshData& m) {
    for (size_t t = 0; t < m.triangleCount(); ++t) {
        Vec3 p[3];
        for (int k = 0; k < 3; ++k) { uint32_t i = m.indices[t * 3 + k]; p[k] = {m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2]}; }
        Vec3 n = (p[1] - p[0]).cross(p[2] - p[0]);
        Vec3 c = (p[0] + p[1] + p[2]) * (1.0f / 3);
        if (n.dot(c) <= 0) return false;
    }
    return true;
}
TEST(builtin_cube_valid_outward_and_bounds) {
    MeshData m = makeBuiltinMesh(BuiltinMesh::Cube);
    std::string e; CHECK(m.validate(&e)); CHECK_EQ(m.vertexCount(), 24u); CHECK_EQ(m.triangleCount(), 12u);
    Vec3 mn, mx; m.computeBounds(mn, mx);
    CHECK_NEAR(mn.x, -0.5, 1e-6); CHECK_NEAR(mx.z, 0.5, 1e-6);
    CHECK(outwardFacing(m));
}
TEST(builtin_sphere_valid_unit_normals_outward) {
    MeshData m = makeBuiltinMesh(BuiltinMesh::Sphere);
    std::string e; CHECK(m.validate(&e)); CHECK(m.triangleCount() > 200);
    for (size_t i = 0; i < m.vertexCount(); ++i) {
        Vec3 p(m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2]);
        Vec3 n(m.normals[i * 3], m.normals[i * 3 + 1], m.normals[i * 3 + 2]);
        CHECK_NEAR(p.length(), 0.5, 1e-4); CHECK_NEAR(n.length(), 1.0, 1e-4);
    }
    // مثلثات القطبين منحلّة؛ نتحقق أن غير المنحلّة موجهة للخارج
    size_t bad = 0;
    for (size_t t = 0; t < m.triangleCount(); ++t) {
        Vec3 p[3]; for (int k = 0; k < 3; ++k) { uint32_t i = m.indices[t * 3 + k]; p[k] = {m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2]}; }
        Vec3 n = (p[1] - p[0]).cross(p[2] - p[0]);
        if (n.length() < 1e-4f) continue;  // مثلثات القطبين شبه منحلّة (عدم دقة sin(π))
        if (n.dot(p[0] + p[1] + p[2]) <= 0) ++bad;
    }
    CHECK_EQ(bad, 0u);
}
TEST(builtin_plane_faces_up) {
    MeshData m = makeBuiltinMesh(BuiltinMesh::Plane);
    std::string e; CHECK(m.validate(&e));
    for (size_t t = 0; t < m.triangleCount(); ++t) {
        Vec3 p[3]; for (int k = 0; k < 3; ++k) { uint32_t i = m.indices[t * 3 + k]; p[k] = {m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2]}; }
        CHECK((p[1] - p[0]).cross(p[2] - p[0]).y > 0);
    }
}
TEST(builtin_guids_distinct_and_recognised) {
    Guid a = builtinMeshGuid(BuiltinMesh::Cube), b = builtinMeshGuid(BuiltinMesh::Sphere), c = builtinMeshGuid(BuiltinMesh::Plane);
    CHECK(a != b && b != c && a != c); CHECK(!a.isNull());
    BuiltinMesh k; CHECK(isBuiltinMeshGuid(b, &k)); CHECK(k == BuiltinMesh::Sphere);
    CHECK(!isBuiltinMeshGuid(Guid::generate(), &k));
    CHECK(!isBuiltinMeshGuid(Guid(), &k));
}

// ---------- الخامات ----------
TEST(material_parse_basic_fields) {
    Json j; std::string err;
    CHECK(Json::parse(R"({"format":"hindmaterial","version":1,"baseColor":[0.5,0.25,1,0.5],"metallic":0.7,"roughness":0.2,
      "emission":[1,2,3],"renderMode":"fade","textures":{"baseColor":"0123456789abcdef0123456789abcdef"}})", j, &err));
    MaterialDesc d; CHECK(parseMaterial(j, d, &err));
    CHECK_NEAR(d.render.baseColor.y, 0.25, 1e-6); CHECK_NEAR(d.render.alpha, 0.5, 1e-6);
    CHECK_NEAR(d.render.metallic, 0.7, 1e-6); CHECK_NEAR(d.render.emission.z, 3, 1e-6);
    CHECK(!d.baseColorTexture.isNull()); CHECK(!d.cutout);
}
TEST(material_opaque_ignores_alpha_and_cutout_flagged) {
    Json j; Json::parse(R"({"format":"hindmaterial","baseColor":[1,1,1,0.3],"renderMode":"opaque"})", j);
    MaterialDesc d; std::string e; CHECK(parseMaterial(j, d, &e)); CHECK_NEAR(d.render.alpha, 1.0, 1e-6);
    Json k; Json::parse(R"({"format":"hindmaterial","baseColor":[1,1,1,1],"renderMode":"cutout"})", k);
    MaterialDesc c; CHECK(parseMaterial(k, c, &e)); CHECK(c.cutout); CHECK_NEAR(c.render.alpha, 1.0, 1e-6);
}
TEST(material_rejects_wrong_format_and_clamps_garbage) {
    Json j; std::string e; Json::parse(R"({"format":"other"})", j);
    MaterialDesc d; CHECK(!parseMaterial(j, d, &e)); CHECK(!e.empty());
    Json k; Json::parse(R"({"format":"hindmaterial","metallic":5,"roughness":-2,"baseColor":[9,-1,"x"]})", k);
    CHECK(parseMaterial(k, d, &e));
    CHECK_NEAR(d.render.metallic, 1, 1e-6); CHECK_NEAR(d.render.roughness, 0, 1e-6);
    CHECK_NEAR(d.render.baseColor.x, 1, 1e-6); CHECK_NEAR(d.render.baseColor.y, 0, 1e-6);
}

// ---------- استخراج المشهد ----------
struct FakeResolver : RenderResolver {
    Guid knownMesh, knownMat; int meshCalls = 0;
    uint32_t resolveMesh(const Guid& g) override { ++meshCalls; return g == knownMesh ? 7u : 0u; }
    bool resolveMaterial(const Guid& g, RenderMaterial& m) override { if (g != knownMat) return false; m.metallic = 0.9f; return true; }
};
static GameObject* addMeshObj(Scene& s, const char* n, const Guid& mesh, const Guid& mat = Guid()) {
    GameObject* g = s.createObject(n); auto* mr = g->addComponent<MeshRenderer>(); mr->mesh = mesh; mr->material = mat; return g;
}
TEST(extract_objects_skips_inactive_and_counts_missing) {
    registerBuiltinComponents();
    Scene s; FakeResolver r; r.knownMesh = Guid::generate(); r.knownMat = Guid::generate();
    GameObject* a = addMeshObj(s, "A", r.knownMesh, r.knownMat); a->transform.position = {1, 2, 3};
    GameObject* off = addMeshObj(s, "Off", r.knownMesh); off->setActive(false);
    GameObject* parentOff = s.createObject("P"); parentOff->setActive(false);
    GameObject* child = s.createObject("C", parentOff); child->addComponent<MeshRenderer>()->mesh = r.knownMesh;
    addMeshObj(s, "Missing", Guid::generate());
    addMeshObj(s, "Missing2", Guid::generate());
    s.createObject("NoRenderer");
    ExtractResult x = extractRenderScene(s, r);
    CHECK_EQ(x.objects.size(), 1u);
    CHECK_EQ(x.objects[0].mesh, 7u);
    CHECK_NEAR(x.objects[0].world.m[12], 1, 1e-6); CHECK_NEAR(x.objects[0].world.m[14], 3, 1e-6);
    CHECK_NEAR(x.objects[0].material.metallic, 0.9, 1e-6);
    CHECK_EQ(x.missingMeshes, 2);
    CHECK_EQ(x.warnings.size(), 2u);  // تحذير لكل معرّف مفقود
}
TEST(extract_missing_material_gets_magenta_and_warns_once) {
    Scene s; FakeResolver r; r.knownMesh = Guid::generate(); Guid badMat = Guid::generate();
    addMeshObj(s, "A", r.knownMesh, badMat); addMeshObj(s, "B", r.knownMesh, badMat);
    ExtractResult x = extractRenderScene(s, r);
    CHECK_EQ(x.objects.size(), 2u);
    CHECK_NEAR(x.objects[0].material.baseColor.x, 1, 1e-6); CHECK_NEAR(x.objects[0].material.baseColor.y, 0, 1e-6);
    CHECK_EQ(x.warnings.size(), 1u);
}
TEST(extract_null_material_gets_default_grey) {
    Scene s; FakeResolver r; r.knownMesh = Guid::generate();
    addMeshObj(s, "A", r.knownMesh);
    ExtractResult x = extractRenderScene(s, r);
    CHECK_EQ(x.warnings.size(), 0u);
    CHECK_NEAR(x.objects[0].material.baseColor.x, 0.8, 1e-6); CHECK_NEAR(x.objects[0].material.roughness, 0.5, 1e-6);
}
TEST(extract_lights_position_direction_and_world) {
    Scene s; FakeResolver r;
    GameObject* g = s.createObject("L"); auto* l = g->addComponent<Light>(); l->kind = Light::Kind::Spot; l->intensity = 5; l->range = 7; l->spotAngleDeg = 40;
    g->transform.position = {0, 4, 0}; g->transform.rotation = Quat::fromEulerDeg({-90, 0, 0});  // -z المحلي → -y (للأسفل)
    GameObject* d = s.createObject("D"); d->addComponent<Light>();
    GameObject* off = s.createObject("Off"); off->addComponent<Light>(); off->setActive(false);
    ExtractResult x = extractRenderScene(s, r);
    CHECK_EQ(x.lights.size(), 2u);
    const RenderLight& sp = x.lights[0];
    CHECK(sp.kind == RenderLight::Spot); CHECK_NEAR(sp.position.y, 4, 1e-5);
    CHECK_NEAR(sp.direction.y, -1, 1e-5); CHECK_NEAR(sp.intensity, 5, 1e-6); CHECK_NEAR(sp.range, 7, 1e-6);
    CHECK(x.lights[1].kind == RenderLight::Directional);
}
TEST(camera_frame_from_scene) {
    Scene s; RenderFrame f;
    CHECK(!buildCameraFrame(s, 1.5f, f));  // لا كاميرا
    GameObject* g = s.createObject("Cam"); auto* c = g->addComponent<Camera>(); c->fovDeg = 90;
    g->transform.position = {0, 0, 5};  // ينظر نحو -z (اتفاقية OpenGL/glTF)
    CHECK(buildCameraFrame(s, 1.0f, f));
    CHECK_NEAR(f.cameraPos.z, 5, 1e-5);
    Vec3 p = rmath::project(f.proj * f.view, {0, 0, 0});  // الأصل أمام الكاميرا في وسط الشاشة
    CHECK_NEAR(p.x, 0, 1e-5); CHECK_NEAR(p.y, 0, 1e-5); CHECK(p.z > -1 && p.z < 1);
    g->setActive(false);
    CHECK(!buildCameraFrame(s, 1.0f, f));
}
TEST(camera_orthographic_from_scene) {
    Scene s; RenderFrame f; GameObject* g = s.createObject("Cam"); auto* c = g->addComponent<Camera>(); c->orthographic = true; c->orthoSize = 2;
    CHECK(buildCameraFrame(s, 2.0f, f));
    Vec3 p = rmath::project(f.proj * f.view, {4, 2, -5});  // نصف الارتفاع 2، نصف العرض 4
    CHECK_NEAR(p.x, 1, 1e-4); CHECK_NEAR(p.y, 1, 1e-4);
}

#include "hind/Project.h"
TEST(default_scene_camera_sees_origin_and_light_points_down) {
    TempDir d; std::unique_ptr<Project> p; CHECK(Project::create(d.path / "g", "G", p).ok);
    Scene s; CHECK(p->loadScene(p->info().defaultScene, s).ok);
    RenderFrame f; CHECK(buildCameraFrame(s, 1.5f, f));
    float w; Vec3 o = rmath::project(f.proj * f.view, {0, 0, 0}, &w);
    CHECK(w > 0); CHECK(std::fabs(o.x) < 1 && std::fabs(o.y) < 1 && o.z > -1 && o.z < 1);
    FakeResolver r; ExtractResult x = extractRenderScene(s, r);
    CHECK_EQ(x.lights.size(), 1u); CHECK(x.lights[0].direction.y < -0.5f);
}
