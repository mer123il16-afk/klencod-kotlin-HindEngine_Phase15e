#pragma once
// التضاريس (المرحلة 11): خريطة ارتفاعات، أخذ عيّنات، فرشاة، ضوضاء حتمية، توليد Mesh بمستوى تفصيل.
#include <cstdint>
#include <vector>

#include "hind/FileSystem.h"
#include "hind/Json.h"
#include "hind/Math.h"

namespace hind {

struct TerrainMesh {
    std::vector<float> positions, normals, uvs;
    std::vector<uint32_t> indices;
};

class Terrain {
public:
    // res ∈ [2,1025] نقاط لكل ضلع؛ الأبعاد موجبة ومحدودة؛ maxHeight ≥ 0 منتهٍ.
    Result create(int res, float sizeX, float sizeZ, float maxHeight);
    bool valid() const { return res_ >= 2; }
    int resolution() const { return res_; }
    float sizeX() const { return sx_; }
    float sizeZ() const { return sz_; }
    float maxHeight() const { return maxH_; }

    void setHeight01(int ix, int iz, float h01);
    float height01(int ix, int iz) const;
    float heightAt(float x, float z) const;     // عالمي محلي (0..size)؛ خارج الحدود يُضمّ للحافة
    Vec3 normalAt(float x, float z) const;
    void generateNoise(unsigned seed, int octaves, float frequency);
    void raise(float x, float z, float radius, float delta01);
    Result fromHeightmap8(const std::vector<uint8_t>& px, int w, int h, float sizeX, float sizeZ, float maxHeight);
    // step: يقفز بين نقاط الشبكة (1 = كامل التفاصيل)، ويجب أن يقسم res-1
    Result buildMesh(TerrainMesh& out, int step) const;

    Json toJson() const;
    Result fromJson(const Json& j);

private:
    int res_ = 0;
    float sx_ = 0, sz_ = 0, maxH_ = 0;
    std::vector<float> h_;
};

}  // namespace hind
