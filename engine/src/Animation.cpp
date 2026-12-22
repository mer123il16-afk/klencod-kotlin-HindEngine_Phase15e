#include "hind/Animation.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace hind {
namespace {

constexpr size_t kMaxTracks = 10000, kMaxKeys = 100000;
bool fin(float v) { return std::isfinite(v); }

const char* kProps[] = {"position.x", "position.y", "position.z", "rotation.x", "rotation.y", "rotation.z",
                        "scale.x", "scale.y", "scale.z", "active"};
bool validProp(const std::string& p) { for (auto* k : kProps) if (p == k) return true; return false; }

bool validPath(const std::string& p) {
    if (p.size() > 256) return false;
    if (p.empty()) return true;
    if (p.front() == '/' || p.back() == '/' || p.find('\\') != std::string::npos) return false;
    size_t s = 0;
    while (s <= p.size()) {
        size_t e = p.find('/', s); if (e == std::string::npos) e = p.size();
        std::string seg = p.substr(s, e - s);
        if (seg.empty() || seg == "." || seg == "..") return false;
        s = e + 1;
    }
    return true;
}

GameObject* findPath(GameObject* root, const std::string& path) {
    if (path.empty()) return root;
    GameObject* cur = root; size_t s = 0;
    while (s <= path.size() && cur) {
        size_t e = path.find('/', s); if (e == std::string::npos) e = path.size();
        std::string seg = path.substr(s, e - s); GameObject* next = nullptr;
        for (auto* c : cur->children()) if (c->name() == seg) { next = c; break; }
        cur = next; s = e + 1;
    }
    return cur;
}

const char* interpName(Interp i) { return i == Interp::Step ? "step" : (i == Interp::Smooth ? "smooth" : "linear"); }

}  // namespace

float Curve::evaluate(float t) const {
    if (keys.empty()) return 0;
    if (t <= keys.front().time) return keys.front().value;
    if (t >= keys.back().time) return keys.back().value;
    size_t lo = 0, hi = keys.size() - 1;
    while (hi - lo > 1) { size_t mid = (lo + hi) / 2; if (keys[mid].time <= t) lo = mid; else hi = mid; }
    const Key& a = keys[lo]; const Key& b = keys[hi];
    if (interp == Interp::Step) return a.value;
    float u = (t - a.time) / (b.time - a.time);
    if (interp == Interp::Smooth) u = u * u * (3 - 2 * u);
    return a.value + (b.value - a.value) * u;
}

Json AnimationClip::toJson() const {
    Json j = Json::object();
    j.set("format", Json("hindanim")); j.set("version", Json(1)); j.set("name", Json(name));
    j.set("duration", Json(duration)); j.set("loop", Json(loop));
    Json ts = Json::array();
    for (auto& t : tracks) {
        Json o = Json::object(); o.set("path", Json(t.path)); o.set("property", Json(t.property));
        o.set("interp", Json(interpName(t.curve.interp)));
        Json ks = Json::array();
        for (auto& k : t.curve.keys) { Json p = Json::array(); p.push(Json(k.time)); p.push(Json(k.value)); ks.push(std::move(p)); }
        o.set("keys", std::move(ks)); ts.push(std::move(o));
    }
    j.set("tracks", std::move(ts));
    return j;
}

