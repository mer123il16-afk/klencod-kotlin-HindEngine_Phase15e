#include <jni.h>

#include <android/log.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "hind/EngineSession.h"
#include "hind/Log.h"
#include "hind/Version.h"
#include "hind/editor/EditorApi.h"
#include "hind/render/GlRenderer.h"
#include "hind/render/SceneRenderer.h"

// جسر JNI رفيع: كل المنطق في EngineSession/EditorApi (مختبر على الحاسوب).
namespace {
std::mutex g_mutex;
hind::EngineSession g_session;
// EditorApi واحد دائم: يحمل حالة جلسة Play وImportManager بين الاستدعاءات (إنشاؤه لكل استدعاء كان يمسح الحالة).
hind::EditorApi g_api{g_session};
// العارض: يُستدعى من خيط GLSurfaceView فقط، ويشارك g_mutex مع call() لأن الجلسة ليست آمنة للخيوط.
std::unique_ptr<hind::GlRenderer> g_gl;
std::unique_ptr<hind::SceneRenderer> g_sr;
hind::Project* g_lastProject = nullptr;
std::atomic<bool> g_invalidate{false};


std::string toStd(JNIEnv* env, jstring s) {
    if (!s) return {};
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string r(c ? c : "");
    if (c) env->ReleaseStringUTFChars(s, c);
    return r;
}
}  // namespace

extern "C" {

JNIEXPORT jstring JNICALL Java_com_hindgame_engine_HindNative_version(JNIEnv* env, jclass) {
    return env->NewStringUTF((std::string(HIND_ENGINE_NAME) + " " + HIND_ENGINE_VERSION).c_str());
}

// أمر JSON -> نتيجة JSON (انظر EditorApi)
JNIEXPORT jstring JNICALL Java_com_hindgame_engine_HindNative_call(JNIEnv* env, jclass, jstring cmd, jstring args) {
    std::lock_guard<std::mutex> l(g_mutex);
    hind::EditorApi& api = g_api;
    std::string c = toStd(env, cmd);
    // أي أمر قد يغيّر الأصول أو المشروع يبطل كاش العارض
    if (c.rfind("project.", 0) == 0 || c.rfind("import.", 0) == 0 || c == "assets.reimport") g_invalidate = true;
    return env->NewStringUTF(api.call(c, toStd(env, args)).c_str());
}

JNIEXPORT jfloatArray JNICALL Java_com_hindgame_engine_HindNative_renderLines(JNIEnv* env, jclass, jfloat w, jfloat h) {
    std::lock_guard<std::mutex> l(g_mutex);
    hind::EditorApi& api = g_api;
    std::vector<float> v = api.renderLines(w, h);
    jfloatArray arr = env->NewFloatArray(static_cast<jsize>(v.size()));
    if (arr && !v.empty()) env->SetFloatArrayRegion(arr, 0, static_cast<jsize>(v.size()), v.data());
    return arr;
}

// ---- العرض الواقعي (OpenGL ES 3) — يُستدعى من خيط GLSurfaceView.Renderer
JNIEXPORT jstring JNICALL Java_com_hindgame_engine_HindNative_renderInit(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> l(g_mutex);
    g_sr.reset();  // سياق جديد: نتخلص من القديم أولاً قبل إنشاء أي شيء
    g_gl.reset();
    g_gl = std::make_unique<hind::GlRenderer>();
    std::string err;
    if (!g_gl->init(&err)) { g_gl.reset(); return env->NewStringUTF(err.c_str()); }
    g_sr = std::make_unique<hind::SceneRenderer>(*g_gl);
    g_lastProject = nullptr;
    g_invalidate = true;
    return env->NewStringUTF("");
}

JNIEXPORT jstring JNICALL Java_com_hindgame_engine_HindNative_renderFrame(JNIEnv* env, jclass, jint w, jint h) {
    std::lock_guard<std::mutex> l(g_mutex);
    if (!g_sr) return env->NewStringUTF("{\"ok\":false}");
    if (g_invalidate.exchange(false) || g_session.project() != g_lastProject) {
        g_sr->setProject(g_session.project());
        g_lastProject = g_session.project();
    }
    hind::SceneRenderInfo info;
    hind::Scene* playScene = g_api.playScene();
    g_sr->renderEditor(playScene ? *playScene : g_session.scene(), g_session.editor().camera, w, h, 0, &info);
    hind::Json j = hind::Json::object();
    j.set("ok", hind::Json(true));
    j.set("objects", hind::Json(info.objects));
    j.set("lights", hind::Json(info.lights));
    j.set("drawn", hind::Json(info.stats.drawn));
    j.set("culled", hind::Json(info.stats.culled));
    hind::Json ws = hind::Json::array();
    for (size_t i = 0; i < info.warnings.size() && i < 20; ++i) ws.push(hind::Json(info.warnings[i]));
    j.set("warnings", std::move(ws));
    return env->NewStringUTF(j.dump().c_str());
}

JNIEXPORT void JNICALL Java_com_hindgame_engine_HindNative_renderShutdown(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> l(g_mutex);
    g_sr.reset(); g_gl.reset();
}

JNIEXPORT jint JNI_OnLoad(JavaVM*, void*) {
    hind::Log::setSink([](const hind::LogEntry& e) {
        int prio = e.level == hind::LogLevel::Error ? ANDROID_LOG_ERROR
                 : e.level == hind::LogLevel::Warning ? ANDROID_LOG_WARN : ANDROID_LOG_INFO;
        __android_log_write(prio, "HindEngine", e.message.c_str());
    });
    return JNI_VERSION_1_6;
}

}  // extern "C"
