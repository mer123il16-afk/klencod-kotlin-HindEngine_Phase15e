#include "hind/render/SceneRenderer.h"

#include <fstream>
#include <sstream>

#include "hind/editor/EditorCamera.h"
#include "hind/render/Builtin.h"
#include "hind/render/ImageDecode.h"
#include "hind/render/Material.h"
#include "hind/render/RenderScene.h"

namespace hind {

struct SceneRenderer::Resolver : RenderResolver {
    GlRenderer& gl;
    Project* project = nullptr;
    std::unordered_map<Guid, uint32_t> meshes;      // 0 = فشل (يُخزَّن لتجنب إعادة المحاولة كل إطار)
    std::unordered_map<Guid, uint32_t> textures;
    struct Mat { bool ok = false; RenderMaterial rm; };
    std::unordered_map<Guid, Mat> mats;
    std::vector<std::string> warnings;

    explicit Resolver(GlRenderer& g) : gl(g) {}

    void clear() {
        for (auto& kv : meshes) if (kv.second) gl.destroyMesh(kv.second);
        for (auto& kv : textures) if (kv.second) gl.destroyTexture(kv.second);
        meshes.clear(); textures.clear(); mats.clear(); warnings.clear();
    }

    uint32_t resolveMesh(const Guid& g) override {
        auto it = meshes.find(g);
        if (it != meshes.end()) return it->second;
        uint32_t id = 0;
        BuiltinMesh kind;
        if (isBuiltinMeshGuid(g, &kind)) {
            id = gl.createMesh(makeBuiltinMesh(kind));
        } else if (project) {
            const AssetRecord* rec = project->assets().findByGuid(g);
            if (rec) {
                auto p0 = project->root() / "Library" / "Converted" / (g.toString() + "_0.hmesh");
                std::error_code ec;
                if (std::filesystem::exists(p0, ec)) {
                    MeshData m; Result r = readHmesh(p0, m);
                    std::string err;
                    if (!r) warnings.push_back("الشبكة " + rec->path + ": " + r.error);
                    else if (!(id = gl.createMesh(m, &err))) warnings.push_back("الشبكة " + rec->path + ": " + err);
                    if (id && std::filesystem::exists(project->root() / "Library" / "Converted" / (g.toString() + "_1.hmesh"), ec))
                        warnings.push_back("النموذج " + rec->path + " يحوي أكثر من شبكة؛ تُعرض الشبكة الأولى فقط (دعم النماذج متعددة الأجزاء قادم)");
                } else {
                    warnings.push_back("النموذج " + rec->path + " لم يُحوَّل بعد (أعد الاستيراد)");
                }
            }
        }
        meshes[g] = id;
        return id;
    }

    uint32_t resolveTexture(const Guid& g, const std::string& matName) {
        auto it = textures.find(g);
        if (it != textures.end()) return it->second;
        uint32_t id = 0;
        const AssetRecord* rec = project ? project->assets().findByGuid(g) : nullptr;
        if (!rec) {
            warnings.push_back("الخامة " + matName + ": ملف الصورة غير موجود");
        } else {
            ImageRGBA img; std::string err;
            if (!decodeImageFile(project->root() / rec->path, img, &err)) warnings.push_back("الصورة " + rec->path + ": " + err);
            else if (!(id = gl.createTexture(img.rgba.data(), img.w, img.h, true, true))) warnings.push_back("الصورة " + rec->path + ": فشل رفعها إلى GPU");
        }
        textures[g] = id;
        return id;
    }

