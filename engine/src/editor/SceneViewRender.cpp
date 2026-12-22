#include "hind/editor/SceneViewRender.h"

#include <cmath>

namespace hind {
namespace {

struct Ctx {
    const EditorCamera& cam;
    float w, h;
    std::vector<Line>& out;

    // يقصّ الخط عند مستوى القص القريب ثم يسقطه
    void line(Vec3 a, Vec3 b, LineColor c) {
        Vec3 eye = cam.position(), f = cam.forward();
        float da = (a - eye).dot(f) - cam.nearPlane, db = (b - eye).dot(f) - cam.nearPlane;
        if (da < 0 && db < 0) return;
        if (da < 0) a = a + (b - a) * (da / (da - db));
        else if (db < 0) b = b + (a - b) * (db / (db - da));
        float x1, y1, x2, y2;
        if (!cam.project(a, w, h, x1, y1) || !cam.project(b, w, h, x2, y2)) return;
        if (!std::isfinite(x1 + y1 + x2 + y2)) return;
        if (std::fabs(x1) > 1e5f || std::fabs(y1) > 1e5f || std::fabs(x2) > 1e5f || std::fabs(y2) > 1e5f) return;
        out.push_back({x1, y1, x2, y2, c});
    }
};

void drawGrid(Ctx& c) {
    float d = c.cam.distance;
    float step = d < 30 ? 1.0f : (d < 300 ? 10.0f : 100.0f);
    const int n = 20;
    Vec3 center = c.cam.target;
    float cx = std::round(center.x / step) * step, cz = std::round(center.z / step) * step;
    for (int i = -n; i <= n; ++i) {
        float off = i * step;
        bool major = (static_cast<long>(std::llround((cx + off) / step)) % 10 == 0);
        LineColor col = major ? LineColor::GridMajor : LineColor::Grid;
        c.line({cx + off, 0, cz - n * step}, {cx + off, 0, cz + n * step}, col);
        c.line({cx - n * step, 0, cz + off}, {cx + n * step, 0, cz + off}, col);
    }
    float L = n * step;
    c.line({-L, 0, 0}, {L, 0, 0}, LineColor::AxisX);
    c.line({0, -0.0f, 0}, {0, L, 0}, LineColor::AxisY);
    c.line({0, 0, -L}, {0, 0, L}, LineColor::AxisZ);
}

void drawBox(Ctx& c, const Mat4& world, const Vec3& ctr, const Vec3& h, LineColor col) {
    Vec3 p[8];
    for (int i = 0; i < 8; ++i)
        p[i] = world.transformPoint({ctr.x + ((i & 1) ? h.x : -h.x), ctr.y + ((i & 2) ? h.y : -h.y), ctr.z + ((i & 4) ? h.z : -h.z)});
    static const int e[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (auto& k : e) c.line(p[k[0]], p[k[1]], col);
}

LineColor axisColor(int i, bool active) { return active ? LineColor::GizmoActive : static_cast<LineColor>(static_cast<int>(LineColor::GizmoX) + i); }

void drawGizmo(Ctx& c, const Editor& ed, const GameObject* go) {
    Tool tool = ed.tool;
    if (tool == Tool::None) return;
    GizmoFrame f = ed.gizmo().active() ? ed.gizmo().frame() : ed.gizmoFrame(go);
    for (int i = 0; i < 3; ++i) {
        bool act = ed.gizmo().active() && static_cast<int>(ed.gizmo().axis()) == i;
        LineColor col = axisColor(i, act);
        const Vec3& u = f.axes[i];
        if (tool == Tool::Rotate) {
            Vec3 a = (std::fabs(u.y) < 0.9f ? Vec3(0, 1, 0) : Vec3(1, 0, 0)).cross(u).normalized();
            Vec3 b = u.cross(a);
            const int seg = 40;
            Vec3 prev = f.origin + a * f.size;
            for (int k = 1; k <= seg; ++k) {
                float t = 2 * kPi * k / seg;
                Vec3 cur = f.origin + (a * std::cos(t) + b * std::sin(t)) * f.size;
                c.line(prev, cur, col);
                prev = cur;
            }
        } else {
            Vec3 tip = f.origin + u * f.size;
            c.line(f.origin, tip, col);
            Vec3 side = (std::fabs(u.y) < 0.9f ? Vec3(0, 1, 0) : Vec3(1, 0, 0)).cross(u).normalized();
            float s = f.size * 0.08f;
            if (tool == Tool::Move) {  // رأس سهم
                Vec3 base = tip - u * (f.size * 0.18f);
                Vec3 side2 = u.cross(side);
                c.line(tip, base + side * s, col); c.line(tip, base - side * s, col);
                c.line(tip, base + side2 * s, col); c.line(tip, base - side2 * s, col);
            } else {  // مربع التكبير
                Vec3 side2 = u.cross(side);
                Vec3 q[4] = {tip + side * s + side2 * s, tip - side * s + side2 * s, tip - side * s - side2 * s, tip + side * s - side2 * s};
                for (int k = 0; k < 4; ++k) c.line(q[k], q[(k + 1) % 4], col);
            }
        }
    }
}

}  // namespace

std::vector<Line> buildSceneViewLines(const Editor& ed, float w, float h) {
    std::vector<Line> lines;
    if (w < 1 || h < 1) return lines;
    lines.reserve(512);
    Ctx c{ed.camera, w, h, lines};
    drawGrid(c);
    for (const GameObject* g : ed.scene().traverse()) {
        if (!g->activeInHierarchy()) continue;
        Vec3 ctr, half;
        Editor::localBounds(g, ctr, half);
        bool sel = ed.isSelected(g->id());
        drawBox(c, g->worldMatrix(), ctr, half, sel ? LineColor::Selected : LineColor::Object);
        if (g->getComponent<Camera>() || g->getComponent<Light>()) {  // علامة (صليب) للكاميرا والإضاءة
            Vec3 p = Editor::worldPosition(g);
            float s = 0.35f;
            c.line(p - Vec3(s, 0, 0), p + Vec3(s, 0, 0), LineColor::Icon);
            c.line(p - Vec3(0, s, 0), p + Vec3(0, s, 0), LineColor::Icon);
            c.line(p - Vec3(0, 0, s), p + Vec3(0, 0, s), LineColor::Icon);
        }
    }
    if (const GameObject* p = ed.primary()) drawGizmo(c, ed, p);
    return lines;
}

std::vector<float> flattenLines(const std::vector<Line>& lines) {
    std::vector<float> out;
    out.reserve(lines.size() * 5);
    for (auto& l : lines) {
        out.push_back(l.x1); out.push_back(l.y1); out.push_back(l.x2); out.push_back(l.y2);
        out.push_back(static_cast<float>(static_cast<int>(l.color)));
    }
    return out;
}

}  // namespace hind
