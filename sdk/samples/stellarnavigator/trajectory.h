#pragma once
#include "ephemeris_core.h"
#include "explorer_state.h"
#include "position_view.h"

namespace stellar_trail {
// One selected target, 64 equal intervals on each side of the display epoch.
static const uint32_t kHalfIntervals = 64u;
static const uint32_t kSamples = 2u * kHalfIntervals + 1u;
static const uint32_t kBatch = 4u;
enum class Duration : uint32_t { Off, Short, Medium, Long, Extended, Count };
enum class Status { Off, Sampling, Ready, Unsupported, InvalidEpoch, Coverage,
                    ReadFailure, InvalidCoordinates, NotInitialized, DurationUnavailable };
inline double days(Duration d) {
    switch (d) {
    case Duration::Short: return 7;
    case Duration::Medium: return 30;
    case Duration::Long: return 365;
    case Duration::Extended: return 1826;
    default: return 0;
    }
}
inline const char* label(Duration d) {
    switch (d) {
    case Duration::Short: return "7 days each";
    case Duration::Medium: return "30 days each";
    case Duration::Long: return "365 days each";
    case Duration::Extended: return "1826 days each";
    default: return "Off";
    }
}
inline Duration next(Duration d) {
    return static_cast<Duration>((static_cast<uint32_t>(d) + 1u) %
                                 static_cast<uint32_t>(Duration::Count));
}
inline Duration nextForMode(Duration d, stellar_view::Mode mode) {
    if (mode == stellar_view::Mode::EarthMoon && d == Duration::Medium) return Duration::Off;
    return next(d);
}
inline Duration forMode(Duration d, stellar_view::Mode mode) {
    return mode == stellar_view::Mode::EarthMoon && days(d) > 30 ? Duration::Medium : d;
}
inline bool supported(int32_t id) {
    const stellar_explorer::TargetOption* options = stellar_explorer::targetOptions();
    for (uint32_t i=0; i<stellar_explorer::kMaximumTargets; ++i)
        if (options[i].naifId == id) return true;
    return false;
}
struct Key {
    const stellar_native::Context* context;
    int32_t target;
    double epoch;
    Duration duration;
    stellar_view::Mode mode;
};
inline bool same(const Key& a, const Key& b) {
    return a.context == b.context && a.target == b.target && a.epoch == b.epoch &&
           a.duration == b.duration && a.mode == b.mode;
}
// Fixed caller-owned storage. No trail is published until all samples succeed.
struct Trail {
    Key key;
    Status status;
    uint32_t completed;
    uint32_t generations;
    stellar_native::Vector3 positions[kSamples];
};
inline void clear(Trail* trail) {
    if (!trail) return;
    trail->status = Status::Off;
    trail->completed = 0;
    trail->key = {};
}
inline double epochAt(const Key& key, uint32_t index) {
    return key.epoch + (static_cast<double>(index) - kHalfIntervals) *
        (days(key.duration) * stellar_explorer::kSecondsPerDay / kHalfIntervals);
}
inline Status translate(stellar_native::Error error) {
    switch (error) {
    case stellar_native::Error::BodyUnavailable: return Status::Unsupported;
    case stellar_native::Error::InvalidEpoch: return Status::InvalidEpoch;
    case stellar_native::Error::EpochOutOfCoverage: return Status::Coverage;
    case stellar_native::Error::ReadFailure: return Status::ReadFailure;
    case stellar_native::Error::NotInitialized: return Status::NotInitialized;
    default: return Status::InvalidCoordinates;
    }
}
inline void fail(Trail* t, Status status) {
    t->completed = 0;
    t->status = status;
}
inline void begin(Trail* t, const Key& key) {
    if (!t) return;
    if ((t->status == Status::Ready || t->status == Status::Sampling) && same(t->key,key)) return;
    clear(t);
    t->key = key;
    if (key.duration == Duration::Off) return;
    if (!supported(key.target)) { fail(t, Status::Unsupported); return; }
    if (!stellar_view::finite(key.epoch) || days(key.duration) <= 0 ||
        (key.mode != stellar_view::Mode::Overview && key.mode != stellar_view::Mode::EarthMoon)) {
        fail(t, Status::InvalidEpoch); return;
    }
    if (forMode(key.duration,key.mode) != key.duration) {
        fail(t,Status::DurationUnavailable); return;
    }
    const double first = epochAt(key,0), last = epochAt(key,kSamples-1);
    if (!stellar_view::finite(first) || !stellar_view::finite(last) ||
        first >= key.epoch || last <= key.epoch) { fail(t, Status::InvalidEpoch); return; }
    const int32_t origin = key.mode == stellar_view::Mode::Overview ? 10 : 3;
    const int32_t ids[2] = {key.target, origin};
    for (uint32_t i=0; i<2; ++i) {
        double lo=0, hi=0;
        const stellar_native::Error error = stellar_native::positionCoverage(key.context,ids[i],&lo,&hi);
        if (error != stellar_native::Error::Ok) { fail(t, translate(error)); return; }
        if (first < lo || last > hi) { fail(t, Status::Coverage); return; }
    }
    ++t->generations;
    t->status = Status::Sampling;
}
inline void advance(Trail* t, stellar_native::RecordCache* records) {
    if (!t || t->status != Status::Sampling) return;
    const Key& key = t->key;
    const int32_t origin = key.mode == stellar_view::Mode::Overview ? 10 : 3;
    for (uint32_t work=0; work<kBatch && t->completed<kSamples; ++work) {
        const double et = epochAt(key,t->completed);
        stellar_native::Vector3 target={}, center={}, relative={};
        stellar_native::Error error = stellar_native::evaluatePositionCached(
            key.context,origin,et,&center,records);
        if (error == stellar_native::Error::Ok) {
            if (key.target == origin) target = center;
            else error = stellar_native::evaluatePositionCached(key.context,key.target,et,&target,records);
        }
        if (error != stellar_native::Error::Ok) { fail(t, translate(error)); return; }
        if (!stellar_view::relative(target,center,&relative)) { fail(t,Status::InvalidCoordinates); return; }
        t->positions[t->completed++] = relative;
    }
    if (t->completed == kSamples) t->status = Status::Ready;
}
inline const char* statusText(Status s) {
    switch (s) {
    case Status::Off: return "Trail off";
    case Status::Sampling: return "Sampling DE440s";
    case Status::Ready: return "129 samples ready";
    case Status::Unsupported: return "Unsupported trail target";
    case Status::InvalidEpoch: return "Invalid trail epoch";
    case Status::Coverage: return "Trail outside DE440s coverage";
    case Status::ReadFailure: return "Trail ephemeris read failed";
    case Status::InvalidCoordinates: return "Invalid trail coordinates";
    case Status::NotInitialized: return "Trail data unavailable";
    case Status::DurationUnavailable: return "Duration unavailable in Focus";
    }
    return "Trail unavailable";
}
}
