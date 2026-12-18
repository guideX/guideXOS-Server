#pragma once
#include "ephemeris_core.h"

namespace stellar_view {
struct Point { int x, y; };
struct Viewport { int x, y, width, height; };
enum class Mode { Overview, EarthMoon };
inline bool finite(double v) {
    return v == v && v <= 1.7976931348623157e308 && v >= -1.7976931348623157e308;
}
inline bool relative(const stellar_native::Vector3& target,
                     const stellar_native::Vector3& origin, stellar_native::Vector3* out) {
    if (!out) return false;
    stellar_native::Vector3 p = {target.x-origin.x, target.y-origin.y, target.z-origin.z};
    if (!finite(p.x) || !finite(p.y) || !finite(p.z)) return false;
    *out = p;
    return true;
}
// The shorter viewport dimension defines the diameter in km on both axes.
// Reject off-screen positions before converting to integer pixels.
inline bool project(const stellar_native::Vector3& p, const stellar_native::Vector3& center,
                    Viewport v, double radiusKm, Point* out, int margin = 0) {
    if (!out || v.width <= 0 || v.height <= 0 || v.width > 10000 || v.height > 10000 ||
        v.x < 0 || v.y < 0 || v.x > 100000 || v.y > 100000 || margin < 0 ||
        margin > 100 || !finite(radiusKm) || radiusKm <= 0) return false;
    double dx = p.x-center.x, dy = p.y-center.y;
    if (!finite(dx) || !finite(dy) || !finite(p.z) || !finite(center.z)) return false;
    double scale = (v.width < v.height ? v.width : v.height) * 0.5 / radiusKm;
    if (!finite(scale) || scale <= 0) return false;
    double x = v.x + v.width * 0.5 + dx * scale;
    double y = v.y + v.height * 0.5 - dy * scale;
    if (!finite(x) || !finite(y) || x < v.x+margin || y < v.y+margin ||
        x >= v.x+v.width-margin || y >= v.y+v.height-margin) return false;
    out->x = static_cast<int>(x + 0.5);
    out->y = static_cast<int>(y + 0.5);
    return out->x < v.x+v.width-margin && out->y < v.y+v.height-margin;
}
// A hit shared by multiple markers is deliberately ambiguous.
inline int hit(const Point* points, const bool* visible, unsigned count, int x, int y) {
    if (!points || !visible || count > 6 || x < 0 || y < 0 || x > 100000 || y > 100000) return -1;
    int found = -1;
    for (unsigned i=0; i<count; ++i) {
        if (!visible[i]) continue;
        long long dx = static_cast<long long>(points[i].x)-x;
        long long dy = static_cast<long long>(points[i].y)-y;
        if (dx >= -7 && dx <= 7 && dy >= -7 && dy <= 7) {
            if (found >= 0) return -1;
            found = static_cast<int>(i);
        }
    }
    return found;
}
}
