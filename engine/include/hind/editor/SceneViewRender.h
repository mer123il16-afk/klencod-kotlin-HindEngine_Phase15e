#pragma once
#include <vector>

#include "hind/editor/Editor.h"

namespace hind {

// ألوان الخطوط (فهرس لوحة، يعرّفها الطرف الأمامي)
enum class LineColor { Grid = 0, GridMajor, AxisX, AxisY, AxisZ, Object, Selected, GizmoX, GizmoY, GizmoZ, GizmoActive, Icon };

struct Line {
    float x1, y1, x2, y2;
    LineColor color;
};

// يبني خطوط Scene View (شبكة، مجسمات سلكية، مقابض) في إحداثيات الشاشة.
// هذا عارض تحرير بسيط؛ عارض اللعبة PBR يأتي في المرحلة 5.
std::vector<Line> buildSceneViewLines(const Editor& editor, float width, float height);

// صيغة مسطّحة للـJNI: 5 أرقام لكل خط (x1,y1,x2,y2,colorIndex)
std::vector<float> flattenLines(const std::vector<Line>& lines);

}  // namespace hind
