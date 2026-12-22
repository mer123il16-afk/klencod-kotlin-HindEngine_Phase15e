#include "hind/render/GlRenderer.h"

#include <GLES3/gl3.h>

#include <algorithm>
#include <cmath>

#include "hind/render/Frustum.h"
#include "hind/render/RenderMath.h"

namespace hind {

// ---------------- shaders (GLSL ES 3.00) ----------------
// المعادلات هنا مطابقة لـ hind/render/PbrRef.h (المرجع الذي تقارن به الاختبارات).
static const char* kMainVS = R"GLSL(#version 300 es
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
uniform mat4 uModel;
uniform mat4 uViewProj;
uniform mat3 uNormalMat;
out vec3 vWorld;
out vec3 vNormal;
out vec2 vUV;
void main() {
    vec4 w = uModel * vec4(aPos, 1.0);
    vWorld = w.xyz;
    vNormal = uNormalMat * aNormal;
    vUV = aUV;
    gl_Position = uViewProj * w;
}
)GLSL";

static const char* kMainFS = R"GLSL(#version 300 es
precision highp float;
precision highp sampler2DShadow;
in vec3 vWorld;
in vec3 vNormal;
in vec2 vUV;
out vec4 outColor;

uniform vec4 uBase;
uniform float uMetal;
uniform float uRough;
uniform vec3 uEmission;
uniform sampler2D uTex;
uniform vec3 uCam;
uniform vec3 uAmbient;
uniform int uLightCount;
uniform vec4 uLPos[4];     // xyz موضع، w نوع (0 اتجاهي،1 نقطي،2 مخروطي)
uniform vec4 uLDir[4];     // xyz اتجاه انتشار الضوء
uniform vec4 uLColor[4];   // rgb لون*شدة، w مدى
uniform vec2 uLSpot[4];    // cos(النصف الخارجي)، cos(النصف الداخلي)
uniform int uShadowLight;  // فهرس الضوء ذي الظل أو -1
uniform mat4 uLightVP;
uniform sampler2DShadow uShadowMap;
uniform float uShadowBias;
uniform float uNormalBias;
uniform float uShadowTexel;  // حجم texel بالمقياس [0..1]
uniform int uReceive;
uniform int uDoubleSided;

const float PI = 3.14159265358979323846;
const float MIN_ROUGH = 0.045;

float ggx(float NdotH, float rough) {
    float r = max(rough, MIN_ROUGH);
    float a = r * r, a2 = a * a;
    float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}
float smithG(float NdotV, float NdotL, float rough) {
    float r = max(rough, MIN_ROUGH) + 1.0;
    float k = r * r / 8.0;
    return (NdotV / (NdotV * (1.0 - k) + k)) * (NdotL / (NdotL * (1.0 - k) + k));
}
vec3 fresnel(float c, vec3 F0) { return F0 + (1.0 - F0) * pow(clamp(1.0 - c, 0.0, 1.0), 5.0); }

float shadowFactor(vec3 N) {
    vec4 sp = uLightVP * vec4(vWorld + N * uNormalBias, 1.0);
    vec3 p = sp.xyz / sp.w * 0.5 + 0.5;
    if (p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0 || p.z > 1.0) return 1.0;
    float sum = 0.0;
    for (int i = -1; i <= 1; ++i)
        for (int j = -1; j <= 1; ++j)
            sum += texture(uShadowMap, vec3(p.xy + vec2(float(i), float(j)) * uShadowTexel, p.z - uShadowBias));
    return sum / 9.0;
}