bool AnimationClip::fromJson(const Json& j, AnimationClip& out, std::string* err) {
    auto fail = [&](const std::string& m) { if (err) *err = m; return false; };
    if (!j.isObject() || j.at("format").asString() != "hindanim") return fail("ليس ملف hindanim");
    if (!j.at("version").isNumber() || j.at("version").asInt() < 1 || j.at("version").asInt() > 1) return fail("إصدار hindanim غير مدعوم");
    if (!j.at("tracks").isArray()) return fail("tracks مفقودة");
    if (j.at("tracks").size() > kMaxTracks) return fail("عدد المسارات كبير جداً");
    AnimationClip c; c.name = j.at("name").asString("");
    c.loop = j.at("loop").asBool(false);
    float maxT = 0;
    for (auto& t : j.at("tracks").items()) {
        Track tr; tr.path = t.at("path").asString("");
        tr.property = t.at("property").asString("");
        if (!validPath(tr.path)) return fail("مسار غير صالح: " + tr.path);
        if (!validProp(tr.property)) return fail("خاصية غير معروفة: " + tr.property);
        std::string in = t.at("interp").asString("linear");
        if (in == "linear") tr.curve.interp = Interp::Linear; else if (in == "step") tr.curve.interp = Interp::Step;
        else if (in == "smooth") tr.curve.interp = Interp::Smooth; else return fail("نوع استيفاء غير معروف: " + in);
        if (!t.at("keys").isArray() || t.at("keys").size() == 0) return fail("مسار بلا مفاتيح");
        if (t.at("keys").size() > kMaxKeys) return fail("عدد المفاتيح كبير جداً");
        float prev = -1;
        for (auto& k : t.at("keys").items()) {
            if (!k.isArray() || k.size() != 2 || !k[0].isNumber() || !k[1].isNumber()) return fail("مفتاح غير صالح");
            float tm = k[0].asFloat(), v = k[1].asFloat();
            if (!fin(tm) || !fin(v) || tm < 0) return fail("قيمة مفتاح غير صالحة");
            if (tm <= prev) return fail("أزمنة المفاتيح يجب أن تتزايد بصرامة");
            prev = tm; tr.curve.keys.push_back({tm, v});
        }
        maxT = std::max(maxT, prev);
        c.tracks.push_back(std::move(tr));
    }
    float d = j.at("duration").isNumber() ? j.at("duration").asFloat() : 0;
    if (!fin(d) || d < 0) return fail("duration غير صالح");
    c.duration = std::max(d, maxT);
    out = std::move(c);
    return true;
}

float AnimationClip::wrapTime(float t) const {
    if (!(duration > 0)) return 0;
    if (loop) { float r = std::fmod(t, duration); if (r < 0) r += duration; return r; }
    return t < 0 ? 0 : (t > duration ? duration : t);
}

void applyClip(GameObject* root, const AnimationClip& clip, float time, float weight, AnimationReport& rep) {
    if (!root) return;
    weight = std::min(1.0f, std::max(0.0f, weight));
    struct Acc { Vec3 euler; bool rot[3] = {false, false, false}; bool haveEuler = false; };
    std::map<GameObject*, Acc> accs;
    for (auto& tr : clip.tracks) {
        GameObject* g = findPath(root, tr.path);
        if (!g) { ++rep.missing; continue; }
        float v = tr.curve.evaluate(time);
        const std::string& p = tr.property;
        if (p == "active") { if (weight >= 0.5f) g->setActive(v >= 0.5f); continue; }
        int ax = p.back() - 'x';
        auto mix = [&](float cur) { return cur + (v - cur) * weight; };
        auto comp = [&](Vec3& vec) { float* f = ax == 0 ? &vec.x : (ax == 1 ? &vec.y : &vec.z); *f = mix(*f); };
        if (p[0] == 'p') comp(g->transform.position);
        else if (p[0] == 's') comp(g->transform.scale);
        else {
            Acc& a = accs[g];
            if (!a.haveEuler) { a.euler = g->transform.rotation.toEulerDeg(); a.haveEuler = true; }
            comp(a.euler); a.rot[ax] = true;
        }
    }
    for (auto& kv : accs) kv.first->transform.rotation = Quat::fromEulerDeg(kv.second.euler);
}

// ---------------------------------------------------------------- Controller
namespace {
const char* paramTypeName(ParamType t) { return t == ParamType::Float ? "float" : (t == ParamType::Int ? "int" : (t == ParamType::Bool ? "bool" : "trigger")); }
const char* opName(CondOp o) {
    switch (o) { case CondOp::Greater: return "greater"; case CondOp::Less: return "less"; case CondOp::Equals: return "equals";
        case CondOp::NotEquals: return "notEquals"; case CondOp::IsTrue: return "true"; case CondOp::IsFalse: return "false"; default: return "trigger"; }
}
bool opFits(CondOp o, ParamType t) {
    switch (o) {
        case CondOp::Greater: case CondOp::Less: return t == ParamType::Float || t == ParamType::Int;
        case CondOp::Equals: case CondOp::NotEquals: return t == ParamType::Float || t == ParamType::Int;
        case CondOp::IsTrue: case CondOp::IsFalse: return t == ParamType::Bool;
        default: return t == ParamType::Trigger;
    }
}
}  // namespace

