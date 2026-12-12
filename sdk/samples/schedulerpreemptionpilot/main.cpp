#include <guidexos/abi.h>
#include <guidexos/scheduler.h>
#include <stddef.h>

namespace {

static const uint64_t kExpectedPassChecksum = 0xE74DA1AC535EAC4Dull;
static const uint64_t kMarker = 0x5345435552495459ull;
static const uint64_t kIterationsPerPass = 8000000ull;
static const uint64_t kMaximumPasses = 64ull;
static const uint32_t kMaximumEventPolls = 50u;
static const uint64_t kRflagsTestMask = 0xAD5ull;
static const uint64_t kRflagsArithmeticMask = 0x8D5ull;

#ifndef SECURITY3G_RFLAGS_PROBE_ITERATIONS
#define SECURITY3G_RFLAGS_PROBE_ITERATIONS 50000000ull
#endif

static const uint64_t kRflagsProbeIterations =
    SECURITY3G_RFLAGS_PROBE_ITERATIONS;

#ifndef SECURITY3G_PILOT_PASSES
#define SECURITY3G_PILOT_PASSES 32
#endif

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
static_assert(sizeof(WorkloadResult) == 80u,
    "The SECURITY3G workload result layout must match workload.S");
static_assert(offsetof(WorkloadResult, iterationsRun) == 24u &&
              offsetof(WorkloadResult, rflagsIfEntry) == 32u &&
              offsetof(WorkloadResult, rflagsIfMidpoint) == 40u &&
              offsetof(WorkloadResult, rflagsIfExit) == 48u &&
              offsetof(WorkloadResult, tscStart) == 56u &&
              offsetof(WorkloadResult, tscEnd) == 64u &&
              offsetof(WorkloadResult, gprProofMask) == 72u,
    "The SECURITY3G workload result offsets must match workload.S");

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
              offsetof(RflagsProbeResult, finalFlags) == 16u &&
              offsetof(RflagsProbeResult, restoredFlags) == 24u &&
              offsetof(RflagsProbeResult, iterationsRun) == 32u &&
              offsetof(RflagsProbeResult, requestedArithmeticFlags) == 40u &&
              offsetof(RflagsProbeResult, status) == 52u,
    "The SECURITY3G RFLAGS probe result layout must match workload.S");

extern "C" void GX_CALL security3g_run_workload(WorkloadResult* result,
                                                 uint64_t passes);
extern "C" int GX_CALL security3g_run_rflags_probe(
    RflagsProbeResult* result, uint64_t iterations, uint32_t pattern);
extern "C" char security3g_rflags_loop_begin[];
extern "C" char security3g_rflags_loop_end[];

static void clear_event(gx_event* event)
{
    if (!event) return;
    event->size = sizeof(*event);
    event->type = GX_EVENT_NONE;
    event->window = 0u;
    event->param1 = 0;
    event->param2 = 0;
    event->param3 = 0;
    event->param4 = 0;
}

static uint64_t guest_tsc_frequency_hz()
{
    uint32_t eax = 0u, ebx = 0u, ecx = 0u, edx = 0u;
    asm volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
        : "a"(0u), "c"(0u) : "memory");
    const uint32_t maximumLeaf = eax;
    if (maximumLeaf >= 0x15u) {
        eax = 0x15u;
        ecx = 0u;
        asm volatile("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx)
            : : "memory");
        if (eax != 0u && ebx != 0u && ecx != 0u)
            return (static_cast<uint64_t>(ecx) * ebx) / eax;
    }
    if (maximumLeaf >= 0x16u) {
        eax = 0x16u;
        ecx = 0u;
        asm volatile("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx)
            : : "memory");
        if (eax != 0u) return static_cast<uint64_t>(eax) * 1000000u;
    }
    return 0u;
}

static void to_hex(uint64_t value, char* output, uint32_t capacity)
{
    static const char digits[] = "0123456789ABCDEF";
    if (!output || capacity < 19u) return;
    output[0] = '0';
    output[1] = 'x';
    for (uint32_t i = 0u; i < 16u; ++i) {
        const uint32_t shift = (15u - i) * 4u;
        output[i + 2u] = digits[(value >> shift) & 0xFu];
    }
    output[18] = '\0';
}

static uint32_t append_text(char* output, uint32_t offset, uint32_t capacity,
                            const char* value)
{
    if (!output || !value || offset >= capacity) return offset;
    while (*value && offset + 1u < capacity) output[offset++] = *value++;
    output[offset] = '\0';
    return offset;
}

static uint32_t append_hex(char* output, uint32_t offset, uint32_t capacity,
                           uint64_t value)
{
    char text[19] = {};
    to_hex(value, text, sizeof(text));
    return append_text(output, offset, capacity, text);
}

