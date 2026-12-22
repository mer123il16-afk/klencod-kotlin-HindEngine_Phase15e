#pragma once
#include <string>
#include <vector>

#include "hind/FileSystem.h"
#include "hind/Json.h"
#include "hind/Math.h"

namespace hind {

// شبكة مجسم بصيغة التشغيل الموحّدة (مستقلة عن الصيغة الأصلية).
struct MeshData {
    std::string name;
    std::vector<float> positions;  // xyz
    std::vector<float> normals;    // xyz أو فارغة
    std::vector<float> uvs;        // uv أو فارغة
    std::vector<uint32_t> indices; // مثلثات
    int material = -1;             // فهرس في ModelData::materials

    size_t vertexCount() const { return positions.size() / 3; }
    size_t triangleCount() const { return indices.size() / 3; }
    void computeBounds(Vec3& mn, Vec3& mx) const;
    void generateFlatNormalsIfMissing();  // يولّد normals ملساء بالوجه إن غابت (يفك اللحام)
    bool validate(std::string* err) const;  // أطوال متسقة، فهارس ضمن المدى، قيم منتهية
};

struct ModelMaterial {
    std::string name;
    float baseColor[4] = {1, 1, 1, 1};
    float metallic = 0, roughness = 1;
    std::string baseColorTexture;  // مسار نسبي آمن أو فارغ
};

struct ModelInstance {  // عقدة تشير إلى شبكة بتحويل عالمي
    std::string name;
    int mesh = -1;
    Mat4 world;
};

struct ModelData {
    std::vector<MeshData> meshes;
    std::vector<ModelMaterial> materials;
    std::vector<ModelInstance> instances;
    std::vector<std::string> externalRefs;  // ملفات يعتمد عليها (خامات، mtl، bin) بمسارات آمنة نسبية للنموذج
    std::vector<std::string> warnings;
    int animations = 0, skins = 0, nodes = 0;
    bool partial = false;  // ميزات غير مدعومة تُجوهلت
    size_t totalVertices() const;
    size_t totalTriangles() const;
    Json info() const;
};

static constexpr size_t kMaxVertices = 10'000'000;
static constexpr size_t kMaxIndices = 60'000'000;

Result loadObj(const std::filesystem::path& p, ModelData& out);
Result loadStl(const std::filesystem::path& p, ModelData& out);
Result loadPly(const std::filesystem::path& p, ModelData& out);
Result loadGltf(const std::filesystem::path& p, ModelData& out);  // .glb و.gltf

// صيغة التشغيل المحوّلة (.hmesh)
Result writeHmesh(const std::filesystem::path& p, const MeshData& m);
Result readHmesh(const std::filesystem::path& p, MeshData& out);

}  // namespace hind