Json AnimatorController::toJson() const {
    Json j = Json::object();
    j.set("format", Json("hindcontroller")); j.set("version", Json(1)); j.set("name", Json(name)); j.set("defaultState", Json(defaultState));
    Json ps = Json::array();
    for (auto& p : params) { Json o = Json::object(); o.set("name", Json(p.name)); o.set("type", Json(paramTypeName(p.type))); o.set("default", Json(p.def)); ps.push(std::move(o)); }
    j.set("parameters", std::move(ps));
    Json ss = Json::array();
    for (auto& s : states) { Json o = Json::object(); o.set("name", Json(s.name)); o.set("clip", Json(s.clip.isNull() ? std::string() : s.clip.toString()));
        o.set("clipName", Json(s.clipName)); o.set("speed", Json(s.speed)); ss.push(std::move(o)); }
    j.set("states", std::move(ss));
    Json ts = Json::array();
    for (auto& t : transitions) {
        Json o = Json::object(); o.set("from", Json(t.from)); o.set("to", Json(t.to)); o.set("duration", Json(t.duration));
        o.set("hasExitTime", Json(t.hasExitTime)); o.set("exitTime", Json(t.exitTime));
        Json cs = Json::array();
        for (auto& c : t.conditions) { Json k = Json::object(); k.set("param", Json(c.param)); k.set("op", Json(opName(c.op))); k.set("value", Json(c.value)); cs.push(std::move(k)); }
        o.set("conditions", std::move(cs)); ts.push(std::move(o));
    }
    j.set("transitions", std::move(ts));
    return j;
}

bool AnimatorController::fromJson(const Json& j, AnimatorController& out, std::string* err) {
    auto fail = [&](const std::string& m) { if (err) *err = m; return false; };
    if (!j.isObject() || j.at("format").asString() != "hindcontroller") return fail("ليس ملف hindcontroller");
    if (!j.at("version").isNumber() || j.at("version").asInt() != 1) return fail("إصدار hindcontroller غير مدعوم");
    AnimatorController c; c.name = j.at("name").asString(""); c.defaultState = j.at("defaultState").asString("");
    if (j.at("parameters").size() > 256 || j.at("states").size() > 1024 || j.at("transitions").size() > 8192) return fail("حجم المتحكم كبير جداً");
    std::set<std::string> pn;
    for (auto& p : j.at("parameters").items()) {
        Param q; q.name = p.at("name").asString("");
        std::string t = p.at("type").asString("");
        if (t == "float") q.type = ParamType::Float; else if (t == "int") q.type = ParamType::Int; else if (t == "bool") q.type = ParamType::Bool;
        else if (t == "trigger") q.type = ParamType::Trigger; else return fail("نوع معامل غير معروف: " + t);
        q.def = p.at("default").asFloat(0);
        if (q.name.empty() || !pn.insert(q.name).second) return fail("اسم معامل فارغ أو مكرر: " + q.name);
        if (!fin(q.def)) return fail("قيمة افتراضية غير صالحة");
        c.params.push_back(q);
    }
    std::set<std::string> sn;
    for (auto& s : j.at("states").items()) {
        AnimState a; a.name = s.at("name").asString(""); a.clipName = s.at("clip").isString() ? s.at("clipName").asString("") : s.at("clipName").asString("");
        std::string g = s.at("clip").asString("");
        if (!g.empty() && !Guid::parse(g, a.clip)) return fail("معرّف Clip غير صالح");
        a.speed = s.at("speed").isNumber() ? s.at("speed").asFloat() : 1;
        if (a.name.empty() || a.name == "Any" || !sn.insert(a.name).second) return fail("اسم حالة فارغ/محجوز/مكرر: " + a.name);
        if (!fin(a.speed) || a.speed < 0 || a.speed > 100) return fail("سرعة الحالة غير صالحة");
        c.states.push_back(a);
    }
    if (c.states.empty()) return fail("يجب وجود حالة واحدة على الأقل");
    if (!sn.count(c.defaultState)) return fail("الحالة الافتراضية غير موجودة: " + c.defaultState);
    for (auto& t : j.at("transitions").items()) {
        Transition r; r.from = t.at("from").asString(""); r.to = t.at("to").asString("");
        r.duration = t.at("duration").asFloat(0); r.hasExitTime = t.at("hasExitTime").asBool(false); r.exitTime = t.at("exitTime").isNumber() ? t.at("exitTime").asFloat() : 1;
        if (r.from != "Any" && !sn.count(r.from)) return fail("انتقال من حالة غير موجودة: " + r.from);
        if (!sn.count(r.to)) return fail("انتقال إلى حالة غير موجودة: " + r.to);
        if (!fin(r.duration) || r.duration < 0 || r.duration > 60) return fail("مدة الانتقال غير صالحة");
        if (!fin(r.exitTime) || r.exitTime < 0 || r.exitTime > 1000) return fail("exitTime غير صالح");
        for (auto& k : t.at("conditions").items()) {
            Condition d; d.param = k.at("param").asString(""); std::string o = k.at("op").asString(""); d.value = k.at("value").asFloat(0);
            if (o == "greater") d.op = CondOp::Greater; else if (o == "less") d.op = CondOp::Less; else if (o == "equals") d.op = CondOp::Equals;
            else if (o == "notEquals") d.op = CondOp::NotEquals; else if (o == "true") d.op = CondOp::IsTrue; else if (o == "false") d.op = CondOp::IsFalse;
            else if (o == "trigger") d.op = CondOp::Trigger; else return fail("عملية شرط غير معروفة: " + o);
            const Param* pp = nullptr; for (auto& p : c.params) if (p.name == d.param) pp = &p;
            if (!pp) return fail("شرط يشير إلى معامل غير موجود: " + d.param);
            if (!opFits(d.op, pp->type)) return fail("عملية الشرط لا تناسب نوع المعامل: " + d.param);
            if (!fin(d.value)) return fail("قيمة شرط غير صالحة");
            r.conditions.push_back(d);
        }
        if (r.conditions.empty() && !r.hasExitTime) return fail("انتقال بلا شروط وبلا exitTime سيتكرر دائماً");
        c.transitions.push_back(std::move(r));
    }
    out = std::move(c);
    return true;
}

