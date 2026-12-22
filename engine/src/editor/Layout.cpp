#include "hind/editor/Layout.h"

#include <algorithm>
#include <cmath>

namespace hind {

const std::vector<std::string>& EditorLayout::knownPanels() {
    static const std::vector<std::string> v = {"hierarchy", "inspector", "project", "console"};
    return v;
}

EditorLayout EditorLayout::defaults() {
    EditorLayout l;
    int i = 0;
    for (auto& id : knownPanels()) l.panels.push_back({id, true, i++});
    return l;
}

static PanelState* findPanel(EditorLayout& l, const std::string& id) {
    for (auto& p : l.panels) if (p.id == id) return &p;
    return nullptr;
}

Result EditorLayout::setSceneFraction(float f) {
    if (!std::isfinite(f) || f < 0.25f || f > 0.8f) return Result::Fail("حجم منطقة المشهد يجب أن يكون بين 25% و80%");
    sceneFraction = f;
    return Result::Ok();
}

Result EditorLayout::setVisible(const std::string& id, bool v) {
    PanelState* p = findPanel(*this, id);
    if (!p) return Result::Fail("لوحة غير معروفة: " + id);
    if (!v) {
        int visibleCount = 0;
        for (auto& q : panels) if (q.visible) ++visibleCount;
        if (p->visible && visibleCount <= 1) return Result::Fail("لا يمكن إخفاء آخر لوحة");
    }
    p->visible = v;
    if (!v && activePanel == id) {
        for (auto& q : panels) if (q.visible) { activePanel = q.id; break; }
    }
    return Result::Ok();
}

Result EditorLayout::moveTab(const std::string& id, int newOrder) {
    auto it = std::find_if(panels.begin(), panels.end(), [&](const PanelState& p) { return p.id == id; });
    if (it == panels.end()) return Result::Fail("لوحة غير معروفة: " + id);
    PanelState moved = *it;
    panels.erase(it);
    newOrder = std::clamp(newOrder, 0, static_cast<int>(panels.size()));
    panels.insert(panels.begin() + newOrder, moved);
    for (size_t i = 0; i < panels.size(); ++i) panels[i].order = static_cast<int>(i);
    return Result::Ok();
}

Result EditorLayout::setLanguage(const std::string& lang) {
    if (lang != "ar" && lang != "en") return Result::Fail("لغة غير مدعومة");
    language = lang;
    return Result::Ok();
}

Result EditorLayout::setActive(const std::string& id) {
    PanelState* p = findPanel(*this, id);
    if (!p || !p->visible) return Result::Fail("لوحة غير متاحة: " + id);
    activePanel = id;
    return Result::Ok();
}

Json EditorLayout::toJson() const {
    Json j = Json::object();
    j.set("format", Json("hindlayout"));
    j.set("version", Json(1));
    j.set("sceneFraction", Json(sceneFraction));
    j.set("language", Json(language));
    j.set("darkTheme", Json(darkTheme));
    j.set("activePanel", Json(activePanel));
    Json arr = Json::array();
    for (auto& p : panels) {
        Json o = Json::object();
        o.set("id", Json(p.id)); o.set("visible", Json(p.visible));
        arr.push(std::move(o));
    }
    j.set("panels", std::move(arr));  // الترتيب = ترتيب المصفوفة
    return j;
}

Result EditorLayout::fromJson(const Json& j, EditorLayout& out) {
    if (!j.isObject() || j.at("format").asString() != "hindlayout") return Result::Fail("ملف تخطيط غير صالح");
    EditorLayout l = defaults();
    l.panels.clear();
    for (auto& p : j.at("panels").items()) {
        std::string id = p.at("id").asString();
        const auto& known = knownPanels();
        if (std::find(known.begin(), known.end(), id) == known.end()) continue;           // مجهولة: تُتجاهل
        if (findPanel(l, id)) continue;                                                   // مكررة
        l.panels.push_back({id, p.at("visible").asBool(true), static_cast<int>(l.panels.size())});
    }
    for (auto& id : knownPanels())                                                        // الناقصة تُضاف
        if (!findPanel(l, id)) l.panels.push_back({id, true, static_cast<int>(l.panels.size())});
    float f = j.at("sceneFraction").asFloat(0.55f);
    if (std::isfinite(f) && f >= 0.25f && f <= 0.8f) l.sceneFraction = f;
    std::string lang = j.at("language").asString("ar");
    if (lang == "ar" || lang == "en") l.language = lang;
    l.darkTheme = j.at("darkTheme").asBool(true);
    bool anyVisible = false;
    for (auto& p : l.panels) anyVisible = anyVisible || p.visible;
    if (!anyVisible) for (auto& p : l.panels) p.visible = true;
    std::string act = j.at("activePanel").asString();
    PanelState* ap = findPanel(l, act);
    if (ap && ap->visible) l.activePanel = act;
    else for (auto& p : l.panels) if (p.visible) { l.activePanel = p.id; break; }
    out = l;
    return Result::Ok();
}

}  // namespace hind
