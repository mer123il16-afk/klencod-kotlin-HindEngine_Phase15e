#pragma once
#include <string>
#include <vector>

#include "hind/FileSystem.h"
#include "hind/Json.h"

namespace hind {

enum class Dock { Bottom, Side };  // السفلي (وضع عمودي) أو الجانب (وضع أفقي)

struct PanelState {
    std::string id;   // hierarchy | inspector | project | console
    bool visible = true;
    int order = 0;    // ترتيب التبويب
};

// تخطيط المحرر: اللوحات المتاحة فعلاً + حجم منطقة المشهد + اللغة والمظهر.
// لوحات Animation/Animator/Profiler/Game/Build تُضاف عند تنفيذ أنظمتها (المراحل 8، 12، 13، 15).
class EditorLayout {
public:
    static EditorLayout defaults();
    static const std::vector<std::string>& knownPanels();

    std::vector<PanelState> panels;
    float sceneFraction = 0.55f;  // حصة Scene View من المساحة، [0.25, 0.8]
    std::string language = "ar";  // ar | en
    bool darkTheme = true;
    std::string activePanel = "hierarchy";

    Result setSceneFraction(float f);          // يرفض القيم غير المنطقية بدل تقييدها بصمت
    Result setVisible(const std::string& id, bool v);  // لا يسمح بإخفاء كل اللوحات
    Result moveTab(const std::string& id, int newOrder);
    Result setLanguage(const std::string& lang);
    Result setActive(const std::string& id);

    Json toJson() const;
    static Result fromJson(const Json& j, EditorLayout& out);  // يتجاهل المجهول ويكمل الناقص
};

}  // namespace hind
