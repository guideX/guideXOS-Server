#pragma once

#include "position_view.h"

namespace stellar_frame {
enum class Projection { Equatorial, Ecliptic };

// Fixed IAU 1976 J2000 mean obliquity, 84381.448 arcseconds.
// Constants are cos/sin of epsilon in radians, evaluated offline.
static const double kObliquityArcseconds = 84381.448;
static const double kCosEpsilon = 0.9174820620691818;
static const double kSinEpsilon = 0.3977771559319137;

inline bool rotate(const stellar_native::Vector3& p, bool inverse,
                   stellar_native::Vector3* out) {
    if (!out || !stellar_view::finite(p.x) || !stellar_view::finite(p.y) ||
        !stellar_view::finite(p.z)) return false;
    const double s = inverse ? -kSinEpsilon : kSinEpsilon;
    const stellar_native::Vector3 q = {p.x, kCosEpsilon*p.y + s*p.z,
                                           -s*p.y + kCosEpsilon*p.z};
    if (!stellar_view::finite(q.y) || !stellar_view::finite(q.z)) return false;
    *out = q;
    return true;
}

inline bool displayVector(const stellar_native::Vector3& relative, Projection projection,
                          stellar_native::Vector3* out) {
    if (!out) return false;
    if (projection == Projection::Ecliptic) return rotate(relative, false, out);
    if (projection != Projection::Equatorial || !stellar_view::finite(relative.x) ||
        !stellar_view::finite(relative.y) || !stellar_view::finite(relative.z)) return false;
    *out = relative;
    return true;
}

inline bool mapPoint(const stellar_native::Vector3& target, const stellar_native::Vector3& origin,
                     Projection projection, stellar_view::Viewport viewport, double radius,
                     stellar_view::Point* point, int margin = 0) {
    stellar_native::Vector3 relative={}, displayed={}, zero={};
    return stellar_view::relative(target, origin, &relative) &&
        displayVector(relative, projection, &displayed) &&
        stellar_view::project(displayed, zero, viewport, radius, point, margin);
}

inline bool mapSegment(const stellar_native::Vector3& a, const stellar_native::Vector3& b,
                       Projection projection, stellar_view::Viewport viewport, double radius,
                       stellar_view::Point* first, stellar_view::Point* last) {
    stellar_native::Vector3 x={}, y={};
    return displayVector(a, projection, &x) && displayVector(b, projection, &y) &&
        stellar_view::projectSegment(x, y, viewport, radius, first, last);
}
}
