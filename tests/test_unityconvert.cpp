#include "TestFramework.h"
#include "hind/Component.h"
#include "hind/Animation.h"
#include "hind/import/UnityConvert.h"

using namespace hind;

static const char* kHdr = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";
static const char* TEXG = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
static const char* MATG = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
static const char* MESHG = "cccccccccccccccccccccccccccccccc";
static const char* SCRG = "dddddddddddddddddddddddddddddddd";

static Guid gId(const std::string& s) { Guid g; Guid::parse(s, g); return g; }
static UnityRefs refs() {
    UnityRefs r;
    r.pathOf = [](const std::string& g) -> std::string {
        if (g == TEXG) return "Assets/Imported/K/Tex/a.png"; if (g == MATG) return "Assets/Imported/K/M/red.mat";
        if (g == MESHG) return "Assets/Imported/K/Models/a.obj"; if (g == SCRG) return "Assets/Imported/K/Scripts/Player.cs"; return "";
    };
    r.hindGuidOf = [](const std::string& g) -> Guid {
        if (g == TEXG) return gId("11111111111111111111111111111111"); if (g == MATG) return gId("22222222222222222222222222222222");
        if (g == MESHG) return gId("33333333333333333333333333333333"); return Guid();
    };
    return r;
}

// ---------------------------------------------------------------- خامات
static std::string stdMat(const std::string& extra = "") {
    return std::string(kHdr) + "--- !u!21 &2100000\nMaterial:\n  m_ObjectHideFlags: 0\n  m_Name: Red\n  m_Shader: {fileID: 46, guid: 0000000000000000f000000000000000, type: 0}\n"
        "  m_SavedProperties:\n    m_TexEnvs:\n    - _MainTex:\n        m_Texture: {fileID: 2800000, guid: " + TEXG + ", type: 3}\n        m_Scale: {x: 2, y: 2}\n        m_Offset: {x: 0, y: 0}\n"
        "    - _BumpMap:\n        m_Texture: {fileID: 0}\n        m_Scale: {x: 1, y: 1}\n        m_Offset: {x: 0, y: 0}\n"
        "    m_Floats:\n    - _Metallic: 0.25\n    - _Glossiness: 0.75\n    m_Colors:\n    - _Color: {r: 1, g: 0.5, b: 0.25, a: 1}\n    - _EmissionColor: {r: 0, g: 0, b: 0, a: 1}\n" + extra;
}
TEST(umat_standard_converted) {
    Json out; ConvertReport rep; Result r = convertUnityMaterial(stdMat(), "Red", refs(), out, rep); CHECK(r.ok);
    CHECK_EQ(out.at("format").asString(), std::string("hindmaterial")); CHECK_EQ(out.at("shader").asString(), std::string("Standard"));
    CHECK_NEAR(out.at("baseColor")[1].asNumber(), 0.5, 1e-6); CHECK_NEAR(out.at("metallic").asNumber(), 0.25, 1e-6);
    CHECK_NEAR(out.at("roughness").asNumber(), 0.25, 1e-6);  // 1 - 0.75
    CHECK_EQ(out.at("textures").at("baseColor").asString(), std::string("11111111111111111111111111111111"));
    CHECK(out.at("textures").find("normal") == nullptr); CHECK(!rep.partial);
}
TEST(umat_unknown_texture_guid_warns_not_crashes) {
    std::string y = stdMat(); size_t p = y.find(TEXG); y.replace(p, 32, "99999999999999999999999999999999");
    Json out; ConvertReport rep; CHECK(convertUnityMaterial(y, "Red", refs(), out, rep).ok);
    CHECK(out.at("textures").find("baseColor") == nullptr); CHECK(!rep.warnings.empty());
}
TEST(umat_custom_shader_is_partial) {
    std::string y = stdMat(); size_t p = y.find("0000000000000000f000000000000000"); y.replace(p, 32, "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee");
    Json out; ConvertReport rep; CHECK(convertUnityMaterial(y, "Red", refs(), out, rep).ok); CHECK(rep.partial);
}
TEST(umat_urp_lit_property_names) {
    std::string y = std::string(kHdr) + "--- !u!21 &2100000\nMaterial:\n  m_Name: U\n  m_Shader: {fileID: 4800000, guid: eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee, type: 3}\n  m_SavedProperties:\n    m_TexEnvs:\n    - _BaseMap:\n        m_Texture: {fileID: 2800000, guid: " + TEXG + ", type: 3}\n"
        "    m_Floats:\n    - _Metallic: 1\n    - _Smoothness: 0.2\n    m_Colors:\n    - _BaseColor: {r: 0.1, g: 0.2, b: 0.3, a: 1}\n";
    Json out; ConvertReport rep; CHECK(convertUnityMaterial(y, "U", refs(), out, rep).ok);
    CHECK_NEAR(out.at("baseColor")[2].asNumber(), 0.3, 1e-6); CHECK_NEAR(out.at("roughness").asNumber(), 0.8, 1e-6); CHECK(out.at("textures").find("baseColor") != nullptr);
}
TEST(umat_garbage_and_wrong_class_fail) {
    Json out; ConvertReport rep; CHECK(!convertUnityMaterial("not yaml at all\x01", "x", refs(), out, rep).ok);
    CHECK(!convertUnityMaterial(std::string(kHdr) + "--- !u!1 &1\nGameObject:\n  m_Name: X\n", "x", refs(), out, rep).ok);
}
TEST(umat_missing_properties_use_defaults) {
    Json out; ConvertReport rep; CHECK(convertUnityMaterial(std::string(kHdr) + "--- !u!21 &2100000\nMaterial:\n  m_Name: Bare\n", "Bare", refs(), out, rep).ok);
    CHECK_NEAR(out.at("baseColor")[0].asNumber(), 1.0, 1e-6); CHECK_NEAR(out.at("metallic").asNumber(), 0.0, 1e-6);
}

