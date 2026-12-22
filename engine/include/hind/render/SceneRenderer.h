#pragma once
// يربط Scene + Project (الأصول) بـ GlRenderer: يحمّل الشبكات والخامات والأنسجة عند الحاجة ويخزنها.
// يجب استدعاؤه من خيط سياق GL فقط.
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "hind/Project.h"
#include "hind/Scene.h"
#include "hind/render/GlRenderer.h"

namespace hind {

class EditorCamera;

struct SceneRenderInfo {
    RenderStats stats;
    std::vector<std::string> warnings;  // أصول مفقودة/تالفة (مرة واحدة لكل أصل)
    int objects = 0, lights = 0, missingMeshes = 0;
    std::string error;
};

class SceneRenderer {
public:
    explicit SceneRenderer(GlRenderer& gl);
    ~SceneRenderer();
    void setProject(Project* p);   // يفرغ الكاش
    void clearCache();             // بعد إعادة استيراد أو تعديل أصول
    Vec3 gameAmbient() const { return {0.12f, 0.12f, 0.14f}; }

    // عرض Scene View الواقعي بكاميرا المحرر. إن خلا المشهد من أضواء يُضاف ضوء احتياطي.
    bool renderEditor(Scene& scene, const EditorCamera& cam, int w, int h, unsigned fbo, SceneRenderInfo* info = nullptr);
    // عرض Game بأول كاميرا نشطة. يعيد false (ويمسح الشاشة) إن لم توجد كاميرا.
    bool renderGame(Scene& scene, int w, int h, unsigned fbo, SceneRenderInfo* info = nullptr);

private:
    struct Resolver;
    bool renderWith(Scene& scene, RenderFrame& frame, bool defaultLight, int w, int h, unsigned fbo, SceneRenderInfo* info);
    GlRenderer& gl_;
    Project* project_ = nullptr;
    std::unique_ptr<Resolver> res_;
};

}  // namespace hind
