#include <cstring>
#include <fstream>

#include "TestFramework.h"
#include "hind/import/MeshData.h"

using namespace hind;
namespace stdfs = std::filesystem;

static void put(const stdfs::path& p, const std::string& data) {
    stdfs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << data;
}
static void pf(std::string& s, float v) { s.append(reinterpret_cast<const char*>(&v), 4); }
static void pu32(std::string& s, uint32_t v) { s.append(reinterpret_cast<const char*>(&v), 4); }
static void pu16(std::string& s, uint16_t v) { s.append(reinterpret_cast<const char*>(&v), 2); }

TEST(obj_triangle_and_quad_triangulated) {
    TempDir d; put(d.path / "a.obj", "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nf 1 2 3 4\n");
    ModelData m; CHECK(loadObj(d.path / "a.obj", m).ok);
    CHECK_EQ(m.totalTriangles(), 2u); CHECK_EQ(m.totalVertices(), 6u);  // normals مسطّحة => فك اللحام (2 مثلث × 3)
    CHECK(!m.instances.empty());
}
TEST(obj_negative_indices_and_slashes) {
    TempDir d; put(d.path / "a.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvn 0 0 1\nf -3/1/1 -2/1/1 -1/1/1\n");
    ModelData m; CHECK(loadObj(d.path / "a.obj", m).ok); CHECK_EQ(m.totalTriangles(), 1u);
}
TEST(obj_out_of_range_index_fails) {
    TempDir d; put(d.path / "a.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 99\n");
    ModelData m; CHECK(!loadObj(d.path / "a.obj", m).ok);
}
TEST(obj_nan_vertex_fails) {
    TempDir d; put(d.path / "a.obj", "v nan 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    ModelData m; CHECK(!loadObj(d.path / "a.obj", m).ok);
}
TEST(obj_empty_file_fails) {
    TempDir d; put(d.path / "a.obj", "# nothing\n");
    ModelData m; CHECK(!loadObj(d.path / "a.obj", m).ok);
}
TEST(obj_mtllib_traversal_is_not_followed) {
    TempDir d; put(d.path / "a.obj", "mtllib ../../etc/passwd\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    ModelData m; Result r = loadObj(d.path / "a.obj", m);
    for (auto& e : m.externalRefs) CHECK(e.find("..") == std::string::npos);
    (void)r;
}
TEST(stl_ascii_triangle) {
    TempDir d; put(d.path / "a.stl", "solid t\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 1 0 0\nvertex 0 1 0\nendloop\nendfacet\nendsolid\n");
    ModelData m; CHECK(loadStl(d.path / "a.stl", m).ok); CHECK_EQ(m.totalTriangles(), 1u);
}
static std::string binStl(uint32_t declared, uint32_t actual) {
    std::string s(80, '\0'); pu32(s, declared);
    for (uint32_t i = 0; i < actual; ++i) {
        for (int k = 0; k < 3; ++k) pf(s, 0);
        pf(s, 0); pf(s, 0); pf(s, 0); pf(s, 1); pf(s, 0); pf(s, 0); pf(s, 0); pf(s, 1); pf(s, 0); pu16(s, 0);
    }
    return s;
}
TEST(stl_binary_triangle) {
    TempDir d; put(d.path / "a.stl", binStl(2, 2));
    ModelData m; CHECK(loadStl(d.path / "a.stl", m).ok); CHECK_EQ(m.totalTriangles(), 2u);
}
TEST(stl_binary_lying_count_fails) {
    TempDir d; put(d.path / "a.stl", binStl(1000000, 1));
    ModelData m; CHECK(!loadStl(d.path / "a.stl", m).ok);
}
TEST(ply_ascii_triangle) {
    TempDir d; put(d.path / "a.ply", "ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\nelement face 1\nproperty list uchar int vertex_indices\nend_header\n0 0 0\n1 0 0\n0 1 0\n3 0 1 2\n");
    ModelData m; CHECK(loadPly(d.path / "a.ply", m).ok); CHECK_EQ(m.totalTriangles(), 1u);
}
TEST(ply_binary_le_triangle) {
    std::string s = "ply\nformat binary_little_endian 1.0\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\nelement face 1\nproperty list uchar int vertex_indices\nend_header\n";
    pf(s, 0); pf(s, 0); pf(s, 0); pf(s, 1); pf(s, 0); pf(s, 0); pf(s, 0); pf(s, 1); pf(s, 0);
    s.push_back(3); pu32(s, 0); pu32(s, 1); pu32(s, 2);
    TempDir d; put(d.path / "a.ply", s);
    ModelData m; CHECK(loadPly(d.path / "a.ply", m).ok); CHECK_EQ(m.totalTriangles(), 1u);
}
TEST(ply_huge_vertex_count_rejected) {
    TempDir d; put(d.path / "a.ply", "ply\nformat ascii 1.0\nelement vertex 999999999\nproperty float x\nproperty float y\nproperty float z\nend_header\n");
    ModelData m; CHECK(!loadPly(d.path / "a.ply", m).ok);
}
static std::string glb(const std::string& jsonIn, const std::string& bin) {
    std::string j = jsonIn; while (j.size() % 4) j.push_back(' ');
    std::string b = bin; while (b.size() % 4) b.push_back('\0');
    std::string s = "glTF"; pu32(s, 2); pu32(s, 12 + 8 + j.size() + 8 + b.size());
    pu32(s, j.size()); s += "JSON"; s += j; pu32(s, b.size()); s += std::string("BIN\0", 4); s += b; return s;
}
static std::string triBin() {
    std::string b; float v[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0}; for (float f : v) pf(b, f);
    pu16(b, 0); pu16(b, 1); pu16(b, 2); pu16(b, 0); return b;  // 36 + 8 bytes
}
static const char* kTriJson =
    "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0,\"translation\":[1,2,3]}],"
    "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}],"
    "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},"
    "{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}],"
    "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6}],"
    "\"buffers\":[{\"byteLength\":44}]}";
TEST(glb_triangle_with_node_transform) {
    TempDir d; put(d.path / "a.glb", glb(kTriJson, triBin()));
    ModelData m; Result r = loadGltf(d.path / "a.glb", m); CHECK(r.ok);
    CHECK_EQ(m.totalTriangles(), 1u); CHECK_EQ(m.instances.size(), 1u);
    CHECK_NEAR(m.instances[0].world.m[12], 1.0, 1e-5); CHECK_NEAR(m.instances[0].world.m[13], 2.0, 1e-5);
}
TEST(glb_index_out_of_range_fails) {
    std::string b; float v[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0}; for (float f : v) pf(b, f);
    pu16(b, 0); pu16(b, 1); pu16(b, 7); pu16(b, 0);
    TempDir d; put(d.path / "a.glb", glb(kTriJson, b));
    ModelData m; CHECK(!loadGltf(d.path / "a.glb", m).ok);
}
TEST(glb_accessor_beyond_buffer_fails) {
    std::string j = kTriJson; size_t p = j.find("\"count\":3,\"type\":\"VEC3\""); j.replace(p, 10, "\"count\":900");
    TempDir d; put(d.path / "a.glb", glb(j, triBin()));
    ModelData m; CHECK(!loadGltf(d.path / "a.glb", m).ok);
}
TEST(glb_truncated_fails) {
    std::string g = glb(kTriJson, triBin());
    TempDir d; put(d.path / "a.glb", g.substr(0, g.size() - 30));
    ModelData m; CHECK(!loadGltf(d.path / "a.glb", m).ok);
}
TEST(gltf_external_buffer_traversal_blocked) {
    std::string j = kTriJson; size_t p = j.find("{\"byteLength\":44}"); j.replace(p, 17, "{\"byteLength\":44,\"uri\":\"../../secret.bin\"}");
    TempDir d; put(d.path / "m/a.gltf", j); put(d.path / "secret.bin", triBin());
    ModelData m; CHECK(!loadGltf(d.path / "m/a.gltf", m).ok);
}
TEST(gltf_external_buffer_inside_works) {
    std::string j = kTriJson; size_t p = j.find("{\"byteLength\":44}"); j.replace(p, 17, "{\"byteLength\":44,\"uri\":\"a.bin\"}");
    TempDir d; put(d.path / "m/a.gltf", j); put(d.path / "m/a.bin", triBin());
    ModelData m; CHECK(loadGltf(d.path / "m/a.gltf", m).ok); CHECK_EQ(m.totalTriangles(), 1u);
}
TEST(gltf_draco_required_is_rejected_honestly) {
    std::string j = kTriJson; j.insert(1, "\"extensionsRequired\":[\"KHR_draco_mesh_compression\"],");
    TempDir d; put(d.path / "a.glb", glb(j, triBin()));
    ModelData m; Result r = loadGltf(d.path / "a.glb", m); CHECK(!r.ok); CHECK(!r.error.empty());
}
TEST(gltf_animations_flagged_partial) {
    std::string j = kTriJson; j.insert(1, "\"animations\":[{\"channels\":[],\"samplers\":[]}],");
    TempDir d; put(d.path / "a.glb", glb(j, triBin()));
    ModelData m; CHECK(loadGltf(d.path / "a.glb", m).ok); CHECK(m.partial); CHECK(m.animations == 1); CHECK(!m.warnings.empty());
}
TEST(hmesh_roundtrip_exact) {
    TempDir d; put(d.path / "a.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    ModelData m; CHECK(loadObj(d.path / "a.obj", m).ok);
    CHECK(writeHmesh(d.path / "a.hmesh", m.meshes[0]).ok);
    MeshData r; CHECK(readHmesh(d.path / "a.hmesh", r).ok);
    CHECK(r.positions == m.meshes[0].positions); CHECK(r.indices == m.meshes[0].indices);
}
TEST(hmesh_corruption_detected_by_crc) {
    TempDir d; put(d.path / "a.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    ModelData m; loadObj(d.path / "a.obj", m); writeHmesh(d.path / "a.hmesh", m.meshes[0]);
    std::string b; { std::ifstream f(d.path / "a.hmesh", std::ios::binary); b.assign(std::istreambuf_iterator<char>(f), {}); }
    b[b.size() / 2] ^= 0x55; put(d.path / "b.hmesh", b);
    MeshData r; CHECK(!readHmesh(d.path / "b.hmesh", r).ok);
    put(d.path / "c.hmesh", b.substr(0, b.size() - 10)); CHECK(!readHmesh(d.path / "c.hmesh", r).ok);
}