// ---------------------------------------------------------------- مشاهد
static std::string go(int id, const std::string& name, const std::vector<int>& comps, int active = 1) {
    std::string s = "--- !u!1 &" + std::to_string(id) + "\nGameObject:\n  m_ObjectHideFlags: 0\n  m_Component:\n";
    for (int c : comps) s += "  - component: {fileID: " + std::to_string(c) + "}\n";
    return s + "  m_Layer: 0\n  m_Name: " + name + "\n  m_TagString: Untagged\n  m_IsActive: " + std::to_string(active) + "\n";
}
static std::string tf(int id, int goId, int father, const std::vector<int>& kids, const std::string& pos = "{x: 0, y: 0, z: 0}", const std::string& rot = "{x: 0, y: 0, z: 0, w: 1}", const std::string& sc = "{x: 1, y: 1, z: 1}") {
    std::string s = "--- !u!4 &" + std::to_string(id) + "\nTransform:\n  m_GameObject: {fileID: " + std::to_string(goId) + "}\n  m_LocalRotation: " + rot + "\n  m_LocalPosition: " + pos + "\n  m_LocalScale: " + sc + "\n";
    if (kids.empty()) s += "  m_Children: []\n"; else { s += "  m_Children:\n"; for (int k : kids) s += "  - {fileID: " + std::to_string(k) + "}\n"; }
    return s + "  m_Father: {fileID: " + std::to_string(father) + "}\n";
}
static ConvertReport conv(const std::string& body, Scene& sc, bool* ok = nullptr) {
    ConvertReport rep; Result r = convertUnityScene(std::string(kHdr) + body, "S", refs(), sc, rep);
    if (!r.ok) std::printf("    convert error: %s\n", r.error.c_str());
    if (ok) *ok = r.ok; return rep;
}

