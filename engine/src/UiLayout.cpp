#include "hind/UiLayout.h"

#include <cmath>

namespace hind {

static float s(float v) { return std::isfinite(v) ? v : 0.0f; }

UiRect computeUiRect(const UiRect& p, const UiAnchor& a) {
    float x0 = s(p.x) + s(a.minX) * s(p.w) + s(a.offMinX), x1 = s(p.x) + s(a.maxX) * s(p.w) + s(a.offMaxX);
    float y0 = s(p.y) + s(a.minY) * s(p.h) + s(a.offMinY), y1 = s(p.y) + s(a.maxY) * s(p.h) + s(a.offMaxY);
    UiRect r; r.x = x0; r.y = y0; r.w = x1 > x0 ? x1 - x0 : 0; r.h = y1 > y0 ? y1 - y0 : 0; return r;
}

static bool measure(const UiElement& e, int depth, size_t& count) {
    if (depth > 64 || ++count > 100000) return false;
    for (const auto& c : e.children) if (!measure(c, depth + 1, count)) return false;
    return true;
}
static void place(UiElement& e, const UiRect& parent) {
    e.rect = computeUiRect(parent, e.anchor);
    for (auto& c : e.children) place(c, e.rect);
}

bool layoutUi(UiElement& root, const UiRect& screen) {
    size_t n = 0; if (!measure(root, 0, n)) return false;
    place(root, screen); return true;
}

static bool hit(const UiElement& e, float x, float y, std::string& out) {
    if (!e.rect.contains(x, y)) return false;
    for (size_t i = e.children.size(); i-- > 0;) if (hit(e.children[i], x, y, out)) return true;
    if (e.interactive) { out = e.id; return true; }
    return false;
}
std::string hitTestUi(const UiElement& root, float x, float y) {
    std::string r; hit(root, x, y, r); return r;
}

}  // namespace hind