void main() {
    vec4 tex = texture(uTex, vUV);
    vec3 base = uBase.rgb * tex.rgb;
    float alpha = uBase.a * tex.a;
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing && uDoubleSided == 1) N = -N;
    vec3 V = normalize(uCam - vWorld);
    vec3 F0 = mix(vec3(0.04), base, uMetal);
    vec3 col = uAmbient * base + uEmission;
    for (int i = 0; i < 4; ++i) {
        if (i >= uLightCount) break;
        float kind = uLPos[i].w;
        vec3 L; float att = 1.0;
        if (kind < 0.5) {
            L = -normalize(uLDir[i].xyz);
        } else {
            vec3 d = uLPos[i].xyz - vWorld;
            float dist = length(d);
            L = d / max(dist, 1e-5);
            float x = dist / max(uLColor[i].w, 1e-4);
            float win = clamp(1.0 - x * x * x * x, 0.0, 1.0);
            att = win * win / max(dist * dist, 0.01);
            if (kind > 1.5) {
                float cd = dot(-L, normalize(uLDir[i].xyz));
                att *= smoothstep(uLSpot[i].x, uLSpot[i].y, cd);
            }
        }
        float NdotL = dot(N, L);
        if (NdotL <= 0.0 || att <= 0.0) continue;
        float NdotV = max(dot(N, V), 1e-4);
        vec3 H = normalize(V + L);
        float NdotH = max(dot(N, H), 0.0), HdotV = max(dot(H, V), 0.0);
        vec3 F = fresnel(HdotV, F0);
        float D = ggx(NdotH, uRough), G = smithG(NdotV, NdotL, uRough);
        vec3 spec = F * (D * G / (4.0 * NdotV * NdotL + 1e-4));
        vec3 kD = (1.0 - F) * (1.0 - uMetal);
        vec3 radiance = uLColor[i].rgb * att;
        float sh = 1.0;
        if (i == uShadowLight && uReceive == 1) sh = shadowFactor(N);
        col += (kD * base / PI + spec) * radiance * NdotL * sh;
    }
    // ACES (Narkowicz) ثم sRGB يدوياً (الإطار الافتراضي ليس sRGB)
    col = max(col, vec3(0.0));
    col = clamp((col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14), 0.0, 1.0);
    vec3 lo = col * 12.92;
    vec3 hi = 1.055 * pow(col, vec3(1.0 / 2.4)) - 0.055;
    col = mix(hi, lo, vec3(lessThanEqual(col, vec3(0.0031308))));
    outColor = vec4(col, alpha);
}
)GLSL";

static const char* kDepthVS = R"GLSL(#version 300 es
layout(location=0) in vec3 aPos;
uniform mat4 uModel;
uniform mat4 uLightVP;
void main() { gl_Position = uLightVP * uModel * vec4(aPos, 1.0); }
)GLSL";
static const char* kDepthFS = R"GLSL(#version 300 es
precision highp float;
layout(location=0) out vec4 o;
void main() { o = vec4(0.0); }
)GLSL";

namespace {
enum U {
    uModel, uViewProj, uNormalMat, uBase, uMetal, uRough, uEmission, uTex, uCam, uAmbient, uLightCount,
    uLPos, uLDir, uLColor, uLSpot, uShadowLight, uLightVP, uShadowMap, uShadowBias, uNormalBias, uShadowTexel,
    uReceive, uDoubleSided, kUCount
};
const char* kUNames[kUCount] = {"uModel", "uViewProj", "uNormalMat", "uBase", "uMetal", "uRough", "uEmission", "uTex", "uCam",
                                "uAmbient", "uLightCount", "uLPos", "uLDir", "uLColor", "uLSpot", "uShadowLight", "uLightVP",
                                "uShadowMap", "uShadowBias", "uNormalBias", "uShadowTexel", "uReceive", "uDoubleSided"};

unsigned compile(unsigned type, const char* src, std::string* err) {
    unsigned s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    int ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {0}; glGetShaderInfoLog(s, sizeof log - 1, nullptr, log);
        if (err) *err = std::string("فشل ترجمة الـshader: ") + log;
        glDeleteShader(s); return 0;
    }
    return s;
}
unsigned link(const char* vs, const char* fs, std::string* err) {
    unsigned v = compile(GL_VERTEX_SHADER, vs, err); if (!v) return 0;
    unsigned f = compile(GL_FRAGMENT_SHADER, fs, err); if (!f) { glDeleteShader(v); return 0; }
    unsigned p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    int ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = {0}; glGetProgramInfoLog(p, sizeof log - 1, nullptr, log);
        if (err) *err = std::string("فشل ربط البرنامج: ") + log;
        glDeleteProgram(p); return 0;
    }
    return p;
}
void worldAabb(const Mat4& w, const Vec3& mn, const Vec3& mx, Vec3& outMn, Vec3& outMx) {
    bool first = true;
    for (int i = 0; i < 8; ++i) {
        Vec3 c((i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z);
        Vec3 p = w.transformPoint(c);
        if (first) { outMn = outMx = p; first = false; }
        else {
            outMn = {std::fmin(outMn.x, p.x), std::fmin(outMn.y, p.y), std::fmin(outMn.z, p.z)};
            outMx = {std::fmax(outMx.x, p.x), std::fmax(outMx.y, p.y), std::fmax(outMx.z, p.z)};
        }
    }
}
float det3(const Mat4& w) {
    const float* a = w.m;
    return a[0] * (a[5] * a[10] - a[9] * a[6]) + a[4] * (a[9] * a[2] - a[1] * a[10]) + a[8] * (a[1] * a[6] - a[5] * a[2]);
}
bool finiteMat(const Mat4& m) { for (float v : m.m) if (!std::isfinite(v)) return false; return true; }
}  // namespace

