#include <guidexos/abi.h>
#include <guidexos/recovery.h>
#include <guidexos/scheduler.h>
#include <stddef.h>

namespace {

static const uint64_t kExpectedPassChecksum = 0xE74DA1AC535EAC4Dull;
static const uint64_t kXmmMarker = 0x5345435552495459ull;
static const uint64_t kIterationsPerPass = 8000000ull;
static const uint64_t kMaximumPasses = 64ull;
static const uint64_t kRflagsIterations = 200000000ull;
static const uint64_t kRflagsMask = 0xAD5ull;
static const uint64_t kRflagsArithmeticMask = 0x8D5ull;
static const uint32_t kAckProgressDelayMs = 500u;
static const uint32_t kAckWaitIterationLimit = 64u;

#ifndef SECURITY3G_PILOT_PASSES
#error SECURITY3G_PILOT_PASSES must be supplied by the fixed diagnostic profile
#endif
#ifndef SECURITY3G_RFLAGS_PROBE_ITERATIONS
#error SECURITY3G_RFLAGS_PROBE_ITERATIONS must be supplied by the fixed diagnostic profile
#endif
static_assert(SECURITY3G_PILOT_PASSES == 64,
    "The SECURITY3H3R1 pilot pass count is fixed at its reviewed bound");
static_assert(SECURITY3G_RFLAGS_PROBE_ITERATIONS == kRflagsIterations,
    "The SECURITY3H3R1 RFLAGS count is fixed at its reviewed bound");

struct WorkloadResult {
    uint64_t checksum;
    uint64_t observedXmm6;
    uint32_t xstateProofMask;
    uint32_t reserved;
    uint64_t iterationsRun;
    uint64_t rflagsIfEntry;
    uint64_t rflagsIfMidpoint;
    uint64_t rflagsIfExit;
    uint64_t tscStart;
    uint64_t tscEnd;
    uint32_t gprProofMask;
    uint32_t padding;
};
static_assert(sizeof(WorkloadResult) == 80u &&
              offsetof(WorkloadResult, iterationsRun) == 24u &&
              offsetof(WorkloadResult, rflagsIfEntry) == 32u &&
              offsetof(WorkloadResult, tscStart) == 56u &&
              offsetof(WorkloadResult, gprProofMask) == 72u,
    "The SECURITY3G assembly result layout must remain unchanged");

struct RflagsProbeResult {
    uint64_t originalFlags;
    uint64_t initialFlags;
    uint64_t finalFlags;
    uint64_t restoredFlags;
    uint64_t iterationsRun;
    uint64_t requestedArithmeticFlags;
    uint32_t pattern;
    uint32_t status;
};
static_assert(sizeof(RflagsProbeResult) == 56u &&
              offsetof(RflagsProbeResult, initialFlags) == 8u &&
              offsetof(RflagsProbeResult, status) == 52u,
    "The SECURITY3G RFLAGS result layout must remain unchanged");

extern "C" void GX_CALL security3g_run_workload(WorkloadResult* result,
                                                 uint64_t passes);
extern "C" int GX_CALL security3g_run_rflags_probe(
    RflagsProbeResult* result, uint64_t iterations, uint32_t pattern);

static bool run_rflags_probe(uint32_t pattern, uint64_t arithmeticFlags)
{
    RflagsProbeResult result{};
    const int status = security3g_run_rflags_probe(
        &result, kRflagsIterations, pattern);
    const uint64_t expectedFlags = arithmeticFlags | 0x200ull;
    const uint64_t restoreMask = kRflagsMask | 0x400ull | 0x100ull |
        0x3000ull | 0x2ull;
    return status == 1 && result.status == 1u &&
        result.pattern == pattern && result.iterationsRun == kRflagsIterations &&
        result.requestedArithmeticFlags == (arithmeticFlags & kRflagsArithmeticMask) &&
        (result.originalFlags & 0x200ull) != 0u &&
        (result.originalFlags & (0x400ull | 0x100ull)) == 0u &&
        (result.initialFlags & kRflagsMask) == expectedFlags &&
        (result.finalFlags & kRflagsMask) == expectedFlags &&
        ((result.restoredFlags ^ result.originalFlags) & restoreMask) == 0u &&
        (result.restoredFlags & (0x400ull | 0x100ull)) == 0u;
}

static uint64_t elapsed_since(uint64_t now, uint64_t start)
{
    return now >= start ? now - start : UINT64_MAX;
}

static bool await_progress_delay(const gx_host_calls* host,
                                 gx_app_context* context)
{
    const uint64_t start = host->get_ticks_ms(context);
    for (uint32_t i = 0; i < kAckWaitIterationLimit; ++i) {
        const uint64_t elapsed = elapsed_since(host->get_ticks_ms(context), start);
        if (elapsed >= kAckProgressDelayMs) return true;
        const uint64_t remaining = kAckProgressDelayMs - elapsed;
        gx_event event{};
        const gx_result poll = host->poll_event(context, &event,
            static_cast<int>(remaining));
        if (poll != GX_OK && poll != GX_ERROR_TIMEOUT) return false;
    }
    return elapsed_since(host->get_ticks_ms(context), start) >= kAckProgressDelayMs;
}

} // namespace