// ---------------------------------------------------------------- Runtime
void AnimatorRuntime::init(const AnimatorController& c, ClipResolver r) {
    ctrl_ = c; resolver_ = std::move(r);
    values_.assign(ctrl_.params.size(), 0.0f);
    for (size_t i = 0; i < ctrl_.params.size(); ++i) values_[i] = ctrl_.params[i].type == ParamType::Trigger ? 0.0f : ctrl_.params[i].def;
    cur_ = std::max(0, stateIndex(ctrl_.defaultState)); nextState_ = -1; curTime_ = nextTime_ = blendElapsed_ = blendDuration_ = 0;
}

int AnimatorRuntime::stateIndex(const std::string& n) const {
    for (size_t i = 0; i < ctrl_.states.size(); ++i) if (ctrl_.states[i].name == n) return static_cast<int>(i);
    return -1;
}

static int paramIndex(const AnimatorController& c, const std::string& n, ParamType t) {
    for (size_t i = 0; i < c.params.size(); ++i) if (c.params[i].name == n) return c.params[i].type == t ? static_cast<int>(i) : -1;
    return -1;
}
bool AnimatorRuntime::setBool(const std::string& n, bool v) { int i = paramIndex(ctrl_, n, ParamType::Bool); if (i < 0) return false; values_[i] = v ? 1.0f : 0.0f; return true; }
bool AnimatorRuntime::setFloat(const std::string& n, float v) { int i = paramIndex(ctrl_, n, ParamType::Float); if (i < 0 || !fin(v)) return false; values_[i] = v; return true; }
bool AnimatorRuntime::setInt(const std::string& n, int v) { int i = paramIndex(ctrl_, n, ParamType::Int); if (i < 0) return false; values_[i] = static_cast<float>(v); return true; }
bool AnimatorRuntime::setTrigger(const std::string& n) { int i = paramIndex(ctrl_, n, ParamType::Trigger); if (i < 0) return false; values_[i] = 1.0f; return true; }
float AnimatorRuntime::getFloat(const std::string& n) const {
    for (size_t i = 0; i < ctrl_.params.size(); ++i) if (ctrl_.params[i].name == n) return values_[i];
    return 0;
}
const std::string& AnimatorRuntime::currentState() const { static const std::string e; return ctrl_.states.empty() ? e : ctrl_.states[cur_].name; }

float AnimatorRuntime::normalizedTime() const {
    if (ctrl_.states.empty() || !resolver_) return 0;
    const AnimationClip* c = resolver_(ctrl_.states[cur_]);
    if (!c || !(c->duration > 0)) return 0;
    float n = curTime_ / c->duration;
    if (c->loop) return n - std::floor(n);
    return std::min(1.0f, n);
}