GlRenderer::~GlRenderer() { shutdown(); }

bool GlRenderer::init(std::string* err) {
    if (ready_) return true;
    std::string e;
    const char* ver = (const char*)glGetString(GL_VERSION);
    if (!ver) { err_ = "لا يوجد سياق OpenGL ES نشط"; if (err) *err = err_; return false; }
    int major = 0; glGetIntegerv(GL_MAJOR_VERSION, &major);
    if (glGetError() != GL_NO_ERROR || major < 3) {
        err_ = std::string("الجهاز لا يدعم OpenGL ES 3.0 (الإصدار: ") + ver + ")";
        if (err) *err = err_;
        return false;
    }
    mainProg_ = link(kMainVS, kMainFS, &e);
    if (!mainProg_) { err_ = e; if (err) *err = e; return false; }
    depthProg_ = link(kDepthVS, kDepthFS, &e);
    if (!depthProg_) { err_ = e; if (err) *err = e; shutdown(); return false; }
    for (int i = 0; i < kUCount; ++i) uloc_[i] = glGetUniformLocation(mainProg_, kUNames[i]);
    depthLoc_[0] = glGetUniformLocation(depthProg_, "uModel");
    depthLoc_[1] = glGetUniformLocation(depthProg_, "uLightVP");
    const unsigned char white[4] = {255, 255, 255, 255};
    glGenTextures(1, &whiteTex_);
    glBindTexture(GL_TEXTURE_2D, whiteTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    ready_ = true;
    return true;
}

void GlRenderer::shutdown() {
    for (auto& kv : meshes_) { glDeleteVertexArrays(1, &kv.second.vao); glDeleteBuffers(1, &kv.second.vbo); glDeleteBuffers(1, &kv.second.ibo); }
    meshes_.clear();
    for (auto& kv : textures_) glDeleteTextures(1, &kv.second);
    textures_.clear();
    if (mainProg_) glDeleteProgram(mainProg_);
    if (depthProg_) glDeleteProgram(depthProg_);
    if (shadowFbo_) glDeleteFramebuffers(1, &shadowFbo_);
    if (shadowTex_) glDeleteTextures(1, &shadowTex_);
    if (whiteTex_) glDeleteTextures(1, &whiteTex_);
    mainProg_ = depthProg_ = shadowFbo_ = shadowTex_ = whiteTex_ = 0;
    shadowSize_ = 0;
    ready_ = false;
}

uint32_t GlRenderer::createMesh(const MeshData& in, std::string* err) {
    auto fail = [&](const std::string& m) -> uint32_t { err_ = m; if (err) *err = m; return 0; };
    if (!ready_) return fail("العارض غير مهيأ");
    if (in.vertexCount() == 0 || in.indices.empty()) return fail("الشبكة فارغة");
    MeshData m = in;
    std::string verr;
    if (!m.validate(&verr)) return fail("شبكة غير صالحة: " + verr);
    if (m.normals.empty()) m.generateFlatNormalsIfMissing();
    size_t n = m.vertexCount();
    std::vector<float> vb(n * 8, 0.0f);
    for (size_t i = 0; i < n; ++i) {
        for (int k = 0; k < 3; ++k) vb[i * 8 + k] = m.positions[i * 3 + k];
        for (int k = 0; k < 3; ++k) vb[i * 8 + 3 + k] = m.normals.size() == m.positions.size() ? m.normals[i * 3 + k] : 0.0f;
        if (m.uvs.size() == n * 2) { vb[i * 8 + 6] = m.uvs[i * 2]; vb[i * 8 + 7] = m.uvs[i * 2 + 1]; }
    }
    GpuMesh g;
    m.computeBounds(g.bmin, g.bmax);
    g.indexCount = (int)m.indices.size();
    glGenVertexArrays(1, &g.vao); glGenBuffers(1, &g.vbo); glGenBuffers(1, &g.ibo);
    glBindVertexArray(g.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vb.size() * sizeof(float)), vb.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(m.indices.size() * sizeof(uint32_t)), m.indices.data(), GL_STATIC_DRAW);
    for (int a = 0; a < 3; ++a) {
        glEnableVertexAttribArray(a);
        int comps = a == 2 ? 2 : 3;
        glVertexAttribPointer(a, comps, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (const void*)(uintptr_t)(sizeof(float) * (a == 0 ? 0 : a == 1 ? 3 : 6)));
    }
    glBindVertexArray(0);
    if (glGetError() != GL_NO_ERROR) {
        glDeleteVertexArrays(1, &g.vao);
        glDeleteBuffers(1, &g.vbo);
        glDeleteBuffers(1, &g.ibo);
        return fail("فشل رفع الشبكة إلى GPU (ذاكرة غير كافية؟)");
    }
    uint32_t id = nextId_++;
    meshes_[id] = g;
    return id;
}

