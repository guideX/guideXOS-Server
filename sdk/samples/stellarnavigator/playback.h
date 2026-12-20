#pragma once

#include <stdint.h>

namespace stellar_playback {

constexpr uint64_t kFrameIntervalMs = 200;
constexpr uint64_t kMaxWakeMs = 500;
constexpr uint32_t kDefaultRate = 1;
constexpr int kForward = 1;
constexpr int kReverse = -1;

struct Rate {
    uint32_t tdbSecondsPerSecond;
    const char* label;
};
constexpr Rate kRates[] = {
    {3600, "1 h/s"}, {86400, "1 d/s"}, {604800, "7 d/s"}, {2592000, "30 d/s"}
};
constexpr uint32_t kRateCount = sizeof(kRates) / sizeof(kRates[0]);

enum class Stop { None, Coverage, ClockUnavailable, ClockInvalid, Evaluation, TrailFailure };

struct Clock {
    bool playing;
    int direction;
    uint32_t rate;
    Stop stop;
    double anchorEt;
    uint64_t lastTick;
    uint64_t elapsedMs;
    uint64_t settledMs;
    uint64_t discardedMs;
};

inline void reset(Clock& clock) {
    clock = {false, kForward, kDefaultRate, Stop::None, 0, 0, 0, 0, 0};
}

inline void pause(Clock& clock, Stop reason = Stop::None) {
    clock.playing = false;
    clock.stop = reason;
}

// Each continuous rate/direction interval uses the last published ET as its
// anchor. The elapsed milliseconds are summed before conversion to TDB seconds.
inline void start(Clock& clock, double et, uint64_t now) {
    clock.playing = true;
    clock.stop = Stop::None;
    clock.anchorEt = et;
    clock.lastTick = now;
    clock.elapsedMs = clock.settledMs = clock.discardedMs = 0;
}

inline bool observe(Clock& clock, uint64_t now) {
    if (!clock.playing) return false;
    const uint64_t elapsed = now - clock.lastTick;
    clock.lastTick = now;
    // Unsigned subtraction handles wrap. A delta beyond half the range also
    // covers a regressing clock, which cannot describe a valid wake interval.
    if (elapsed > UINT64_MAX / 2) {
        pause(clock, Stop::ClockInvalid);
        return false;
    }
    const uint64_t bounded = elapsed > kMaxWakeMs ? kMaxWakeMs : elapsed;
    clock.discardedMs += elapsed - bounded;
    clock.elapsedMs += bounded;
    return true;
}

inline bool due(const Clock& clock) {
    return clock.playing && clock.elapsedMs - clock.settledMs >= kFrameIntervalMs;
}

inline uint64_t frameElapsed(const Clock& clock) {
    return clock.elapsedMs - clock.elapsedMs % kFrameIntervalMs;
}

inline double epoch(const Clock& clock, uint64_t elapsedMs) {
    const double rate = kRates[clock.rate].tdbSecondsPerSecond;
    return clock.anchorEt + static_cast<double>(clock.direction) *
        (static_cast<double>(elapsedMs) * rate / 1000.0);
}

} // namespace stellar_playback