TEST(uscene_hierarchy_names_transforms_and_order) {
    registerBuiltinComponents(); Scene sc;
    bool ok = false;
    conv(go(1, "Parent", {2}) + tf(2, 1, 0, {12, 22}, "{x: 1, y: 2, z: 3}", "{x: 0, y: 0, z: 0, w: 1}", "{x: 2, y: 2, z: 2}") +
         go(11, "ChildA", {12}) + tf(12, 11, 2, {}) + go(21, "ChildB", {22}) + tf(22, 21, 2, {}, "{x: 5, y: 0, z: 0}"), sc, &ok);
    CHECK(ok); CHECK_EQ(sc.objectCount(), 3u); CHECK_EQ(sc.roots().size(), 1u);
    GameObject* p = sc.roots()[0]; CHECK_EQ(p->name(), std::string("Parent")); CHECK_EQ(p->children().size(), 2u);
    CHECK_EQ(p->children()[0]->name(), std::string("ChildA")); CHECK_EQ(p->children()[1]->name(), std::string("ChildB"));
    CHECK_NEAR(p->transform.position.y, 2, 1e-6); CHECK_NEAR(p->transform.scale.x, 2, 1e-6); CHECK_NEAR(p->children()[1]->transform.position.x, 5, 1e-6);
}
TEST(uscene_inactive_object_and_scene_roots_order) {
    registerBuiltinComponents(); Scene sc;
    std::string roots = "--- !u!1660057539 &9\nSceneRoots:\n  m_ObjectHideFlags: 0\n  m_Roots:\n  - {fileID: 22}\n  - {fileID: 12}\n";
    conv(go(11, "First", {12}, 0) + tf(12, 11, 0, {}) + go(21, "Second", {22}) + tf(22, 21, 0, {}) + roots, sc);
    CHECK_EQ(sc.roots().size(), 2u); CHECK_EQ(sc.roots()[0]->name(), std::string("Second")); CHECK(!sc.roots()[1]->active());
}
TEST(uscene_camera_light_rigidbody_box_converted) {
    registerBuiltinComponents(); Scene sc;
    std::string cam = "--- !u!20 &3\nCamera:\n  m_GameObject: {fileID: 1}\n  field of view: 75\n  near clip plane: 0.5\n  far clip plane: 500\n  orthographic: 1\n  orthographic size: 7\n";
    std::string light = "--- !u!108 &4\nLight:\n  m_GameObject: {fileID: 1}\n  m_Type: 2\n  m_Color: {r: 1, g: 0.5, b: 0, a: 1}\n  m_Intensity: 3\n  m_Range: 20\n  m_SpotAngle: 45\n  m_Shadows:\n    m_Type: 2\n";
    std::string rb = "--- !u!54 &5\nRigidbody:\n  m_GameObject: {fileID: 1}\n  m_Mass: 4\n  m_Drag: 0.5\n  m_AngularDrag: 0.1\n  m_UseGravity: 0\n  m_IsKinematic: 1\n";
    std::string bc = "--- !u!65 &6\nBoxCollider:\n  m_GameObject: {fileID: 1}\n  m_IsTrigger: 1\n  m_Size: {x: 2, y: 3, z: 4}\n  m_Center: {x: 0, y: 1, z: 0}\n";
    conv(go(1, "All", {2, 3, 4, 5, 6}) + tf(2, 1, 0, {}) + cam + light + rb + bc, sc);
    GameObject* g = sc.roots()[0];
    auto* c = g->getComponent<Camera>(); CHECK(c && c->orthographic); if (c) { CHECK_NEAR(c->fovDeg, 75, 1e-4); CHECK_NEAR(c->farPlane, 500, 1e-3); CHECK_NEAR(c->orthoSize, 7, 1e-4); }
    auto* l = g->getComponent<Light>(); CHECK(l && l->kind == Light::Kind::Point); if (l) { CHECK_NEAR(l->intensity, 3, 1e-4); CHECK_NEAR(l->color.y, 0.5, 1e-4); CHECK(l->castShadows); }
    auto* r = g->getComponent<Rigidbody>(); CHECK(r && r->isKinematic && !r->useGravity); if (r) CHECK_NEAR(r->mass, 4, 1e-4);
    auto* b = g->getComponent<BoxCollider>(); CHECK(b && b->isTrigger); if (b) CHECK_NEAR(b->size.z, 4, 1e-4);
}
TEST(uscene_mesh_renderer_links_mesh_and_material) {
    registerBuiltinComponents(); Scene sc;
    std::string mf = std::string("--- !u!33 &3\nMeshFilter:\n  m_GameObject: {fileID: 1}\n  m_Mesh: {fileID: 4300000, guid: ") + MESHG + ", type: 3}\n";
    std::string mr = std::string("--- !u!23 &4\nMeshRenderer:\n  m_GameObject: {fileID: 1}\n  m_CastShadows: 0\n  m_ReceiveShadows: 1\n  m_Materials:\n  - {fileID: 2100000, guid: ") + MATG + ", type: 2}\n";
    conv(go(1, "M", {2, 3, 4}) + tf(2, 1, 0, {}) + mf + mr, sc);
    auto* m = sc.roots()[0]->getComponent<MeshRenderer>(); CHECK(m != nullptr);
    if (m) { CHECK_EQ(m->mesh.toString(), std::string("33333333333333333333333333333333")); CHECK_EQ(m->material.toString(), std::string("22222222222222222222222222222222")); CHECK(!m->castShadows); CHECK(m->receiveShadows); }
}
TEST(uscene_builtin_mesh_preserved_as_data_with_warning) {
    registerBuiltinComponents(); Scene sc;
    std::string mf = "--- !u!33 &3\nMeshFilter:\n  m_GameObject: {fileID: 1}\n  m_Mesh: {fileID: 10202, guid: 0000000000000000e000000000000000, type: 0}\n";
    std::string mr = "--- !u!23 &4\nMeshRenderer:\n  m_GameObject: {fileID: 1}\n  m_Materials:\n  - {fileID: 10303, guid: 0000000000000000f000000000000000, type: 0}\n";
    ConvertReport rep = conv(go(1, "Cube", {2, 3, 4}) + tf(2, 1, 0, {}) + mf + mr, sc);
    bool found = false; for (auto& c : sc.roots()[0]->components()) if (std::string(c->typeName()) == "Unity.BuiltinMesh") { found = true; CHECK_EQ(c->serialize().at("name").asString(), std::string("Cube")); }
    CHECK(found); CHECK(rep.partial);
}
TEST(uscene_monobehaviour_preserved_not_executed) {
    registerBuiltinComponents(); Scene sc;
    std::string mb = std::string("--- !u!114 &3\nMonoBehaviour:\n  m_GameObject: {fileID: 1}\n  m_Enabled: 1\n  m_Script: {fileID: 11500000, guid: ") + SCRG + ", type: 3}\n  m_Name: \n  speed: 5.5\n  title: Hello\n";
    ConvertReport rep = conv(go(1, "P", {2, 3}) + tf(2, 1, 0, {}) + mb, sc);
    Component* uc = nullptr; for (auto& c : sc.roots()[0]->components()) if (std::string(c->typeName()) == "Unity.MonoBehaviour") uc = c.get();
    CHECK(uc != nullptr); if (uc) { Json j = uc->serialize(); CHECK_EQ(j.at("scriptGuid").asString(), std::string(SCRG)); CHECK_EQ(j.at("scriptPath").asString(), std::string("Assets/Imported/K/Scripts/Player.cs")); CHECK_EQ(j.at("properties").at("speed").asString(), std::string("5.5")); }
    CHECK(rep.partial);
}
TEST(uscene_roundtrips_through_hscene_json) {
    registerBuiltinComponents(); Scene sc;
    std::string cam = "--- !u!20 &3\nCamera:\n  m_GameObject: {fileID: 1}\n  field of view: 70\n";
    std::string mb = "--- !u!114 &4\nMonoBehaviour:\n  m_GameObject: {fileID: 1}\n  speed: 2\n";
    conv(go(1, "Cam", {2, 3, 4}) + tf(2, 1, 0, {}) + cam + mb, sc);
    Json j = sc.toJson(); Scene back; CHECK(back.fromJson(j).ok); CHECK_EQ(back.objectCount(), 1u);
    CHECK(back.roots()[0]->getComponent<Camera>() != nullptr);
}
TEST(uscene_prefab_instance_becomes_placeholder_with_warning) {
    registerBuiltinComponents(); Scene sc;
    std::string pi = std::string("--- !u!1001 &7\nPrefabInstance:\n  m_ObjectHideFlags: 0\n  m_Modification:\n    m_Modifications: []\n  m_SourcePrefab: {fileID: 100100000, guid: ") + MATG + ", type: 3}\n";
    ConvertReport rep = conv(go(1, "Real", {2}) + tf(2, 1, 0, {}) + pi, sc);
    CHECK_EQ(sc.objectCount(), 2u); CHECK(rep.partial);
    bool found = false; for (auto* o : sc.traverse()) for (auto& c : o->components()) if (std::string(c->typeName()) == "Unity.PrefabInstance") found = true; CHECK(found);
}
TEST(uscene_cycle_in_children_does_not_hang) {
    registerBuiltinComponents(); Scene sc;
    bool ok = true; conv(go(1, "A", {2}) + tf(2, 1, 0, {12}) + go(11, "B", {12}) + tf(12, 11, 2, {2}), sc, &ok);
    CHECK(sc.objectCount() <= 2u);
}
TEST(uscene_dangling_references_are_tolerated) {
    registerBuiltinComponents(); Scene sc; bool ok = false;
    conv(go(1, "A", {2, 99}) + tf(2, 1, 0, {555}), sc, &ok); CHECK(ok); CHECK_EQ(sc.objectCount(), 1u);
}
TEST(uscene_empty_or_binary_input_fails) {
    registerBuiltinComponents(); Scene sc; ConvertReport rep;
    CHECK(!convertUnityScene("", "S", refs(), sc, rep).ok);
    CHECK(!convertUnityScene(std::string("UnityFS\0\0\0", 10), "S", refs(), sc, rep).ok);
    CHECK(!convertUnityScene(std::string(kHdr) + "--- !u!4 &2\nTransform:\n  m_Father: {fileID: 0}\n", "S", refs(), sc, rep).ok);  // لا GameObjects
}
TEST(uscene_extreme_values_do_not_produce_nan) {
    registerBuiltinComponents(); Scene sc;
    conv(go(1, "A", {2}) + tf(2, 1, 0, {}, "{x: nan, y: inf, z: 1}", "{x: 0, y: 0, z: 0, w: 0}", "{x: 1, y: 1, z: 1}"), sc);
    auto& t = sc.roots()[0]->transform; CHECK(std::isfinite(t.position.x) && std::isfinite(t.position.y)); CHECK(std::isfinite(t.rotation.w));
    CHECK_NEAR(t.rotation.x * t.rotation.x + t.rotation.y * t.rotation.y + t.rotation.z * t.rotation.z + t.rotation.w * t.rotation.w, 1.0, 1e-4);
}
TEST(uscene_many_objects_limit_is_respected) {
    registerBuiltinComponents(); Scene sc; std::string body;
    for (int i = 0; i < 300; ++i) body += go(1000 + i * 2, "O" + std::to_string(i), {1001 + i * 2}) + tf(1001 + i * 2, 1000 + i * 2, 0, {});
    bool ok = false; conv(body, sc, &ok); CHECK(ok); CHECK_EQ(sc.objectCount(), 300u);
}

