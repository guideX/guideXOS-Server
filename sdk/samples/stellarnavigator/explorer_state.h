#pragma once

#include <stdint.h>

namespace stellar_explorer {

static const uint32_t kMaximumTargets = 6u;
static const double kDefaultEpochEtTdbSeconds = 0.0;
static const double kSecondsPerDay = 86400.0;

struct TargetOption {
    int32_t naifId;
    const char* label;
};

struct State {
    uint32_t selectedTargetIndex;
    double etTdbSeconds;
};

inline const TargetOption* targetOptions() {
    static const TargetOption options[kMaximumTargets] = {
        { 10, "Sun" },
        { 399, "Earth geocenter" },
        { 301, "Moon" },
        { 4, "Mars system barycenter" },
        { 5, "Jupiter system barycenter" },
        { 3, "Earth-Moon barycenter" }
    };
    return options;
}

inline const char* centerLabel(int32_t naifId) {
    if (naifId == 0) return "Solar-system barycenter";
    const TargetOption* options = targetOptions();
    for (uint32_t i = 0; i < kMaximumTargets; ++i)
        if (options[i].naifId == naifId) return options[i].label;
    return "unsupported center";
}

inline bool initialize(State* state, uint32_t targetCount) {
    if (!state || targetCount == 0u || targetCount > kMaximumTargets) return false;
    state->selectedTargetIndex = targetCount > 1u ? 1u : 0u;
    state->etTdbSeconds = kDefaultEpochEtTdbSeconds;
    return true;
}

inline bool selectTarget(State* state, uint32_t index, uint32_t targetCount) {
    if (!state || targetCount == 0u || targetCount > kMaximumTargets || index >= targetCount)
        return false;
    state->selectedTargetIndex = index;
    return true;
}

inline bool stepTarget(State* state, int32_t direction, uint32_t targetCount) {
    if (!state || (direction != -1 && direction != 1) || targetCount == 0u ||
        targetCount > kMaximumTargets || state->selectedTargetIndex >= targetCount)
        return false;
    if (direction < 0) {
        state->selectedTargetIndex = state->selectedTargetIndex == 0u
            ? targetCount - 1u : state->selectedTargetIndex - 1u;
    } else {
        state->selectedTargetIndex = state->selectedTargetIndex + 1u == targetCount
            ? 0u : state->selectedTargetIndex + 1u;
    }
    return true;
}

inline bool stepEpoch(State* state, int32_t dayDirection) {
    if (!state || (dayDirection != -1 && dayDirection != 1) ||
        state->etTdbSeconds != state->etTdbSeconds ||
        state->etTdbSeconds > 1.7976931348623157e308 ||
        state->etTdbSeconds < -1.7976931348623157e308)
        return false;
    const double next = state->etTdbSeconds +
        static_cast<double>(dayDirection) * kSecondsPerDay;
    if (next != next || next > 1.7976931348623157e308 ||
        next < -1.7976931348623157e308 || next == state->etTdbSeconds)
        return false;
    state->etTdbSeconds = next;
    return true;
}

inline bool resetEpoch(State* state) {
    if (!state) return false;
    state->etTdbSeconds = kDefaultEpochEtTdbSeconds;
    return true;
}

} // namespace stellar_explorer
