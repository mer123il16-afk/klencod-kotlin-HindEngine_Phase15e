#include "hind/render/RenderScene.h"

#include <cmath>
#include <set>

#include "hind/Component.h"
#include "hind/editor/EditorCamera.h"
#include "hind/render/RenderMath.h"

namespace hind {

ExtractResult extractRenderScene(const Scene& scene, RenderResolver& resolver) {
    ExtractResult r;
    std::set<Guid> warnedMesh, warnedMat;
    for (GameObject* go : scene.traverse()) {
        if (!go->activeInHierarchy()) continue;
        Mat4 world = go->worldMatrix();
        if (auto* mr = go->getComponent<MeshRenderer>()) {
            uint32_t mesh = mr->mesh.isNull() ? 0 : resolver.resolveMesh(mr->mesh);
            if (!mesh) {
                ++r.missingMeshes;
                if (warnedMesh.insert(mr->mesh).second)
                    r.warnings.push_back(mr->mesh.isNull() ? "\"" + go->name() + "\": MeshRenderer بلا شبكة"
                                                           : "\"" + go->name() + "\": الشبكة " + mr->mesh.toString() + " غير موجودة أو لم تُستورد");
            } else {
                RenderObject o;
                o.mesh = mesh; o.world = world; o.castShadows = mr->castShadows; o.receiveShadows = mr->receiveShadows;
                o.material.baseColor = {0.8f, 0.8f, 0.8f}; o.material.roughness = 0.5f;
                if (!mr->material.isNull()) {
                    if (!resolver.resolveMaterial(mr->material, o.material)) {
                        o.material = RenderMaterial();
                        o.material.baseColor = {1, 0, 1}; o.material.roughness = 1;
                        if (warnedMat.insert(mr->material).second) r.warnings.push_back("الخامة " + mr->material.toString() + " غير موجودة؛ استُبدلت بلون أرجواني");
                    }
                }
                r.objects.push_back(o);
            }
        }
        if (auto* l = go->getComponent<Light>()) {
            RenderLight rl;
            rl.kind = l->kind == Light::Kind::Point ? RenderLight::Point : l->kind == Light::Kind::Spot ? RenderLight::Spot : RenderLight::Directional;
            rl.position = world.transformPoint({0, 0, 0});
            Vec3 dir = world.transformVector({0, 0, -1}).normalized();
            rl.direction = dir.length() > 0.5f ? dir : Vec3(0, -1, 0);
            rl.color = l->color; rl.intensity = l->intensity; rl.range = l->range; rl.spotAngleDeg = l->spotAngleDeg;
            rl.castShadows = l->castShadows;
            r.lights.push_back(rl);
        }
    }
    return r;
}

bool buildCameraFrame(const Scene& scene, float aspect, RenderFrame& out) {
    if (!(aspect > 0.0f) || !std::isfinite(aspect)) aspect = 1.0f;
    for (GameObject* go : scene.traverse()) {
        if (!go->activeInHierarchy()) continue;
        auto* c = go->getComponent<Camera>();
        if (!c) continue;
        Mat4 w = go->worldMatrix();
        Vec3 pos = w.transformPoint({0, 0, 0});
        Vec3 fwd = w.transformVector({0, 0, -1}).normalized(), up = w.transformVector({0, 1, 0}).normalized();
        if (fwd.length() < 0.5f) fwd = {0, 0, -1};
        if (up.length() < 0.5f) up = {0, 1, 0};
        out.view = rmath::lookAt(pos, pos + fwd, up);
        float zn = std::max(c->nearPlane, 1e-3f), zf = std::max(c->farPlane, zn + 1e-2f);
        if (c->orthographic) {
            float hh = std::max(c->orthoSize, 1e-3f), hw = hh * aspect;
            out.proj = rmath::ortho(-hw, hw, -hh, hh, zn, zf);
        } else {
            out.proj = rmath::perspective(std::min(std::max(c->fovDeg, 1.0f), 170.0f), aspect, zn, zf);
        }
        out.cameraPos = pos;
        return true;
    }
    return false;
}

void buildEditorFrame(const EditorCamera& cam, float aspect, RenderFrame& out) {
    out.view = cam.viewMatrix();
    out.proj = cam.projectionMatrix(aspect > 0 ? aspect : 1.0f);
    out.cameraPos = cam.position();
}

}  // namespace hind