extern "C" gx_result GX_CALL gx_main(gx_app_context* context)
{
    if (!context || !context->host) return GX_ERROR_INVALID_ARGUMENT;
    const gx_host_calls* host = context->host;
    if (!host->request_window || !host->draw_text || !host->present_frame ||
        !host->get_ticks_ms || !host->log || !host->recovery_enable ||
        !host->recovery_poll || !host->recovery_ack || !host->yield ||
        !host->poll_event)
        return GX_ERROR_UNSUPPORTED;

    gx_handle window = 0u;
    gx_result result = host->request_window(
        context, "SECURITY3H-3R1 Non-Yielding Recovery Pilot", 600, 300, &window);
    if (result != GX_OK) return result;
    (void)host->draw_text(context, window, 18, 34,
        "Bounded non-yielding Native ELF diagnostic");
    (void)host->draw_text(context, window, 18, 66,
        "Recovery requests are polled after the measured interval");

    result = host->recovery_enable(context, GX_RECOVERY_VERSION);
    if (result != GX_OK) return result;
    static uint32_t pixels[320u * 200u];
    result = host->present_frame(context, window, 0, 0, 320, 200,
        1280, 1, pixels, sizeof(pixels));
    if (result != GX_OK) return result;

    // The constants are compile-time fixed: two RFLAGS loops of 200,000,000
    // iterations and 64 checksum passes of 8,000,000 iterations. The region
    // between these markers makes no host calls and performs no scheduler yield.
    volatile uint64_t stackLocalProof = 0x5333483352315354ull;
    if (host->log(context, "SECURITY3G-NONYIELD-BEGIN") != GX_OK)
        return GX_ERROR_INTERNAL;
    const bool rflagsOne = run_rflags_probe(1u, 0x55ull);
    const bool rflagsTwo = run_rflags_probe(2u, 0x890ull);
    WorkloadResult workload{};
    security3g_run_workload(&workload, SECURITY3G_PILOT_PASSES);
    if (host->log(context, "SECURITY3G-NONYIELD-END") != GX_OK)
        return GX_ERROR_INTERNAL;

    const bool workloadPassed = rflagsOne && rflagsTwo &&
        workload.checksum == kExpectedPassChecksum * SECURITY3G_PILOT_PASSES &&
        workload.observedXmm6 == kXmmMarker &&
        (workload.xstateProofMask & 1u) != 0u &&
        workload.gprProofMask == 0xffu &&
        workload.iterationsRun == kIterationsPerPass * SECURITY3G_PILOT_PASSES &&
        workload.rflagsIfEntry == 0x200u &&
        workload.rflagsIfMidpoint == 0x200u &&
        workload.rflagsIfExit == 0x200u &&
        workload.tscEnd >= workload.tscStart &&
        stackLocalProof == 0x5333483352315354ull;
    if (!workloadPassed) {
        (void)host->log(context, "SECURITY3H3R1 bounded workload or saved-state proof failed");
        return GX_ERROR_INTERNAL;
    }
    if (host->log(context, "SECURITY3H3R1 measured non-yielding workload passed") != GX_OK)
        return GX_ERROR_INTERNAL;

    gx_recovery_request_v1 request{};
    request.size = sizeof(request);
    request.version = GX_RECOVERY_VERSION;
    result = host->recovery_poll(context, &request);
    if (result == GX_ERROR_NOT_FOUND) {
        (void)host->log(context, "SECURITY3H3R1 first cooperative recovery poll found no request");
        const uint64_t waitStart = host->get_ticks_ms(context);
        bool found = false;
        for (uint32_t i = 0; i < 1500u; ++i) {
            result = gx_app_yield(context);
            if (result != GX_OK) return result;
            request = gx_recovery_request_v1{};
            request.size = sizeof(request);
            request.version = GX_RECOVERY_VERSION;
            result = host->recovery_poll(context, &request);
            if (result == GX_OK) { found = true; break; }
            if (result != GX_ERROR_NOT_FOUND) return result;
            if (elapsed_since(host->get_ticks_ms(context), waitStart) >= 15000u)
                break;
        }
        if (!found) return GX_ERROR_TIMEOUT;
    } else if (result != GX_OK) {
        return result;
    }

    if (request.action != GX_RECOVERY_SAFE_CHECKPOINT)
        return GX_ERROR_UNSUPPORTED;
    result = host->recovery_ack(context, request.token, GX_RECOVERY_ACCEPT);
    if (result != GX_OK) return result;
    if (!await_progress_delay(host, context)) {
        (void)host->log(context, "SECURITY3H3R1 acknowledgement wait exceeded its fixed poll bound");
        return GX_ERROR_TIMEOUT;
    }

    for (uint32_t i = 0; i < 320u * 200u; ++i) pixels[i] = 0x00336699u;
    result = host->present_frame(context, window, 0, 0, 320, 200,
        1280, 1, pixels, sizeof(pixels));
    if (result != GX_OK) return result;
    for (uint32_t i = 0; i < 3u; ++i) {
        result = gx_app_yield(context);
        if (result != GX_OK) return result;
    }
    (void)host->log(context, "SECURITY3H3R1 fixture completed normally after progress");
    return GX_OK;
}
