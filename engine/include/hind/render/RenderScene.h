#pragma once
// استخراج عناصر العرض من Scene (بدون GPU): الكائنات والأضواء والكاميرا.
// الاتفاقية: المحور المحلي -z هو «الأمام» للكاميرا والأضواء (OpenGL/glTF)، وY للأعلى.
#include <string>
#include <vector>

#include "hind/Scene.h"
#include "hind/render/RenderTypes.h"

namespace hind {

class EditorCamera;

struct RenderResolver {
    virtual ~RenderResolver() = default;
    virtual uint32_t resolveMesh(const Guid& meshAsset) = 0;                       // 0 = غير متاح
    virtual bool resolveMaterial(const Guid& materialAsset, RenderMaterial& out) = 0;  // false = غير متاحة
};

struct ExtractResult {
    std::vector<RenderObject> objects;
    std::vector<RenderLight> lights;
    std::vector<std::string> warnings;  // تحذير واحد لكل أصل مفقود
    int missingMeshes = 0;              // عدد الكائنات التي تعذّر رسمها لفقد شبكتها
};

ExtractResult extractRenderScene(const Scene& scene, RenderResolver& resolver);

// أول كاميرا نشطة؛ false إن لم توجد. aspect = عرض/ارتفاع
bool buildCameraFrame(const Scene& scene, float aspect, RenderFrame& out);
// كاميرا المحرر
void buildEditorFrame(const EditorCamera& cam, float aspect, RenderFrame& out);

}  // namespace hind
