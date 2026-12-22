#pragma once
// الأنيميشن (المرحلة 8): منحنيات مفاتيح، Clips (.hanim)، AnimatorController (.hctrl) وAnimatorRuntime.
// يحرّك Transform/active فقط (لا Skinning ولا Blend Trees ولا طبقات — حدود صريحة).
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "hind/GameObject.h"
#include "hind/Ids.h"
#include "hind/Json.h"

namespace hind {

enum class Interp { Linear, Step, Smooth };
struct Key { float time, value; };
struct Curve {
    Interp interp = Interp::Linear;
    std::vector<Key> keys;
    float evaluate(float t) const;
};
struct Track { std::string path, property; Curve curve; };

struct AnimationReport { int missing = 0; int missingClips = 0; };   // مسارات/Clips مفقودة (لا تسبب فشلاً)

struct AnimationClip {
    std::string name;
    float duration = 0;
    bool loop = false;
    std::vector<Track> tracks;

    Json toJson() const;
    static bool fromJson(const Json& j, AnimationClip& out, std::string* err);
    float wrapTime(float t) const;
};

// يطبّق Clip على شجرة root عند الزمن time (يُلفّ خارجياً). weight∈[0,1] يمزج مع القيمة الحالية.
void applyClip(GameObject* root, const AnimationClip& clip, float time, float weight, AnimationReport& rep);

enum class ParamType { Float, Int, Bool, Trigger };
struct Param { std::string name; ParamType type; float def; };
struct AnimState { std::string name; Guid clip; std::string clipName; float speed = 1; };
enum class CondOp { Greater, Less, Equals, NotEquals, IsTrue, IsFalse, Trigger };
struct Condition { std::string param; CondOp op; float value; };
struct Transition {
    std::string from, to;     // from قد تكون "Any"
    std::vector<Condition> conditions;
    bool hasExitTime = false;
    float exitTime = 1;       // زمن مُطبَّع من طول Clip
    float duration = 0;       // ثوانٍ للمزج
};
struct AnimatorController {
    std::string name;
    std::vector<Param> params;
    std::vector<AnimState> states;
    std::vector<Transition> transitions;
    std::string defaultState;

    Json toJson() const;
    static bool fromJson(const Json& j, AnimatorController& out, std::string* err);
};

using ClipResolver = std::function<const AnimationClip*(const AnimState&)>;

class AnimatorRuntime {
public:
    void init(const AnimatorController& c, ClipResolver r);
    bool update(float dt);                        // dt ∈ [0, 10]؛ false دون تغيير عند قيمة غير صالحة
    void apply(GameObject* root, AnimationReport& rep) const;

    bool setBool(const std::string& n, bool v);
    bool setFloat(const std::string& n, float v);
    bool setInt(const std::string& n, int v);
    bool setTrigger(const std::string& n);
    float getFloat(const std::string& n) const;

    const std::string& currentState() const;
    bool inTransition() const { return nextState_ >= 0; }
    float normalizedTime() const;

private:
    int stateIndex(const std::string& n) const;
    bool conditionsMet(const Transition& t) const;
    bool tryTransitions();
    void startTransition(const Transition& t, int target);

    AnimatorController ctrl_;
    ClipResolver resolver_;
    std::vector<float> values_;
    int cur_ = 0, nextState_ = -1;
    float curTime_ = 0, nextTime_ = 0, blendElapsed_ = 0, blendDuration_ = 0;
};

// مكوّن يربط كائناً بـController (الأصل .hctrl)
class Animator : public Component {
public:
    Guid controller;
    float speed = 1;
    bool enabled = true;
    const char* typeName() const override { return "Animator"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<Animator>(*this); }
};

}  // namespace hind
