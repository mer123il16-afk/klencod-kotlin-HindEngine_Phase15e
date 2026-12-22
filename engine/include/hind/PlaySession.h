#pragma once
// جلسة التشغيل (المرحلة 12): تشغّل نسخة من المشهد (فيزياء + أنيميشن + سكربتات) ولا تلمس المشهد الأصلي.
// Stop يحذف النسخة فيعود المحرر كما كان تلقائياً.
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "hind/Animation.h"
#include "hind/FileSystem.h"
#include "hind/Physics.h"
#include "hind/Scene.h"
#include "hind/Script.h"
#include "hind/Ship.h"

namespace hind {

class Project;

enum class PlayState { Stopped, Running, Paused };

struct PlayOptions {
    PhysicsSettings physics;
    std::function<bool(const Guid&, std::string& name, std::string& text)> scripts;
    std::function<bool(const Guid&, AnimatorController&)> controllers;
    std::function<bool(const Guid&, AnimationClip&)> clips;
};

// مُحلِّلات تقرأ الأصول الحقيقية من المشروع (.lua / .hctrl / .hanim). Project يجب أن يبقى حياً أثناء الجلسة.
PlayOptions projectPlayOptions(Project& project);

struct PlayStats { size_t objects = 0, bodies = 0, scripts = 0, frames = 0; double lastStepMs = 0, avgStepMs = 0, p95StepMs = 0, maxStepMs = 0; };

class PlaySession {
public:
    PlaySession();
    ~PlaySession();
    PlaySession(const PlaySession&) = delete;
    PlaySession& operator=(const PlaySession&) = delete;

    Result start(const Scene& source, const PlayOptions& opts);
    bool step(float dt);              // dt ∈ [0,1]؛ لا يعمل إلا في Running
    void pause(bool p);
    void stop();

    PlayState state() const { return state_; }
    Scene* scene() { return scene_.get(); }
    size_t frames() const { return frames_; }
    const std::vector<std::string>& logs() const;
    std::vector<std::string> errors() const;
    PlayStats stats() const;

private:
    struct AnimEntry { Guid object; AnimatorRuntime rt; float speed = 1; };
    const AnimationClip* clipFor(const AnimState& st);

    PlayState state_ = PlayState::Stopped;
    PlayOptions opts_;
    std::unique_ptr<Scene> scene_;
    std::unique_ptr<PhysicsWorld> physics_;
    std::unique_ptr<ScriptEngine> scripts_;
    std::vector<std::unique_ptr<AnimEntry>> anims_;
    std::map<std::string, std::unique_ptr<AnimationClip>> clipCache_;
    std::vector<std::string> startErrors_;
    size_t frames_ = 0;
    double lastMs_ = 0;
    Profiler prof_{300};
};

}  // namespace hind
