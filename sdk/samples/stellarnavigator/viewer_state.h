#pragma once

#include "playback.h"
#include "trajectory.h"

namespace stellar_viewer {

using stellar_native::Error;

struct Coverage {
    double first;
    double last;
};

struct Frame {
    stellar_native::Vector3 ssb[stellar_explorer::kMaximumTargets];
};

inline void copyFrame(Frame& result, const Frame& source, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) result.ssb[i] = source.ssb[i];
}

inline Error coverage(const stellar_native::Context* context, const int32_t* ids,
                      uint32_t count, Coverage& result) {
    result = {-1.7976931348623157e308, 1.7976931348623157e308};
    for (uint32_t i = 0; i < count; ++i) {
        double first, last;
        const Error error = stellar_native::positionCoverage(context, ids[i], &first, &last);
        if (error != Error::Ok) return error;
        if (first > result.first) result.first = first;
        if (last < result.last) result.last = last;
    }
    return result.first <= result.last ? Error::Ok : Error::EpochOutOfCoverage;
}

inline Error evaluate(const stellar_native::Context* context, const int32_t* ids,
                      uint32_t count, Coverage bounds, double et,
                      stellar_native::RecordCache& records, Frame& result) {
    if (!stellar_view::finite(et)) return Error::InvalidEpoch;
    if (et < bounds.first || et > bounds.last) return Error::EpochOutOfCoverage;
    Frame next;
    for (uint32_t i = 0; i < count; ++i) {
        const Error error = stellar_native::evaluatePositionCached(
            context, ids[i], et, &next.ssb[i], &records);
        if (error != Error::Ok) return error;
    }
    copyFrame(result, next, count);
    return Error::Ok;
}

// Only the selected slot is rendered. A playback proposal samples into the
// other slot so the displayed frame and complete trail can change together.
struct Trails {
    stellar_trail::Trail slots[2];
    unsigned visible;

    stellar_trail::Trail& current() { return slots[visible]; }
    const stellar_trail::Trail& current() const { return slots[visible]; }
    stellar_trail::Trail& pending() { return slots[1u - visible]; }

    void clear() {
        visible = 0;
        stellar_trail::clear(&slots[0]);
        stellar_trail::clear(&slots[1]);
    }
    void publish() { visible = 1u - visible; }
};

inline bool publishable(stellar_trail::Status status) {
    return status == stellar_trail::Status::Off || status == stellar_trail::Status::Ready ||
        status == stellar_trail::Status::Coverage;
}

} // namespace stellar_viewer
