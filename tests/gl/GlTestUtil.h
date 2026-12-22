#pragma once
// سياق EGL بلا شاشة (Mesa/llvmpipe على الحاسوب) + أدوات اختبار العرض.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <cstdio>
#include <vector>

#include "hind/Math.h"
#include "hind/import/MeshData.h"
#include "hind/render/GlRenderer.h"
#include "hind/render/PbrRef.h"
#include "hind/render/RenderMath.h"

struct GlTestCtx {
    EGLDisplay d = EGL_NO_DISPLAY; EGLSurface s = EGL_NO_SURFACE; EGLContext c = EGL_NO_CONTEXT;
    bool ok = false; std::string info;
    GlTestCtx() {
        auto gpd = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
        d = gpd ? gpd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : eglGetDisplay(EGL_DEFAULT_DISPLAY);
        EGLint maj, min; if (d == EGL_NO_DISPLAY || !eglInitialize(d, &maj, &min)) { info = "no EGL display"; return; }
        eglBindAPI(EGL_OPENGL_ES_API);
        EGLint ca[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
                       EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE};
        EGLConfig cfg; EGLint n = 0;
        if (!eglChooseConfig(d, ca, &cfg, 1, &n) || !n) { info = "no ES3 config"; return; }
        EGLint pa[] = {EGL_WIDTH, 128, EGL_HEIGHT, 128, EGL_NONE};
        s = eglCreatePbufferSurface(d, cfg, pa);
        EGLint xa[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, xa);
        if (s == EGL_NO_SURFACE || c == EGL_NO_CONTEXT || !eglMakeCurrent(d, s, s, c)) { info = "no context"; return; }
        ok = true; info = (const char*)glGetString(GL_RENDERER);
    }
    ~GlTestCtx() {
        if (d != EGL_NO_DISPLAY) { eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (c != EGL_NO_CONTEXT) eglDestroyContext(d, c); if (s != EGL_NO_SURFACE) eglDestroySurface(d, s); eglTerminate(d); }
    }
};
// سياق واحد مشترك لكل الاختبارات
inline GlTestCtx& glCtx() { static GlTestCtx c; return c; }

// مربع في المستوى XY ينظر نحو +z؛ flip يعكس ترتيب الرؤوس (وجه خلفي)
inline hind::MeshData makeQuad(float h, bool flip = false) {
    hind::MeshData m;
    m.positions = {-h, -h, 0, h, -h, 0, h, h, 0, -h, h, 0};
    m.normals = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
    m.uvs = {0, 0, 1, 0, 1, 1, 0, 1};
    m.indices = flip ? std::vector<uint32_t>{0, 2, 1, 0, 3, 2} : std::vector<uint32_t>{0, 1, 2, 0, 2, 3};
    return m;
}
inline hind::MeshData makeBox(float h) {
    hind::MeshData m;
    struct F { float n[3], u[3], v[3]; } faces[6] = {
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}}, {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}}};
    for (auto& f : faces) {
        uint32_t b = (uint32_t)m.vertexCount();
        for (int i = 0; i < 4; ++i) {
            float su = (i == 1 || i == 2) ? 1.f : -1.f, sv = (i >= 2) ? 1.f : -1.f;
            for (int k = 0; k < 3; ++k) { m.positions.push_back(h * (f.n[k] + su * f.u[k] + sv * f.v[k])); m.normals.push_back(f.n[k]); }
            m.uvs.push_back(i == 1 || i == 2); m.uvs.push_back(i >= 2);
        }
        for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(b + i);
    }
    return m;
}
inline hind::Vec3 pxCol(const std::vector<uint8_t>& px, int w, int x, int y) {
    const uint8_t* p = &px[(size_t)(y * w + x) * 4]; return {p[0] / 255.f, p[1] / 255.f, p[2] / 255.f};
}
inline std::vector<uint8_t> readPixels(int w, int h) {
    std::vector<uint8_t> px((size_t)w * h * 4); glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data()); return px;
}
// ما يتوقعه الـshader بعد التظليل: ACES ثم sRGB
inline hind::Vec3 display(const hind::Vec3& lin) {
    return {hind::pbr::linearToSrgb(hind::pbr::acesTonemap(lin.x)), hind::pbr::linearToSrgb(hind::pbr::acesTonemap(lin.y)),
            hind::pbr::linearToSrgb(hind::pbr::acesTonemap(lin.z))};
}
inline bool near3(const hind::Vec3& a, const hind::Vec3& b, float tol = 3.0f / 255.0f) {
    return std::fabs(a.x - b.x) <= tol && std::fabs(a.y - b.y) <= tol && std::fabs(a.z - b.z) <= tol;
}
inline void dump(const char* what, const hind::Vec3& got, const hind::Vec3& want) {
    std::printf("    %s got(%.3f %.3f %.3f) want(%.3f %.3f %.3f)\n", what, got.x, got.y, got.z, want.x, want.y, want.z);
}
