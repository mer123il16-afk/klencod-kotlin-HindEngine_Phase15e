#include "hind/render/Builtin.h"

#include <cmath>

namespace hind {

static constexpr uint64_t kBuiltinHi = 0x48494E44454E4749ull;  // "HINDENGI"

Guid builtinMeshGuid(BuiltinMesh k) { Guid g; g.hi = kBuiltinHi; g.lo = (uint64_t)k; return g; }

bool isBuiltinMeshGuid(const Guid& g, BuiltinMesh* out) {
    if (g.hi != kBuiltinHi || g.lo < 1 || g.lo > 3) return false;
    if (out) *out = (BuiltinMesh)g.lo;
    return true;
}

static MeshData cube() {
    MeshData m; m.name = "Cube";
    struct F { float n[3], u[3], v[3]; } faces[6] = {
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}}, {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}}};
    for (auto& f : faces) {
        uint32_t b = (uint32_t)m.vertexCount();
        for (int i = 0; i < 4; ++i) {
            float su = (i == 1 || i == 2) ? 1.f : -1.f, sv = (i >= 2) ? 1.f : -1.f;
            for (int k = 0; k < 3; ++k) { m.positions.push_back(0.5f * (f.n[k] + su * f.u[k] + sv * f.v[k])); m.normals.push_back(f.n[k]); }
            m.uvs.push_back((i == 1 || i == 2) ? 1.f : 0.f); m.uvs.push_back(i >= 2 ? 1.f : 0.f);
        }
        for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(b + i);
    }
    return m;
}

static MeshData sphere() {
    MeshData m; m.name = "Sphere";
    const int seg = 24, rings = 16;
    for (int r = 0; r <= rings; ++r) {
        float th = kPi * r / rings, y = std::cos(th), s = std::sin(th);
        for (int q = 0; q <= seg; ++q) {
            float ph = 2 * kPi * q / seg, x = s * std::cos(ph), z = s * std::sin(ph);
            m.positions.insert(m.positions.end(), {0.5f * x, 0.5f * y, 0.5f * z});
            m.normals.insert(m.normals.end(), {x, y, z});
            m.uvs.insert(m.uvs.end(), {(float)q / seg, 1.0f - (float)r / rings});
        }
    }
    for (int r = 0; r < rings; ++r)
        for (int q = 0; q < seg; ++q) {
            uint32_t a = r * (seg + 1) + q, b = a + seg + 1;
            // ترتيب يجعل الوجه نحو الخارج (عكس عقارب الساعة من الخارج)
            m.indices.insert(m.indices.end(), {a, a + 1, b, a + 1, b + 1, b});
        }
    return m;
}

static MeshData plane() {
    MeshData m; m.name = "Plane";
    m.positions = {-0.5f, 0, 0.5f, 0.5f, 0, 0.5f, 0.5f, 0, -0.5f, -0.5f, 0, -0.5f};
    m.normals = {0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0};
    m.uvs = {0, 0, 1, 0, 1, 1, 0, 1};
    m.indices = {0, 1, 2, 0, 2, 3};
    return m;
}

MeshData makeBuiltinMesh(BuiltinMesh k) {
    switch (k) {
        case BuiltinMesh::Cube: return cube();
        case BuiltinMesh::Sphere: return sphere();
        case BuiltinMesh::Plane: return plane();
    }
    return MeshData();
}

}  // namespace hind