// ---------------------------------------------------------------- .meta
TEST(umeta_guid_extraction) {
    CHECK_EQ(unityMetaGuid("fileFormatVersion: 2\nguid: 0123456789abcdef0123456789abcdef\nTextureImporter:\n  x: 1\n"), std::string("0123456789abcdef0123456789abcdef"));
    CHECK_EQ(unityMetaGuid("garbage"), std::string("")); CHECK_EQ(unityMetaGuid("guid: short\n"), std::string(""));
}
TEST(uscene_sphere_and_capsule_colliders_converted) {
    registerBuiltinComponents(); Scene sc;
    std::string sp = "--- !u!135 &3\nSphereCollider:\n  m_GameObject: {fileID: 1}\n  m_IsTrigger: 1\n  m_Radius: 2.5\n  m_Center: {x: 1, y: 2, z: 3}\n";
    std::string cp = "--- !u!136 &4\nCapsuleCollider:\n  m_GameObject: {fileID: 5}\n  m_Radius: 0.4\n  m_Height: 1.8\n  m_Direction: 1\n  m_Center: {x: 0, y: 0.9, z: 0}\n";
    conv(go(1, "S", {2, 3}) + tf(2, 1, 0, {}) + go(5, "C", {6, 4}) + tf(6, 5, 0, {}) + sp + cp, sc);
    auto* s = sc.roots()[0]->getComponent<SphereCollider>(); CHECK(s && s->isTrigger);
    if (s) { CHECK_NEAR(s->radius, 2.5, 1e-5); CHECK_NEAR(s->center.z, 3, 1e-5); }
    GameObject* cg = sc.roots().size() > 1 ? sc.roots()[1] : nullptr; CHECK(cg != nullptr);
    auto* c = cg ? cg->getComponent<CapsuleCollider>() : nullptr; CHECK(c != nullptr);
    if (c) { CHECK_NEAR(c->radius, 0.4, 1e-5); CHECK_NEAR(c->height, 1.8, 1e-5); CHECK_NEAR(c->center.y, 0.9, 1e-5); }
}
TEST(uscene_capsule_non_y_axis_warns_and_never_invalid) {
    registerBuiltinComponents(); Scene sc;
    std::string cp = "--- !u!136 &4\nCapsuleCollider:\n  m_GameObject: {fileID: 1}\n  m_Radius: 1\n  m_Height: 0.5\n  m_Direction: 0\n";
    ConvertReport rep = conv(go(1, "C", {2, 4}) + tf(2, 1, 0, {}) + cp, sc);
    auto* c = sc.roots()[0]->getComponent<CapsuleCollider>(); CHECK(c != nullptr);
    if (c) CHECK(c->height >= 2 * c->radius);     // ارتفاع Unity أصغر من القطر → يُصحَّح
    bool warned = false; for (auto& w : rep.warnings) if (w.find("الكبسولة") != std::string::npos) warned = true;
    CHECK(warned); CHECK(rep.partial);
}

