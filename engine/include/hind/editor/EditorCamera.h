#pragma once
#include "hind/Math.h"

namespace hind {

struct Ray {
    Vec3 origin, dir;  // dir مُطبَّع
};

// كاميرا Scene View: تدور حول هدف (Orbit)، مع Pan وZoom. محور Y للأعلى.
class EditorCamera {
public:
    Vec3 target{0, 0, 0};
    float yawDeg = 45, pitchDeg = 30, distance = 12;
    float fovDeg = 60, nearPlane = 0.1f, farPlane = 5000;

    Vec3 position() const;
    Vec3 forward() const;
    Vec3 right() const;
    Vec3 up() const;

    void orbit(float dxPx, float dyPx);                    // سحب إصبع واحد
    void pan(float dxPx, float dyPx, float viewportHeight);  // سحب إصبعين
    void zoom(float scale);                                // pinch: scale>1 يقرّب
    void focus(const Vec3& p, float radius);

    // إسقاط نقطة عالمية على الشاشة (بكسل). false إذا كانت خلف مستوى القص القريب.
    bool project(const Vec3& p, float w, float h, float& sx, float& sy) const;
    Ray screenRay(float sx, float sy, float w, float h) const;

    Mat4 viewMatrix() const;
    Mat4 projectionMatrix(float aspect) const;  // OpenGL، RH
};

}  // namespace hind
