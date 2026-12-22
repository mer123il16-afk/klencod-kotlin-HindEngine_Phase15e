#pragma once
// عارض OpenGL ES 3.0 (PBR metallic-roughness). لا يعتمد على Android: يعمل على أي سياق GLES3
// (على الجهاز عبر GLSurfaceView، وعلى الحاسوب عبر EGL/Mesa في الاختبارات).
// يجب استدعاء كل الدوال من الخيط الذي يملك سياق GL.
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "hind/Math.h"
#include "hind/import/MeshData.h"
#include "hind/render/RenderTypes.h"

namespace hind {

struct RenderStats {
    int submitted = 0, culled = 0, drawn = 0, opaque = 0, transparent = 0, shadowCasters = 0, lightsUsed = 0;
    bool shadowPass = false;
};

class GlRenderer {
public:
    static constexpr int kMaxLights = 4;

    GlRenderer() = default;
    ~GlRenderer();
    GlRenderer(const GlRenderer&) = delete;
    GlRenderer& operator=(const GlRenderer&) = delete;

    bool init(std::string* err);  // يبني الـshaders؛ يفشل برسالة مفهومة إن لم يدعم الجهاز GLES3
    void shutdown();
    bool ready() const { return ready_; }

    uint32_t createMesh(const MeshData& m, std::string* err = nullptr);  // 0 عند الفشل
    void destroyMesh(uint32_t id);
    // RGBA8؛ srgb=true للألوان (يُفك التشفير عند العينة)
    uint32_t createTexture(const uint8_t* rgba, int w, int h, bool srgb, bool mips = true);
    void destroyTexture(uint32_t id);

    // يرسم إلى targetFbo (0 = الإطار الافتراضي). المنفذ (0,0,w,h).
    RenderStats render(const RenderFrame& frame, const std::vector<RenderObject>& objects, int w, int h,
                       unsigned targetFbo = 0);

    const std::string& lastError() const { return err_; }
    size_t meshCount() const { return meshes_.size(); }

private:
    struct GpuMesh { unsigned vao = 0, vbo = 0, ibo = 0; int indexCount = 0; Vec3 bmin, bmax; };
    bool ready_ = false;
    std::string err_;
    uint32_t nextId_ = 1;
    std::unordered_map<uint32_t, GpuMesh> meshes_;
    std::unordered_map<uint32_t, unsigned> textures_;
    unsigned mainProg_ = 0, depthProg_ = 0;
    unsigned shadowFbo_ = 0, shadowTex_ = 0;
    int shadowSize_ = 0;
    unsigned whiteTex_ = 0;
    int uloc_[40] = {0};   // مواقع الـuniforms للبرنامج الرئيسي
    int depthLoc_[2] = {0};
};

}  // namespace hind