bool AnimatorRuntime::conditionsMet(const Transition& t) const {
    if (t.hasExitTime) {
        const AnimationClip* c = resolver_ ? resolver_(ctrl_.states[cur_]) : nullptr;
        float dur = c ? c->duration : 0;
        if (!(dur > 0) || curTime_ / dur < t.exitTime) return false;
    }
    for (auto& k : t.conditions) {
        int pi = -1; for (size_t i = 0; i < ctrl_.params.size(); ++i) if (ctrl_.params[i].name == k.param) pi = static_cast<int>(i);
        if (pi < 0) return false;
        float v = values_[pi];
        switch (k.op) {
            case CondOp::Greater: if (!(v > k.value)) return false; break;
            case CondOp::Less: if (!(v < k.value)) return false; break;
            case CondOp::Equals: if (std::fabs(v - k.value) > 1e-4f) return false; break;
            case CondOp::NotEquals: if (std::fabs(v - k.value) <= 1e-4f) return false; break;
            case CondOp::IsTrue: if (v < 0.5f) return false; break;
            case CondOp::IsFalse: if (v >= 0.5f) return false; break;
            case CondOp::Trigger: if (v < 0.5f) return false; break;
        }
    }
    return true;
}

void AnimatorRuntime::startTransition(const Transition& t, int target) {
    for (auto& k : t.conditions)   // استهلاك الـTriggers
        if (k.op == CondOp::Trigger) for (size_t i = 0; i < ctrl_.params.size(); ++i) if (ctrl_.params[i].name == k.param) values_[i] = 0.0f;
    if (t.duration <= 0) { cur_ = target; curTime_ = 0; nextState_ = -1; return; }
    nextState_ = target; nextTime_ = 0; blendElapsed_ = 0; blendDuration_ = t.duration;
}

bool AnimatorRuntime::tryTransitions() {
    const std::string& curName = ctrl_.states[cur_].name;
    for (int pass = 0; pass < 2; ++pass)   // انتقالات الحالة أولاً ثم Any
        for (auto& t : ctrl_.transitions) {
            if (pass == 0 ? t.from != curName : t.from != "Any") continue;
            int target = stateIndex(t.to);
            if (target < 0 || (pass == 1 && target == cur_)) continue;
            if (!conditionsMet(t)) continue;
            startTransition(t, target); return true;
        }
    return false;
}

bool AnimatorRuntime::update(float dt) {
    if (!(dt >= 0) || !std::isfinite(dt) || dt > 10 || ctrl_.states.empty()) return false;
    curTime_ += dt * ctrl_.states[cur_].speed;
    if (nextState_ >= 0) {
        nextTime_ += dt * ctrl_.states[nextState_].speed; blendElapsed_ += dt;
        if (blendElapsed_ >= blendDuration_) { cur_ = nextState_; curTime_ = nextTime_; nextState_ = -1; }
    } else tryTransitions();
    return true;
}

void AnimatorRuntime::apply(GameObject* root, AnimationReport& rep) const {
    if (ctrl_.states.empty()) return;
    auto play = [&](int si, float time, float w) {
        const AnimationClip* c = resolver_ ? resolver_(ctrl_.states[si]) : nullptr;
        if (!c) { ++rep.missingClips; return false; }
        applyClip(root, *c, c->wrapTime(time), w, rep); return true;
    };
    play(cur_, curTime_, 1.0f);
    if (nextState_ >= 0) play(nextState_, nextTime_, blendDuration_ > 0 ? std::min(1.0f, blendElapsed_ / blendDuration_) : 1.0f);
}

// ---------------------------------------------------------------- Animator component
Json Animator::serialize() const {
    Json j = Json::object();
    j.set("controller", Json(controller.isNull() ? std::string() : controller.toString())); j.set("speed", Json(speed)); j.set("enabled", Json(enabled));
    return j;
}
bool Animator::deserialize(const Json& d, std::string* err) {
    Animator t; std::string g = d.at("controller").asString("");
    if (!g.empty() && !Guid::parse(g, t.controller)) { if (err) *err = "معرّف المتحكم غير صالح"; return false; }
    if (d.has("speed")) { if (!d.at("speed").isNumber()) { if (err) *err = "speed يجب أن يكون رقماً"; return false; } t.speed = d.at("speed").asFloat(); }
    if (!std::isfinite(t.speed) || t.speed < 0 || t.speed > 100) { if (err) *err = "speed خارج المدى"; return false; }
    if (d.has("enabled")) { if (!d.at("enabled").isBool()) { if (err) *err = "enabled يجب أن يكون منطقياً"; return false; } t.enabled = d.at("enabled").asBool(true); }
    t.owner_ = owner_; *this = t; return true;
}

}  // namespace hind