// ---------------- المرحلة 8: تحويل .anim من Unity
static const char* kAnimYaml =
    "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!74 &7400000\nAnimationClip:\n  m_Name: Walk\n"
    "  m_PositionCurves:\n  - curve:\n      serializedVersion: 2\n      m_Curve:\n"
    "      - serializedVersion: 3\n        time: 0\n        value: {x: 0, y: 1, z: 0}\n        inSlope: {x: 0, y: 0, z: 0}\n"
    "      - serializedVersion: 3\n        time: 2\n        value: {x: 4, y: 1, z: 0}\n        inSlope: {x: 0, y: 0, z: 0}\n"
    "    path: Body/Arm\n"
    "  m_EulerCurves:\n  - curve:\n      m_Curve:\n      - time: 0\n        value: {x: 0, y: 0, z: 0}\n      - time: 2\n        value: {x: 0, y: 90, z: 0}\n    path: Body\n"
    "  m_ScaleCurves: []\n  m_RotationCurves: []\n"
    "  m_FloatCurves:\n  - curve:\n      m_Curve:\n      - time: 0\n        value: 1\n      - time: 1\n        value: 0\n    attribute: m_IsActive\n    path: Body\n"
    "  - curve:\n      m_Curve:\n      - time: 0\n        value: 1\n    attribute: material._Glossiness\n    path: Body\n"
    "  m_AnimationClipSettings:\n    m_StopTime: 2\n    m_LoopTime: 1\n";

