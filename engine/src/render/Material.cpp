#include "hind/render/Material.h"

#include <algorithm>
#include <cmath>

namespace hind {

static float clamp01(float v, float def) { if (!std::isfinite(v)) v = def; return std::min(std::max(v, 0.0f), 1.0f); }
static float nonNeg(float v) { return std::isfinite(v) ? std::max(v, 0.0f) : 0.0f; }

bool parseMaterial(const Json& j, MaterialDesc& out, std::string* err) {
    if (!j.isObject() || j.at("format").asString() != "hindmaterial") {
        if (err) *err = "ملف الخامة ليس بصيغة hindmaterial";
        return false;
    }
    out = MaterialDesc();
    out.name = j.at("name").asString();
    const Json& bc = j.at("baseColor");
    float a = 1.0f;
    if (bc.isArray()) {
        out.render.baseColor = {clamp01(bc[0].asFloat(1), 1), clamp01(bc[1].asFloat(1), 1), clamp01(bc[2].asFloat(1), 1)};
        a = clamp01(bc[3].asFloat(1), 1);
    }
    out.render.metallic = clamp01(j.at("metallic").asFloat(0), 0);
    out.render.roughness = clamp01(j.at("roughness").asFloat(1), 1);
    const Json& em = j.at("emission");
    if (em.isArray()) out.render.emission = {nonNeg(em[0].asFloat(0)), nonNeg(em[1].asFloat(0)), nonNeg(em[2].asFloat(0))};
    out.renderMode = j.at("renderMode").asString("opaque");
    bool blended = out.renderMode == "fade" || out.renderMode == "transparent";
    out.cutout = out.renderMode == "cutout";
    out.render.alpha = blended ? a : 1.0f;
    out.render.doubleSided = j.at("doubleSided").asBool(false);
    Guid g;
    if (Guid::parse(j.at("textures").at("baseColor").asString(), g)) out.baseColorTexture = g;
    return true;
}

}  // namespace hind
