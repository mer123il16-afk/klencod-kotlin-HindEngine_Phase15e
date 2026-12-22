#pragma once
// Prefab: شجرة كائنات محفوظة كأصل (.hprefab، صيغة "hindprefab" v1) تُنسخ إلى المشاهد بمعرّفات جديدة.
#include <string>
#include <vector>

#include "hind/Component.h"
#include "hind/FileSystem.h"
#include "hind/Json.h"
#include "hind/Scene.h"

namespace hind {

// علامة على جذر نسخة Prefab: تربطه بأصل .hprefab (لا تُنسخ داخل الـPrefab الجديد من الجذر)
class PrefabInstance : public Component {
public:
    Guid source;  // معرّف أصل .hprefab
    const char* typeName() const override { return "PrefabInstance"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<PrefabInstance>(*this); }
};

static constexpr size_t kMaxPrefabObjects = 100000;

// يبني وثيقة Prefab من شجرة جزئية (يُزال ربط الجذر القديم إن كان نسخة من Prefab آخر).
Json makePrefab(const Scene& scene, const GameObject* root, const std::string& name);
// يبني Prefab من مشهد كامل (تحويل Prefab من Unity). عدة جذور تُجمع تحت جذر واحد باسم name مع تحذير.
Result prefabFromScene(const Scene& scene, const std::string& name, Json& out, std::vector<std::string>& warnings);
Result validatePrefab(const Json& doc);
// ينسخ الـPrefab تحت parent (أو كجذر) بمعرّفات جديدة؛ source غير الصفري يضع PrefabInstance على الجذر.
// عند أي خطأ لا يتغير المشهد.
Result instantiatePrefab(Scene& scene, const Json& prefab, GameObject* parent, const Guid& source, GameObject*& outRoot, int index = -1);

}  // namespace hind
