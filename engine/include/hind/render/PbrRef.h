#pragma once
// مرجع CPU لنموذج الإضاءة (metallic-roughness: GGX + Smith + Schlick + Lambert).
// الـshader في GlRenderer يكرر نفس المعادلات حرفياً، والاختبارات تقارن ناتج GPU بهذا المرجع.
#include <algorithm>
#include <cmath>

#include "hind/Math.h"

namespace hind {
namespace pbr {

constexpr float kMinRoughness = 0.045f;

inline float linearToSrgb(float c) {
    c = std::fmin(std::fmax(c, 0.0f), 1.0f);
    return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}
inline float srgbToLinear(float c) {
    c = std::fmin(std::fmax(c, 0.0f), 1.0f);
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}
// تقريب ACES (Narkowicz)
inline float acesTonemap(float x) {
    x = std::fmax(x, 0.0f);
    float v = (x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f);
    return std::fmin(std::fmax(v, 0.0f), 1.0f);
}
inline float distributionGGX(float NdotH, float roughness) {
    float r = std::fmax(roughness, kMinRoughness);
    float a = r * r, a2 = a * a;
    float d = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    return a2 / (kPi * d * d);
}
inline float geometrySmith(float NdotV, float NdotL, float roughness) {
    float r = std::fmax(roughness, kMinRoughness) + 1.0f;
    float k = r * r / 8.0f;
    auto g = [&](float x) { return x / (x * (1.0f - k) + k); };
    return g(NdotV) * g(NdotL);
}
inline Vec3 fresnelSchlick(float cosTheta, const Vec3& F0) {
    float f = std::pow(std::fmin(std::fmax(1.0f - cosTheta, 0.0f), 1.0f), 5.0f);
    return {F0.x + (1 - F0.x) * f, F0.y + (1 - F0.y) * f, F0.z + (1 - F0.z) * f};
}
// إشعاع خارج من ضوء واحد؛ N وV وL متجهات وحدة (L نحو الضوء). radiance = لون*شدة (*توهين)
inline Vec3 shadeDirect(const Vec3& N, const Vec3& V, const Vec3& L, const Vec3& radiance, const Vec3& base,
                        float metallic, float roughness) {
    float NdotL = N.dot(L);
    if (NdotL <= 0.0f) return {0, 0, 0};
    float NdotV = std::fmax(N.dot(V), 1e-4f);
    Vec3 H = (V + L).normalized();
    float NdotH = std::fmax(N.dot(H), 0.0f), HdotV = std::fmax(H.dot(V), 0.0f);
    Vec3 F0 = {0.04f + (base.x - 0.04f) * metallic, 0.04f + (base.y - 0.04f) * metallic, 0.04f + (base.z - 0.04f) * metallic};
    Vec3 F = fresnelSchlick(HdotV, F0);
    float D = distributionGGX(NdotH, roughness), G = geometrySmith(NdotV, NdotL, roughness);
    float den = 4.0f * NdotV * NdotL + 1e-4f;
    Vec3 spec = F * (D * G / den);
    Vec3 kD = {(1 - F.x) * (1 - metallic), (1 - F.y) * (1 - metallic), (1 - F.z) * (1 - metallic)};
    Vec3 diff = {kD.x * base.x / kPi, kD.y * base.y / kPi, kD.z * base.z / kPi};
    Vec3 sum = diff + spec;
    return {sum.x * radiance.x * NdotL, sum.y * radiance.y * NdotL, sum.z * radiance.z * NdotL};
}

}  // namespace pbr
}  // namespace hind