static bool run_rflags_probe(gx_app_context* context,
                             const gx_host_calls* host,
                             uint32_t pattern,
                             uint64_t expectedArithmeticFlags)
{
    RflagsProbeResult result;
    result.originalFlags = 0u;
    result.initialFlags = 0u;
    result.finalFlags = 0u;
    result.restoredFlags = 0u;
    result.iterationsRun = 0u;
    result.requestedArithmeticFlags = 0u;
    result.pattern = 0u;
    result.status = 0u;
    char beginLine[160];
    uint32_t offset = append_text(beginLine, 0u, sizeof(beginLine),
        "SECURITY3G-R10-PROBE-BEGIN pattern=");
    offset = append_hex(beginLine, offset, sizeof(beginLine), pattern);
    offset = append_text(beginLine, offset, sizeof(beginLine), " loopBegin=");
    offset = append_hex(beginLine, offset, sizeof(beginLine),
        reinterpret_cast<uintptr_t>(security3g_rflags_loop_begin));
    offset = append_text(beginLine, offset, sizeof(beginLine), " loopEnd=");
    append_hex(beginLine, offset, sizeof(beginLine),
        reinterpret_cast<uintptr_t>(security3g_rflags_loop_end));

    const bool armed = host->log(context, beginLine) == GX_OK;
    const int assemblyStatus = armed
        ? security3g_run_rflags_probe(&result, kRflagsProbeIterations, pattern)
        : 0;
    const gx_result boundaryResult = armed
        ? host->log(context, "SECURITY3G-R10-PROBE-END")
        : GX_ERROR_INTERNAL;
    const uint64_t expectedFlags = expectedArithmeticFlags | 0x200ull;
    const uint64_t restoreMask = kRflagsTestMask | 0x400ull | 0x100ull |
        0x3000ull | 0x2ull;
    const bool passed = armed && assemblyStatus == 1 &&
        boundaryResult == GX_OK && result.pattern == pattern &&
        result.status == 1u && result.iterationsRun == kRflagsProbeIterations &&
        result.requestedArithmeticFlags ==
            (expectedArithmeticFlags & kRflagsArithmeticMask) &&
        (result.originalFlags & 0x200ull) != 0u &&
        (result.originalFlags & (0x400ull | 0x100ull)) == 0u &&
        (result.initialFlags & kRflagsTestMask) == expectedFlags &&
        (result.finalFlags & kRflagsTestMask) == expectedFlags &&
        ((result.restoredFlags ^ result.originalFlags) & restoreMask) == 0u &&
        (result.restoredFlags & (0x400ull | 0x100ull)) == 0u;

    char resultLine[384];
    offset = append_text(resultLine, 0u, sizeof(resultLine),
        "SECURITY3G-R10-RFLAGS pattern=");
    offset = append_hex(resultLine, offset, sizeof(resultLine), pattern);
    offset = append_text(resultLine, offset, sizeof(resultLine), " requested=");
    offset = append_hex(resultLine, offset, sizeof(resultLine), expectedFlags);
    offset = append_text(resultLine, offset, sizeof(resultLine), " original=");
    offset = append_hex(resultLine, offset, sizeof(resultLine), result.originalFlags);
    offset = append_text(resultLine, offset, sizeof(resultLine), " initial=");
    offset = append_hex(resultLine, offset, sizeof(resultLine), result.initialFlags);
    offset = append_text(resultLine, offset, sizeof(resultLine), " final=");
    offset = append_hex(resultLine, offset, sizeof(resultLine), result.finalFlags);
    offset = append_text(resultLine, offset, sizeof(resultLine), " restored=");
    offset = append_hex(resultLine, offset, sizeof(resultLine), result.restoredFlags);
    offset = append_text(resultLine, offset, sizeof(resultLine), " mask=0x0000000000000AD5 DF=");
    offset = append_hex(resultLine, offset, sizeof(resultLine),
        result.restoredFlags & 0x400ull);
    offset = append_text(resultLine, offset, sizeof(resultLine), " status=");
    append_text(resultLine, offset, sizeof(resultLine), passed ? "PASS" : "FAIL");
    (void)host->log(context, resultLine);
    return passed;
}

} // namespace

