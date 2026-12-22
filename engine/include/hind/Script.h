#pragma once
// السكربتات (المرحلة 9): Lua 5.4 مدمج ومعزول (لا io/os/package/debug/ملفات/كود أصلي)،
// بحدود تعليمات وذاكرة، وواجهة محدودة للمشهد. السكربت = ملف .lua بدوال اختيارية:
//   start()، update(dt)، on_trigger_enter(other)، on_trigger_stay(other)، on_trigger_exit(other)
#include <memory>
#include <string>
#include <vector>

#include "hind/Component.h"
#include "hind/FileSystem.h"
#include "hind/Ids.h"
#include "hind/Physics.h"
#include "hind/Scene.h"

namespace hind {

class Project;

struct ScriptLimits {
    size_t maxSourceBytes = 1u << 20;        // 1MB لكل سكربت
    long maxInstructions = 1000000;          // لكل استدعاء (start/update/callback/الشيفرة العليا)
    size_t maxMemoryBytes = 64u << 20;       // لكل آلة Lua
    size_t maxLogLines = 1000;
};

struct ScriptError { std::string script, message; };

// مكوّن يربط كائناً بأصل .lua
class Script : public Component {
public:
    Guid source;
    bool enabled = true;
    const char* typeName() const override { return "Script"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<Script>(*this); }
};

class ScriptEngine {
public:
    explicit ScriptEngine(Scene& scene, PhysicsWorld* physics = nullptr, ScriptLimits limits = {}, unsigned seed = 1234);
    ~ScriptEngine();
    ScriptEngine(const ScriptEngine&) = delete;
    ScriptEngine& operator=(const ScriptEngine&) = delete;

    // يترجم وينفّذ الشيفرة العليا؛ عند أي فشل لا يُسجَّل السكربت ويُعاد الخطأ (باسم السكربت والسطر).
    Result attach(GameObject* go, const std::string& name, const std::string& source);
    // يحمّل سكربتات كل الكائنات النشطة التي لديها Script مفعّل؛ الأخطاء تُسجَّل في errors(). يعيد عدد الناجح.
    int attachSceneScripts(Project& project);

    bool update(float dt);   // dt ∈ [0, 1]؛ يستدعي start() مرة واحدة ثم update(dt) لكل سكربت سليم
    void notifyTrigger(const Guid& a, const Guid& b, TriggerEvent::Kind kind);

    const std::vector<std::string>& logs() const;
    const std::vector<ScriptError>& errors() const;
    size_t scriptCount() const;
    size_t activeScriptCount() const;   // غير المعطَّلة بسبب خطأ
    double time() const;

    struct Impl;   // تفاصيل داخلية (غير مكشوفة)
private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace hind
