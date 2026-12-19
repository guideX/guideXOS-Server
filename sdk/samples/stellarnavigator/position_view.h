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
// Clip in floating-point screen space before any integer conversion. The
// viewport bounds are inclusive pixel centers.
inline bool clipTest(double p, double q, double* enter, double* leave) {
    if (p == 0) return q >= 0;
    const double r = q / p;
    if (!finite(r)) return false;
    if (p < 0) {
        if (r > *leave) return false;
        if (r > *enter) *enter = r;
    } else {
        if (r < *enter) return false;
        if (r < *leave) *leave = r;
    }
    return true;
}
inline bool projectSegment(const stellar_native::Vector3& a, const stellar_native::Vector3& b,
                           Viewport v, double radiusKm, Point* first, Point* last) {
    if (!first || !last || v.width <= 0 || v.height <= 0 || v.width > 10000 ||
        v.height > 10000 || v.x < 0 || v.y < 0 || v.x > 100000 || v.y > 100000 ||
        !finite(radiusKm) || radiusKm <= 0 || !finite(a.x) || !finite(a.y) ||
        !finite(a.z) || !finite(b.x) || !finite(b.y) || !finite(b.z)) return false;
    const double scale = (v.width < v.height ? v.width : v.height) * 0.5 / radiusKm;
    const double x = v.x + v.width * 0.5 + a.x * scale;
    const double y = v.y + v.height * 0.5 - a.y * scale;
    const double dx = (b.x - a.x) * scale, dy = (a.y - b.y) * scale;
    if (!finite(scale) || scale <= 0 || !finite(x) || !finite(y) ||
        !finite(dx) || !finite(dy)) return false;
    double enter=0, leave=1;
    const int right=v.x+v.width-1, bottom=v.y+v.height-1;
    if (!clipTest(-dx,x-v.x,&enter,&leave) || !clipTest(dx,right-x,&enter,&leave) ||
        !clipTest(-dy,y-v.y,&enter,&leave) || !clipTest(dy,bottom-y,&enter,&leave)) return false;
    const double xs[2]={x+enter*dx,x+leave*dx}, ys[2]={y+enter*dy,y+leave*dy};
    Point* out[2]={first,last};
    for (unsigned i=0;i<2;++i) {
        if (!finite(xs[i]) || !finite(ys[i])) return false;
        double px=xs[i] < v.x ? v.x : (xs[i] > right ? right : xs[i]);
        double py=ys[i] < v.y ? v.y : (ys[i] > bottom ? bottom : ys[i]);
        out[i]->x=static_cast<int>(px+0.5);
        out[i]->y=static_cast<int>(py+0.5);
    }
    return true;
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