extern "C" gx_result GX_CALL gx_main(gx_app_context* context)
{
    if (!context || !context->host) return GX_ERROR_INVALID_ARGUMENT;
    const gx_host_calls* host = context->host;
    if (!host->request_window || !host->draw_text || !host->poll_event ||
        !host->log) return GX_ERROR_UNSUPPORTED;

    gx_handle window = 0u;
    const gx_result createResult = host->request_window(
        context, "SECURITY3G Timer Preemption Pilot", 600, 300, &window);
    if (createResult != GX_OK) return createResult;
    (void)host->draw_text(context, window, 18, 34,
        "Bounded Native ELF CPU workload; no yield during measurement");
    (void)host->draw_text(context, window, 18, 66,
        "A hardware timer should run the system service and resume this task");
    (void)host->draw_text(context, window, 18, 98,
        "After the checksum, use Escape or close this window");

    // The runtime recognizes these two host-log markers to bound the
    // measured interval. There are no host calls or cooperative yields in
    // the deterministic loop between them.
    volatile uint64_t stackLocalProof = 0x533347535441434Bull;
    WorkloadResult workload = {};
    const uint64_t tscFrequencyHz = guest_tsc_frequency_hz();
    uint64_t passes = SECURITY3G_PILOT_PASSES;
    if (passes == 0u) passes = 1u;
    if (passes > kMaximumPasses) passes = kMaximumPasses;
    if (host->log(context, "SECURITY3G-NONYIELD-BEGIN") != GX_OK)
        return GX_ERROR_INTERNAL;

    const bool rflagsPatternOnePassed = run_rflags_probe(
        context, host, 1u, 0x55ull);
    const bool rflagsPatternTwoPassed = run_rflags_probe(
        context, host, 2u, 0x890ull);
    security3g_run_workload(&workload, passes);
    if (host->log(context, "SECURITY3G-NONYIELD-END") != GX_OK)
        return GX_ERROR_INTERNAL;

    const uint64_t expectedChecksum = kExpectedPassChecksum * passes;
    const uint64_t tscDelta = workload.tscEnd >= workload.tscStart
        ? workload.tscEnd - workload.tscStart : 0u;
    const uint64_t elapsedMicroseconds = tscFrequencyHz != 0u
        ? ((tscDelta / tscFrequencyHz) * 1000000u +
           ((tscDelta % tscFrequencyHz) * 1000000u) / tscFrequencyHz)
        : 0u;
    const bool workloadPassed = workload.checksum == expectedChecksum &&
        rflagsPatternOnePassed && rflagsPatternTwoPassed &&
        workload.observedXmm6 == kMarker &&
        (workload.xstateProofMask & 1u) != 0u &&
        workload.gprProofMask == 0xFFu &&
        workload.iterationsRun == kIterationsPerPass * passes &&
        workload.rflagsIfEntry == 0x200u &&
        workload.rflagsIfMidpoint == 0x200u &&
        workload.rflagsIfExit == 0x200u &&
        workload.tscEnd >= workload.tscStart &&
        stackLocalProof == 0x533347535441434Bull;

    char measurementLine[384];
    uint32_t measurementOffset = append_text(measurementLine, 0u,
        sizeof(measurementLine), "SECURITY3G-R6-WORKLOAD passes=");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), passes);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), " iterations=");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), workload.iterationsRun);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), " tscStart=");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), workload.tscStart);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), " tscEnd=");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), workload.tscEnd);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), " tscDelta=");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), tscDelta);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), " tscHz=");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), tscFrequencyHz);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), " elapsedUs=");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), elapsedMicroseconds);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), " IF=");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), workload.rflagsIfEntry);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), "/");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), workload.rflagsIfMidpoint);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), "/");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), workload.rflagsIfExit);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), " gprMask=");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), workload.gprProofMask);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), " xstateMask=");
    measurementOffset = append_hex(measurementLine, measurementOffset,
        sizeof(measurementLine), workload.xstateProofMask);
    measurementOffset = append_text(measurementLine, measurementOffset,
        sizeof(measurementLine), " checksum=");
    append_hex(measurementLine, measurementOffset, sizeof(measurementLine),
        workload.checksum);
    host->log(context, measurementLine);

    char checksumText[19] = {};
    (void)host->draw_text(context, window, 18, 142,
        workloadPassed ? ((workload.xstateProofMask & 2u)
            ? "Checksum, XMM6 and YMM6 state preserved"
            : "Checksum and XMM6 state preserved; AVX unavailable")
            : "CPU state check failed");
    to_hex(workload.checksum, checksumText, sizeof(checksumText));
    (void)host->draw_text(context, window, 18, 174, checksumText);
    char xstateText[19] = {};
    to_hex(workload.xstateProofMask, xstateText, sizeof(xstateText));
    (void)host->draw_text(context, window, 18, 206, xstateText);
    host->log(context, workloadPassed
        ? ((workload.xstateProofMask & 2u)
            ? "SECURITY3G bounded checksum, XMM6 and YMM6 proofs passed"
            : "SECURITY3G bounded checksum and XMM6 proofs passed; AVX unavailable")
        : "SECURITY3G bounded no-yield workload or SIMD proof failed");

    if (!workloadPassed) return GX_ERROR_INTERNAL;

    for (uint32_t poll = 0u; poll < kMaximumEventPolls; ++poll) {
        gx_event event;
        clear_event(&event);
        const gx_result pollResult = host->poll_event(context, &event, 100);
        if (pollResult != GX_OK && pollResult != GX_ERROR_TIMEOUT)
            return pollResult;
        if (pollResult == GX_OK && event.window == window &&
            (event.type == GX_EVENT_WINDOW_CLOSE ||
             (event.type == GX_EVENT_KEY && event.param1 == 27 &&
              event.param2 == GX_KEY_ACTION_DOWN))) break;
    }

    host->log(context, "SECURITY3G bounded preemption pilot returning normally");
    return GX_OK;
}
