#pragma once
#include <string>

#include "hind/editor/EditorCamera.h"

namespace hind {

enum class Tool { None, Move, Rotate, Scale };
enum class Axis { None = -1, X = 0, Y = 1, Z = 2 };

const char* toolName(Tool t);
Tool toolFromName(const std::string& n);

struct GizmoFrame {
    Vec3 origin;
    Vec3 axes[3];  // اتجاهات X/Y/Z (عالمية للتحريك والتدوير، محلية للتكبير)
    float size = 1;  // طول المقبض بوحدات العالم (ثابت على الشاشة)
};

// منطق مقابض التحويل (بدون رسم): اختبار الإصابة ثم السحب.
class Gizmo {
public:
    // يعيد المحور المُصاب أو Axis::None. tolerance بوحدات العالم.
    static Axis hitTest(Tool tool, const GizmoFrame& f, const Ray& ray, float tolerance);

    bool begin(Tool tool, Axis axis, const GizmoFrame& f, const Ray& ray);
    // تحريك: المسافة على المحور. تدوير: الزاوية بالدرجات. تكبير: المعامل. false إن تعذّر الحساب.
    bool update(const Ray& ray, float& value) const;

    bool active() const { return active_; }
    void end() { active_ = false; }
    Axis axis() const { return axis_; }
    Tool tool() const { return tool_; }
    const GizmoFrame& frame() const { return frame_; }

private:
    bool active_ = false;
    Tool tool_ = Tool::None;
    Axis axis_ = Axis::None;
    GizmoFrame frame_;
    float s0_ = 0;
    Vec3 v0_;
};

}  // namespace hind