TEST(uanim_converts_position_euler_active_and_settings) {
    Json out; ConvertReport rep;
    CHECK(convertUnityAnimation(kAnimYaml, "Walk", out, rep).ok);
    AnimationClip c; std::string e; CHECK(AnimationClip::fromJson(out, c, &e));
    CHECK_EQ(c.name, std::string("Walk")); CHECK(c.loop); CHECK_NEAR(c.duration, 2, 1e-6);
    auto find = [&](const char* path, const char* prop) -> const Track* { for (auto& t : c.tracks) if (t.path == path && t.property == prop) return &t; return nullptr; };
    const Track* px = find("Body/Arm", "position.x"); CHECK(px != nullptr); if (px) CHECK_NEAR(px->curve.evaluate(1), 2, 1e-5);
    CHECK(find("Body/Arm", "position.y") != nullptr); CHECK(find("Body/Arm", "position.z") != nullptr);
    const Track* ry = find("Body", "rotation.y"); CHECK(ry != nullptr); if (ry) CHECK_NEAR(ry->curve.evaluate(1), 45, 1e-4);
    const Track* act = find("Body", "active"); CHECK(act != nullptr); if (act) CHECK(act->curve.interp == Interp::Step);
    CHECK(rep.partial);   // منحنى material._Glossiness لا يُحوَّل
    bool warned = false; for (auto& w : rep.warnings) if (w.find("material._Glossiness") != std::string::npos) warned = true; CHECK(warned);
}
TEST(uanim_rejects_non_animation_and_bad_keys) {
    Json out; ConvertReport rep;
    CHECK(!convertUnityAnimation("--- !u!21 &1\nMaterial:\n  m_Name: x\n", "x", out, rep).ok);
    CHECK(!convertUnityAnimation("not yaml: [", "x", out, rep).ok);
    std::string dup = "--- !u!74 &1\nAnimationClip:\n  m_PositionCurves:\n  - curve:\n      m_Curve:\n      - time: 1\n        value: {x: 0, y: 0, z: 0}\n      - time: 1\n        value: {x: 5, y: 0, z: 0}\n    path: A\n  m_AnimationClipSettings:\n    m_StopTime: 1\n";
    Json o2; ConvertReport r2; Result r = convertUnityAnimation(dup, "d", o2, r2);
    CHECK(r.ok); AnimationClip c; std::string e; CHECK(AnimationClip::fromJson(o2, c, &e));   // مفاتيح مكررة تُدمج ولا تنتج ملفاً غير صالح
    CHECK(r2.partial);
}
TEST(uanim_quaternion_curves_warn_and_unsafe_paths_skipped) {
    std::string y = "--- !u!74 &1\nAnimationClip:\n  m_RotationCurves:\n  - curve:\n      m_Curve:\n      - time: 0\n        value: {x: 0, y: 0, z: 0, w: 1}\n    path: A\n"
                    "  m_PositionCurves:\n  - curve:\n      m_Curve:\n      - time: 0\n        value: {x: 1, y: 0, z: 0}\n    path: ../Evil\n  m_AnimationClipSettings:\n    m_StopTime: 1\n";
    Json o; ConvertReport rep; CHECK(convertUnityAnimation(y, "q", o, rep).ok);
    AnimationClip c; std::string e; CHECK(AnimationClip::fromJson(o, c, &e)); CHECK_EQ(c.tracks.size(), 0u);
    CHECK(rep.partial); bool q = false, u = false;
    for (auto& w : rep.warnings) { if (w.find("Quaternion") != std::string::npos) q = true; if (w.find("../Evil") != std::string::npos) u = true; }
    CHECK(q); CHECK(u);
}
