#pragma once
#include <functional>
#include <string>
#include <vector>

#include "hind/Json.h"
#include "hind/Scene.h"

namespace hind {

// يفصل المحوّلات عن قاعدة الأصول: المستدعي يوفّر ترجمة معرّف Unity (guid من .meta) إلى مسار/معرّف HIND.
struct UnityRefs {
    std::function<std::string(const std::string&)> pathOf;  // guid Unity → مسار نسبي في المشروع ("" إن غير معروف)
    std::function<Guid(const std::string&)> hindGuidOf;     // guid Unity → معرّف أصل HIND (Null إن غير معروف)
};

struct ConvertReport {
    std::vector<std::string> warnings;
    bool partial = false;   // تم تجاهل/حفظ-خام بعض البيانات
    Json stats = Json::object();
    void warn(const std::string& w) { for (auto& x : warnings) if (x == w) return; warnings.push_back(w); }
};

constexpr const char* kUnityBuiltinGuid = "0000000000000000e000000000000000";      // موارد مدمجة (Cube/Sphere...)
constexpr const char* kUnityBuiltinExtraGuid = "0000000000000000f000000000000000"; // Shader/Material مدمجة

// .mat ← .hmat (JSON "hindmaterial" v1). Standard وURP Lit فقط؛ غيرها partial.
Result convertUnityMaterial(const std::string& yaml, const std::string& name, const UnityRefs& refs, Json& out, ConvertReport& rep);

// .unity ← Scene. المكوّنات المدعومة: Transform/Camera/Light/MeshFilter+MeshRenderer/Rigidbody/BoxCollider.
// الباقي (MonoBehaviour وغيره) يُحفظ كمكوّن "Unity.<النوع>" بخصائصه الخام حتى لا تضيع البيانات.
Result convertUnityScene(const std::string& yaml, const std::string& sceneName, const UnityRefs& refs, Scene& out, ConvertReport& rep);

// .anim ← .hanim (JSON "hindanim" v1). يحوّل منحنيات Position/Euler/Scale وm_IsActive؛ الباقي (Quaternion، خامات،
// مماسات Bezier) يُتجاهل مع تحذير وpartial. الاستيفاء خطي (Step لـm_IsActive).
Result convertUnityAnimation(const std::string& yaml, const std::string& name, Json& out, ConvertReport& rep);

// C# (MonoBehaviour بسيط) ← Lua: مجموعة جزئية محافظة (حقول رقمية/نصية/منطقية، Start/Awake/Update/OnTrigger*، if/for/while،
// transform.Translate/Rotate/position، Debug.Log، Mathf، Time.deltaTime). كل ما عداه يُعلَّم «غير مدعوم» ولا يُخمَّن؛ الـAPIs الخطرة لا تُترجَم أبداً.
Result convertCSharpToLua(const std::string& source, std::string& outLua, ConvertReport& rep);

// تحليل سكربت C# كنص فقط (لا تنفيذ ولا تحويل): الأصناف، القاعدة، دوال دورة الحياة، الحقول العامة، APIs خطرة.
Json analyzeCSharp(const std::string& source);

// يستخرج guid من محتوى ملف .meta ("" إن لم يوجد)
std::string unityMetaGuid(const std::string& metaText);

}  // namespace hind