void GlRenderer::destroyMesh(uint32_t id) {
    auto it = meshes_.find(id);
    if (it == meshes_.end()) return;
    glDeleteVertexArrays(1, &it->second.vao); glDeleteBuffers(1, &it->second.vbo); glDeleteBuffers(1, &it->second.ibo);
    meshes_.erase(it);
}

uint32_t GlRenderer::createTexture(const uint8_t* rgba, int w, int h, bool srgb, bool mips) {
    if (!ready_ || !rgba || w <= 0 || h <= 0 || w > 16384 || h > 16384) return 0;
    unsigned t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (mips) glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    if (glGetError() != GL_NO_ERROR) { glDeleteTextures(1, &t); return 0; }
    uint32_t id = nextId_++;
    textures_[id] = t;
    return id;
}

void GlRenderer::destroyTexture(uint32_t id) {
    auto it = textures_.find(id);
    if (it == textures_.end()) return;
    glDeleteTextures(1, &it->second);
    textures_.erase(it);
}

RenderStats GlRenderer::render(const RenderFrame& frame, const std::vector<RenderObject>& objects, int w, int h, unsigned targetFbo) {
    RenderStats st;
    if (!ready_ || w <= 0 || h <= 0) return st;
    st.submitted = (int)objects.size();
    Mat4 vp = frame.proj * frame.view;
    Frustum fr = Frustum::fromViewProj(vp);

    struct Item { const RenderObject* o; const GpuMesh* g; float dist; Vec3 mn, mx; bool transparent; };
    std::vector<Item> opaque, trans, casters;
    for (const RenderObject& o : objects) {
        auto it = meshes_.find(o.mesh);
        if (it == meshes_.end() || !finiteMat(o.world)) { ++st.culled; continue; }
        Item item{&o, &it->second, 0, {}, {}, o.material.alpha < 0.999f};
        worldAabb(o.world, it->second.bmin, it->second.bmax, item.mn, item.mx);
        if (!fr.intersectsAabb(item.mn, item.mx)) { ++st.culled; continue; }
        Vec3 c = (item.mn + item.mx) * 0.5f;
        item.dist = (c - frame.cameraPos).length();
        if (o.castShadows) casters.push_back(item);
        if (o.shadowOnly) continue;
        (item.transparent ? trans : opaque).push_back(item);
    }
    std::sort(opaque.begin(), opaque.end(), [](const Item& a, const Item& b) { return a.dist < b.dist; });
    std::sort(trans.begin(), trans.end(), [](const Item& a, const Item& b) { return a.dist > b.dist; });
    st.opaque = (int)opaque.size(); st.transparent = (int)trans.size(); st.drawn = st.opaque + st.transparent;

    int lightCount = std::min<int>((int)frame.lights.size(), kMaxLights);
    st.lightsUsed = lightCount;
    int shadowLight = -1;
    for (int i = 0; i < lightCount; ++i)
        if (frame.lights[i].kind == RenderLight::Directional && frame.lights[i].castShadows) { shadowLight = i; break; }

    Mat4 lightVP;
    int smap = std::min(std::max(frame.shadowMapSize, 256), 4096);
    bool doShadow = shadowLight >= 0 && !casters.empty();
    if (doShadow) {
        std::vector<Vec3> pts;
        for (auto* list : {&opaque, &trans, &casters})
            for (const Item& it : *list)
                for (int i = 0; i < 8; ++i) pts.emplace_back((i & 1) ? it.mx.x : it.mn.x, (i & 2) ? it.mx.y : it.mn.y, (i & 4) ? it.mx.z : it.mn.z);
        lightVP = rmath::fitDirectionalShadow(frame.lights[shadowLight].direction, pts.data(), (int)pts.size(), smap);
        if (shadowSize_ != smap || !shadowFbo_) {
            if (shadowFbo_) glDeleteFramebuffers(1, &shadowFbo_);
            if (shadowTex_) glDeleteTextures(1, &shadowTex_);
            glGenTextures(1, &shadowTex_);
            glBindTexture(GL_TEXTURE_2D, shadowTex_);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, smap, smap, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
            glGenFramebuffers(1, &shadowFbo_);
            glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex_, 0);
            GLenum none = GL_NONE; glDrawBuffers(1, &none); glReadBuffer(GL_NONE);
            shadowSize_ = smap;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            doShadow = false; err_ = "فشل إنشاء خريطة الظل";
        } else {
            glViewport(0, 0, smap, smap);
            glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
            glClearDepthf(1.0f); glClear(GL_DEPTH_BUFFER_BIT);
            glUseProgram(depthProg_);
            glUniformMatrix4fv(depthLoc_[1], 1, GL_FALSE, lightVP.m);
            for (const Item& it : casters) {
                glUniformMatrix4fv(depthLoc_[0], 1, GL_FALSE, it.o->world.m);
                glBindVertexArray(it.g->vao);
                glDrawElements(GL_TRIANGLES, it.g->indexCount, GL_UNSIGNED_INT, nullptr);
                ++st.shadowCasters;
            }
            st.shadowPass = true;
        }
    }

    // ---- المرور الرئيسي ----
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(frame.clear[0], frame.clear[1], frame.clear[2], frame.clear[3]);
    glClearDepthf(1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL);
    glUseProgram(mainProg_);
    glUniformMatrix4fv(uloc_[uViewProj], 1, GL_FALSE, vp.m);
    glUniform3f(uloc_[uCam], frame.cameraPos.x, frame.cameraPos.y, frame.cameraPos.z);
    glUniform3f(uloc_[uAmbient], frame.ambient.x, frame.ambient.y, frame.ambient.z);
    float lpos[16] = {0}, ldir[16] = {0}, lcol[16] = {0}, lspot[8] = {0};
    for (int i = 0; i < lightCount; ++i) {
        const RenderLight& l = frame.lights[i];
        lpos[i * 4 + 0] = l.position.x; lpos[i * 4 + 1] = l.position.y; lpos[i * 4 + 2] = l.position.z; lpos[i * 4 + 3] = (float)l.kind;
        Vec3 d = l.direction.normalized();
        ldir[i * 4 + 0] = d.x; ldir[i * 4 + 1] = d.y; ldir[i * 4 + 2] = d.z;
        lcol[i * 4 + 0] = l.color.x * l.intensity; lcol[i * 4 + 1] = l.color.y * l.intensity; lcol[i * 4 + 2] = l.color.z * l.intensity;
        lcol[i * 4 + 3] = std::fmax(l.range, 1e-3f);
        float half = std::fmin(std::fmax(l.spotAngleDeg, 1.0f), 179.0f) * 0.5f * kDeg2Rad;
        lspot[i * 2 + 0] = std::cos(half); lspot[i * 2 + 1] = std::cos(half * 0.8f);
    }
    glUniform1i(uloc_[uLightCount], lightCount);
    glUniform4fv(uloc_[uLPos], 4, lpos); glUniform4fv(uloc_[uLDir], 4, ldir);
    glUniform4fv(uloc_[uLColor], 4, lcol); glUniform2fv(uloc_[uLSpot], 4, lspot);
    glUniform1i(uloc_[uShadowLight], doShadow ? shadowLight : -1);
    glUniformMatrix4fv(uloc_[uLightVP], 1, GL_FALSE, lightVP.m);
    float texelWorld = 0.0f;
    if (doShadow) {  // عرض صندوق الظل بالعالم = 2 / طول الصف الأول (مستقل عن اتجاه الضوء)
        float rl = std::sqrt(lightVP.m[0] * lightVP.m[0] + lightVP.m[4] * lightVP.m[4] + lightVP.m[8] * lightVP.m[8]);
        float width = rl > 1e-12f ? 2.0f / rl : 1.0f;
        texelWorld = width / (float)smap;
    }
    glUniform1f(uloc_[uShadowBias], 0.0015f);
    glUniform1f(uloc_[uNormalBias], texelWorld * 1.5f);
    glUniform1f(uloc_[uShadowTexel], 1.0f / (float)std::max(smap, 1));
    glUniform1i(uloc_[uTex], 0);
    glUniform1i(uloc_[uShadowMap], 1);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, doShadow ? shadowTex_ : whiteTex_);
    // sampler2DShadow على نسيج غير عمق غير معرّف؛ نربط نسيج الظل دائماً عند وجوده، وإلا نتجنب القراءة عبر uShadowLight=-1
    glActiveTexture(GL_TEXTURE0);

    auto drawList = [&](const std::vector<Item>& list, bool blend) {
        if (blend) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); }
        else { glDisable(GL_BLEND); glDepthMask(GL_TRUE); }
        for (const Item& it : list) {
            const RenderMaterial& mt = it.o->material;
            glUniformMatrix4fv(uloc_[uModel], 1, GL_FALSE, it.o->world.m);
            float nm[9]; rmath::normalMatrix(it.o->world, nm);
            glUniformMatrix3fv(uloc_[uNormalMat], 1, GL_FALSE, nm);
            glUniform4f(uloc_[uBase], mt.baseColor.x, mt.baseColor.y, mt.baseColor.z, std::fmin(std::fmax(mt.alpha, 0.0f), 1.0f));
            glUniform1f(uloc_[uMetal], std::fmin(std::fmax(mt.metallic, 0.0f), 1.0f));
            glUniform1f(uloc_[uRough], std::fmin(std::fmax(mt.roughness, 0.0f), 1.0f));
            glUniform3f(uloc_[uEmission], mt.emission.x, mt.emission.y, mt.emission.z);
            glUniform1i(uloc_[uReceive], it.o->receiveShadows ? 1 : 0);
            glUniform1i(uloc_[uDoubleSided], mt.doubleSided ? 1 : 0);
            auto tx = textures_.find(mt.baseColorTexture);
            glBindTexture(GL_TEXTURE_2D, tx != textures_.end() ? tx->second : whiteTex_);
            if (mt.doubleSided) glDisable(GL_CULL_FACE);
            else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(det3(it.o->world) < 0 ? GL_CW : GL_CCW); }
            glBindVertexArray(it.g->vao);
            glDrawElements(GL_TRIANGLES, it.g->indexCount, GL_UNSIGNED_INT, nullptr);
        }
    };
    drawList(opaque, false);
    drawList(trans, true);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND); glFrontFace(GL_CCW);
    glBindVertexArray(0);
    return st;
}

}  // namespace hind