    bool resolveMaterial(const Guid& g, RenderMaterial& out) override {
        auto it = mats.find(g);
        if (it == mats.end()) {
            Mat m;
            const AssetRecord* rec = project ? project->assets().findByGuid(g) : nullptr;
            if (rec) {
                std::error_code ec;
                auto path = project->root() / rec->path;
                auto sz = std::filesystem::file_size(path, ec);
                if (ec || sz > 4u * 1024 * 1024) {
                    warnings.push_back("الخامة " + rec->path + ": تعذّرت القراءة أو الحجم كبير");
                } else {
                    std::ifstream f(path, std::ios::binary);
                    std::stringstream ss; ss << f.rdbuf();
                    Json j; std::string err; MaterialDesc d;
                    if (!Json::parse(ss.str(), j, &err)) warnings.push_back("الخامة " + rec->path + ": JSON غير صالح");
                    else if (!parseMaterial(j, d, &err)) warnings.push_back("الخامة " + rec->path + ": " + err);
                    else {
                        m.ok = true; m.rm = d.render;
                        if (d.cutout) warnings.push_back("الخامة " + rec->path + ": وضع cutout غير مدعوم بعد؛ تُرسم معتمة");
                        if (!d.baseColorTexture.isNull()) m.rm.baseColorTexture = resolveTexture(d.baseColorTexture, rec->path);
                    }
                }
            }
            it = mats.emplace(g, m).first;
        }
        if (!it->second.ok) return false;
        out = it->second.rm;
        return true;
    }
};

SceneRenderer::SceneRenderer(GlRenderer& gl) : gl_(gl), res_(new Resolver(gl)) {}
SceneRenderer::~SceneRenderer() { if (res_) res_->clear(); }

void SceneRenderer::setProject(Project* p) { clearCache(); project_ = p; res_->project = p; }
void SceneRenderer::clearCache() { res_->clear(); }

bool SceneRenderer::renderWith(Scene& scene, RenderFrame& frame, bool defaultLight, int w, int h, unsigned fbo, SceneRenderInfo* info) {
    res_->warnings.clear();
    ExtractResult x = extractRenderScene(scene, *res_);
    frame.lights = x.lights;
    if (frame.lights.empty() && defaultLight) {
        RenderLight l; l.kind = RenderLight::Directional; l.direction = Vec3(-0.4f, -1.0f, -0.3f).normalized(); l.intensity = 2.5f;
        frame.lights.push_back(l);
    }
    frame.ambient = gameAmbient();
    RenderStats st = gl_.render(frame, x.objects, w, h, fbo);
    if (info) {
        info->stats = st; info->objects = (int)x.objects.size(); info->lights = (int)frame.lights.size(); info->missingMeshes = x.missingMeshes;
        info->warnings = res_->warnings;
        info->warnings.insert(info->warnings.end(), x.warnings.begin(), x.warnings.end());
    }
    return true;
}

bool SceneRenderer::renderEditor(Scene& scene, const EditorCamera& cam, int w, int h, unsigned fbo, SceneRenderInfo* info) {
    if (!gl_.ready() || w <= 0 || h <= 0) { if (info) info->error = "العارض غير جاهز"; return false; }
    RenderFrame f; f.clear[0] = 0.16f; f.clear[1] = 0.16f; f.clear[2] = 0.18f; f.clear[3] = 1;
    buildEditorFrame(cam, (float)w / (float)h, f);
    return renderWith(scene, f, true, w, h, fbo, info);
}

bool SceneRenderer::renderGame(Scene& scene, int w, int h, unsigned fbo, SceneRenderInfo* info) {
    if (!gl_.ready() || w <= 0 || h <= 0) { if (info) info->error = "العارض غير جاهز"; return false; }
    RenderFrame f; f.clear[0] = 0.19f; f.clear[1] = 0.30f; f.clear[2] = 0.47f; f.clear[3] = 1;
    if (!buildCameraFrame(scene, (float)w / (float)h, f)) {
        f.clear[0] = f.clear[1] = f.clear[2] = 0.05f;
        gl_.render(f, {}, w, h, fbo);
        if (info) info->error = "لا توجد كاميرا نشطة في المشهد";
        return false;
    }
    return renderWith(scene, f, false, w, h, fbo, info);
}

}  // namespace hind
