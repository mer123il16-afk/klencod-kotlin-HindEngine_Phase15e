#include "hind/Terrain.h"

#include <algorithm>
#include <cmath>

namespace hind {

static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
static bool okSize(float v) { return std::isfinite(v) && v > 0 && v <= 1e6f; }

Result Terrain::create(int res, float sizeX, float sizeZ, float maxHeight) {
    if (res < 2 || res > 1025) return Result::Fail("دقة التضاريس يجب أن تكون بين 2 و1025");
    if (!okSize(sizeX) || !okSize(sizeZ)) return Result::Fail("أبعاد التضاريس غير صالحة");
    if (!std::isfinite(maxHeight) || maxHeight < 0 || maxHeight > 1e6f) return Result::Fail("أقصى ارتفاع غير صالح");
    res_ = res; sx_ = sizeX; sz_ = sizeZ; maxH_ = maxHeight; h_.assign(static_cast<size_t>(res) * res, 0.0f);
    return Result::Ok();
}

void Terrain::setHeight01(int ix, int iz, float v) {
    if (ix < 0 || iz < 0 || ix >= res_ || iz >= res_ || !std::isfinite(v)) return;
    h_[static_cast<size_t>(iz) * res_ + ix] = clamp01(v);
}
float Terrain::height01(int ix, int iz) const {
    if (res_ < 2) return 0;
    ix = std::max(0, std::min(res_ - 1, ix)); iz = std::max(0, std::min(res_ - 1, iz));
    return h_[static_cast<size_t>(iz) * res_ + ix];
}

float Terrain::heightAt(float x, float z) const {
    if (res_ < 2 || !std::isfinite(x) || !std::isfinite(z)) return 0;
    float u = clamp01(x / sx_) * (res_ - 1), v = clamp01(z / sz_) * (res_ - 1);
    int i = static_cast<int>(std::floor(u)), j = static_cast<int>(std::floor(v));
    float fu = u - i, fv = v - j;
    float a = height01(i, j), b = height01(i + 1, j), c = height01(i, j + 1), d = height01(i + 1, j + 1);
    float top = a + (b - a) * fu, bot = c + (d - c) * fu;
    return (top + (bot - top) * fv) * maxH_;
}

Vec3 Terrain::normalAt(float x, float z) const {
    float ex = sx_ / (res_ - 1), ez = sz_ / (res_ - 1);
    float dx = (heightAt(x + ex, z) - heightAt(x - ex, z)) / (2 * ex), dz = (heightAt(x, z + ez) - heightAt(x, z - ez)) / (2 * ez);
    // عند الحواف تُضمّ العيّنات فيقلّ الفرق؛ تقريب مقبول
    return Vec3(-dx, 1, -dz).normalized();
}

static float hash2(int x, int z, unsigned seed) {
    unsigned h = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(z) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u; h ^= h >> 16; return static_cast<float>(h & 0xFFFFFF) / 16777216.0f;
}
static float valueNoise(float x, float z, unsigned seed) {
    int xi = static_cast<int>(std::floor(x)), zi = static_cast<int>(std::floor(z)); float fx = x - xi, fz = z - zi;
    float sx = fx * fx * (3 - 2 * fx), sz = fz * fz * (3 - 2 * fz);
    float a = hash2(xi, zi, seed), b = hash2(xi + 1, zi, seed), c = hash2(xi, zi + 1, seed), d = hash2(xi + 1, zi + 1, seed);
    float t = a + (b - a) * sx, u = c + (d - c) * sx; return t + (u - t) * sz;
}

void Terrain::generateNoise(unsigned seed, int octaves, float frequency) {
    if (res_ < 2 || !std::isfinite(frequency) || frequency <= 0) return;
    octaves = std::max(1, std::min(octaves, 8));
    for (int j = 0; j < res_; ++j) for (int i = 0; i < res_; ++i) {
        float wx = static_cast<float>(i) / (res_ - 1) * sx_, wz = static_cast<float>(j) / (res_ - 1) * sz_;
        float amp = 1, f = frequency, sum = 0, norm = 0;
        for (int o = 0; o < octaves; ++o) { sum += valueNoise(wx * f, wz * f, seed + static_cast<unsigned>(o) * 101u) * amp; norm += amp; amp *= 0.5f; f *= 2; }
        h_[static_cast<size_t>(j) * res_ + i] = clamp01(sum / norm);
    }
}

void Terrain::raise(float x, float z, float radius, float delta) {
    if (res_ < 2 || !std::isfinite(x) || !std::isfinite(z) || !std::isfinite(radius) || radius <= 0 || !std::isfinite(delta)) return;
    for (int j = 0; j < res_; ++j) for (int i = 0; i < res_; ++i) {
        float wx = static_cast<float>(i) / (res_ - 1) * sx_ - x, wz = static_cast<float>(j) / (res_ - 1) * sz_ - z;
        float d = std::sqrt(wx * wx + wz * wz); if (d >= radius) continue;
        float fall = 0.5f * (1 + std::cos(3.14159265f * d / radius));
        float& h = h_[static_cast<size_t>(j) * res_ + i]; h = clamp01(h + delta * fall);
    }
}

Result Terrain::fromHeightmap8(const std::vector<uint8_t>& px, int w, int h, float sizeX, float sizeZ, float maxHeight) {
    if (w != h) return Result::Fail("خريطة الارتفاعات يجب أن تكون مربعة");
    if (px.size() != static_cast<size_t>(w) * static_cast<size_t>(h)) return Result::Fail("حجم البيانات لا يطابق الأبعاد");
    Result r = create(w, sizeX, sizeZ, maxHeight); if (!r) return r;
    for (size_t i = 0; i < px.size(); ++i) h_[i] = px[i] / 255.0f;
    return Result::Ok();
}

Result Terrain::buildMesh(TerrainMesh& out, int step) const {
    if (res_ < 2) return Result::Fail("التضاريس غير مهيّأة");
    if (step < 1 || step >= res_ || (res_ - 1) % step != 0) return Result::Fail("خطوة مستوى التفصيل غير صالحة");
    int n = (res_ - 1) / step + 1; TerrainMesh m;
    m.positions.reserve(static_cast<size_t>(n) * n * 3); m.normals.reserve(m.positions.capacity()); m.uvs.reserve(static_cast<size_t>(n) * n * 2);
    for (int j = 0; j < n; ++j) for (int i = 0; i < n; ++i) {
        float x = static_cast<float>(i * step) / (res_ - 1) * sx_, z = static_cast<float>(j * step) / (res_ - 1) * sz_;
        Vec3 nr = normalAt(x, z);
        m.positions.push_back(x); m.positions.push_back(heightAt(x, z)); m.positions.push_back(z);
        m.normals.push_back(nr.x); m.normals.push_back(nr.y); m.normals.push_back(nr.z);
        m.uvs.push_back(x / sx_); m.uvs.push_back(z / sz_);
    }
    for (int j = 0; j + 1 < n; ++j) for (int i = 0; i + 1 < n; ++i) {
        uint32_t a = static_cast<uint32_t>(j * n + i), b = a + 1, c = static_cast<uint32_t>((j + 1) * n + i), d = c + 1;
        m.indices.push_back(a); m.indices.push_back(c); m.indices.push_back(b);
        m.indices.push_back(b); m.indices.push_back(c); m.indices.push_back(d);
    }
    out = std::move(m); return Result::Ok();
}

Json Terrain::toJson() const {
    Json j = Json::object();
    j.set("format", Json("hindterrain")); j.set("version", Json(1)); j.set("resolution", Json(res_));
    j.set("sizeX", Json(sx_)); j.set("sizeZ", Json(sz_)); j.set("maxHeight", Json(maxH_));
    Json hs = Json::array(); for (float v : h_) hs.push(Json(static_cast<int>(std::lround(v * 65535.0f)))); j.set("heights", hs);
    return j;
}

Result Terrain::fromJson(const Json& j) {
    if (j.at("format").asString("") != "hindterrain") return Result::Fail("ليس ملف تضاريس HIND");
    if (j.at("version").asNumber(0) != 1) return Result::Fail("إصدار التضاريس غير مدعوم");
    Terrain t; double r = j.at("resolution").asNumber(0);
    if (r < 2 || r > 1025) return Result::Fail("دقة غير صالحة");
    Result c = t.create(static_cast<int>(r), j.at("sizeX").asFloat(), j.at("sizeZ").asFloat(), j.at("maxHeight").asFloat()); if (!c) return c;
    const Json& hs = j.at("heights");
    if (!hs.isArray() || hs.size() != t.h_.size()) return Result::Fail("عدد الارتفاعات لا يطابق الدقة");
    for (size_t i = 0; i < t.h_.size(); ++i) { if (!hs[i].isNumber()) return Result::Fail("ارتفاع غير رقمي"); t.h_[i] = clamp01(static_cast<float>(hs[i].asNumber() / 65535.0)); }
    *this = std::move(t); return Result::Ok();
}

}  // namespace hind
