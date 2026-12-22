#pragma once
// تخطيط واجهة اللعبة (المرحلة 10): مراسي (Anchors) على نمط RectTransform واختبار النقر.
#include <string>
#include <vector>

namespace hind {

struct UiRect { float x = 0, y = 0, w = 0, h = 0; bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; } };

struct UiAnchor {
    float minX = 0, minY = 0, maxX = 0, maxY = 0;        // كسور من الأب [0,1]
    float pivotX = 0.5f, pivotY = 0.5f;                  // محفوظ للدوران لاحقاً
    float offMinX = 0, offMinY = 0, offMaxX = 0, offMaxY = 0;   // بكسل من زوايا المرساة
};

struct UiElement {
    std::string id;
    bool interactive = false;
    UiAnchor anchor;
    UiRect rect;                       // يُحسب بـ layoutUi
    std::vector<UiElement> children;
};

UiRect computeUiRect(const UiRect& parent, const UiAnchor& a);
// يحسب rect لكل العناصر. يعيد false (دون أي تعديل) إن تجاوزت الشجرة العمق 64 أو 100000 عنصر.
bool layoutUi(UiElement& root, const UiRect& screen);
// أعلى عنصر تفاعلي يحتوي النقطة (الأبناء اللاحقون فوق السابقين)؛ فارغ إن لم يوجد.
std::string hitTestUi(const UiElement& root, float x, float y);

}  // namespace hind
