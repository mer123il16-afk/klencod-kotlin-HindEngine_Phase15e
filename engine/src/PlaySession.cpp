#include "hind/PlaySession.h"

#include <algorithm>
#include <cmath>

#include "hind/Project.h"

namespace hind {

PlaySession::PlaySession() = default;
PlaySession::~PlaySession() { stop(); }

const AnimationClip* PlaySession::clipFor(const AnimState& st) {
    if (st.clip.isNull()) return nullptr;
    std::string key = st.clip.toString();
    auto it = clipCache_.find(key);
    if (it != clipCache_.end()) return it->second.get();
    if (!opts_.clips) return nullptr;
    auto c = std::make_unique<AnimationClip>();
    if (!opts_.clips(st.clip, *c)) { startErrors_.push_back("تعذّر تحميل Clip الأنيميشن " + key); clipCache_[key] = nullptr; return nullptr; }
    const AnimationClip* raw = c.get(); clipCache_[key] = std::move(c); return raw;
}

Result PlaySession::start(const Scene& source, const PlayOptions& opts) {
    if (state_ != PlayState::Stopped) return Result::Fail("الجلسة تعمل بالفعل؛ أوقفها أولاً");
    opts_ = opts; startErrors_.clear(); clipCache_.clear(); anims_.clear(); frames_ = 0; lastMs_ = 0;
    auto rt = std::make_unique<Scene>(source.name());
    Result r = rt->fromJson(source.toJson());
    if (!r) return Result::Fail("تعذّر نسخ المشهد للتشغيل: " + r.error);
    scene_ = std::move(rt);
    physics_ = std::make_unique<PhysicsWorld>(opts.physics);
    physics_->build(*scene_);
    scripts_ = std::make_unique<ScriptEngine>(*scene_, physics_.get());
    for (GameObject* g : scene_->traverse()) {
        if (!g->activeInHierarchy()) continue;
        if (auto* sc = g->getComponent<Script>()) {
            if (!sc->enabled) continue;
            std::string name, text;
            if (!opts_.scripts) { startErrors_.push_back(g->name() + ": لا يوجد مُحلِّل سكربتات (المشروع غير مفتوح)"); continue; }
            if (!opts_.scripts(sc->source, name, text)) { startErrors_.push_back(g->name() + ": أصل السكربت غير موجود أو غير مقروء"); continue; }
            Result a = scripts_->attach(g, name, text);
            if (!a) startErrors_.push_back(name + ": " + a.error);
        }
        if (auto* an = g->getComponent<Animator>()) {
            if (!an->enabled || an->controller.isNull()) continue;
            AnimatorController ctrl;
            if (!opts_.controllers || !opts_.controllers(an->controller, ctrl)) { startErrors_.push_back(g->name() + ": تعذّر تحميل AnimatorController"); continue; }
            auto e = std::make_unique<AnimEntry>(); e->object = g->id(); e->speed = an->speed;
            e->rt.init(ctrl, [this](const AnimState& st) { return clipFor(st); });
            anims_.push_back(std::move(e));
        }
    }
    state_ = PlayState::Running;
    return Result::Ok();
}

bool PlaySession::step(float dt) {
    if (state_ != PlayState::Running) return false;
    if (!std::isfinite(dt) || dt < 0 || dt > 1.0f) return false;
    auto t0 = std::chrono::steady_clock::now();
    scripts_->update(dt);
    for (auto& e : anims_) {
        GameObject* g = scene_->findById(e->object); if (!g) continue;
        e->rt.update(dt * e->speed);
        AnimationReport rep; e->rt.apply(g, rep);
    }
    float left = dt;
    while (left > 1e-6f) {
        float c = std::min(left, 0.1f); left -= c;
        physics_->step(c); physics_->writeBack();
        for (const auto& ev : physics_->events()) scripts_->notifyTrigger(ev.a, ev.b, ev.kind);
    }
    ++frames_;
    lastMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    prof_.record(static_cast<float>(lastMs_));
    return true;
}

void PlaySession::pause(bool p) {
    if (state_ == PlayState::Stopped) return;
    state_ = p ? PlayState::Paused : PlayState::Running;
}

void PlaySession::stop() {
    anims_.clear(); clipCache_.clear(); scripts_.reset(); physics_.reset(); scene_.reset();
    state_ = PlayState::Stopped; frames_ = 0; lastMs_ = 0; prof_.reset(); startErrors_.clear();
}

const std::vector<std::string>& PlaySession::logs() const {
    static const std::vector<std::string> kEmpty;
    return scripts_ ? scripts_->logs() : kEmpty;
}
std::vector<std::string> PlaySession::errors() const {
    std::vector<std::string> out = startErrors_;
    if (scripts_) for (const auto& e : scripts_->errors()) out.push_back(e.script + ": " + e.message);
    return out;
}
PlayStats PlaySession::stats() const {
    PlayStats s; s.frames = frames_; s.lastStepMs = lastMs_; s.avgStepMs = prof_.avgMs(); s.p95StepMs = prof_.p95Ms(); s.maxStepMs = prof_.maxMs();
    if (scene_) s.objects = scene_->objectCount();
    if (physics_) s.bodies = physics_->bodyCount();
    if (scripts_) s.scripts = scripts_->scriptCount();
    return s;
}

PlayOptions projectPlayOptions(Project& project) {
    PlayOptions o; Project* p = &project;
    auto readAsset = [p](const Guid& g, std::string& path, std::string& text) {
        const AssetRecord* rec = p->assets().findByGuid(g); if (!rec) return false;
        std::string err; if (!fs::readFile(p->root() / rec->path, text, &err, 4u * 1024 * 1024)) return false;
        path = rec->path; return true;
    };
    o.scripts = [readAsset](const Guid& g, std::string& name, std::string& text) { return readAsset(g, name, text); };
    o.controllers = [readAsset](const Guid& g, AnimatorController& c) {
        std::string path, text; if (!readAsset(g, path, text)) return false;
        Json j; if (!Json::parse(text, j, nullptr)) return false; return AnimatorController::fromJson(j, c, nullptr);
    };
    o.clips = [readAsset](const Guid& g, AnimationClip& c) {
        std::string path, text; if (!readAsset(g, path, text)) return false;
        Json j; if (!Json::parse(text, j, nullptr)) return false; return AnimationClip::fromJson(j, c, nullptr);
    };
    return o;
}

}  // namespace hind
