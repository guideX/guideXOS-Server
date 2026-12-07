#pragma once

#include <stdint.h>

namespace kernel {
namespace amd64_extended_state {

static const uint64_t kXcr0X87 = 1ull << 0;
static const uint64_t kXcr0Sse = 1ull << 1;
static const uint64_t kXcr0Avx = 1ull << 2;
static const uint64_t kLegacyStateMask = kXcr0X87 | kXcr0Sse;
static const uint64_t kAvxStateMask = kLegacyStateMask | kXcr0Avx;
static const uint64_t kCr4OsFxsr = 1ull << 9;
static const uint64_t kCr4OsXsave = 1ull << 18;
static const uint64_t kCr0Em = 1ull << 2;
static const uint64_t kCr0Ts = 1ull << 3;
static const uint32_t kFxsaveBytes = 512u;
static const uint32_t kFxsaveAlignment = 16u;
static const uint32_t kXsaveAlignment = 64u;
static const uint32_t kDefaultMxcsrMask = 0x0000FFBFu;
static const uint32_t kDefaultMxcsr = 0x00001F80u;

enum class StateFormat : uint8_t {
    Unsupported = 0,
    Fxsave = 1,
    Xsave = 2
};

inline bool extended_state_active_after_isolation_handoff(
    bool extendedScenario, bool survivorResumeIssued)
{
    return extendedScenario && !survivorResumeIssued;
}

struct CpuFeatures {
    uint32_t maxBasicLeaf;
    uint32_t leaf1Ecx;
    uint32_t leaf1Edx;
    uint32_t leafDEax;
    uint32_t leafDEbx;
    uint32_t leafDEcx;
    uint32_t leafDEdx;
    uint64_t cr0;
    uint64_t cr4;
    uint64_t xcr0;
};

struct StatePlan {
    StateFormat format;
    uint64_t enabledMask;
    uint32_t requiredBytes;
    uint32_t alignment;
    bool avxEnabled;
};

inline uint32_t effective_mxcsr_mask(uint32_t reportedMask)
{
    // FXSAVE specifies zero for processors that do not report MXCSR_MASK.
    return reportedMask == 0u ? kDefaultMxcsrMask : reportedMask;
}

inline bool valid_mxcsr_value(uint32_t value, uint32_t reportedMask)
{
    return (value & ~effective_mxcsr_mask(reportedMask)) == 0u;
}

inline bool choose_legacy_mxcsr_patterns(uint32_t reportedMask,
                                         uint32_t* taskA,
                                         uint32_t* taskB)
{
    if (!taskA || !taskB || !valid_mxcsr_value(kDefaultMxcsr, reportedMask))
        return false;

    const uint32_t alternatives[] = { 0x00003F80u, 0x00005F80u, 0x00007F80u };
    for (uint32_t candidate : alternatives) {
        if (candidate != kDefaultMxcsr &&
            valid_mxcsr_value(candidate, reportedMask)) {
            *taskA = kDefaultMxcsr;
            *taskB = candidate;
            return true;
        }
    }
    return false;
}

struct TaskStorage {
    uint64_t address;
    uint32_t allocatedBytes;
    uint32_t capacityBytes;
    uint32_t identity;
    uint32_t generation;
    uint64_t enabledMask;
    StateFormat format;
    bool initialized;
};

struct KernelEntryStack {
    uint64_t base;
    uint64_t bytes;
    uint64_t ownerIdentity;
    uint64_t ownerGeneration;
};

struct KernelEntryObservation {
    uint32_t taskIdentity;
    uint32_t taskGeneration;
    uint64_t activeCr3;
    uint64_t expectedTaskCr3;
    uint64_t tssRsp0;
    uint64_t stackBase;
    uint64_t stackBytes;
    uint64_t actualFrameAddress;
    uint64_t vector;
    uint64_t cs;
    uint8_t istIndex;
};

#pragma pack(push, 1)
struct UserEntryProbeFrame {
    uint64_t r15;
    uint64_t r14;
    uint64_t r13;
    uint64_t r12;
    uint64_t r11;
    uint64_t r10;
    uint64_t r9;
    uint64_t r8;
    uint64_t rdi;
    uint64_t rsi;
    uint64_t rbp;
    uint64_t rbx;
    uint64_t rdx;
    uint64_t rcx;
    uint64_t rax;
    uint64_t rip;
    uint64_t cs;
    uint64_t rflags;
    uint64_t userRsp;
    uint64_t userSs;
};
#pragma pack(pop)
static_assert(sizeof(UserEntryProbeFrame) == 160u,
              "CPL3 entry probe frame must match 15 GPRs and the hardware frame");

struct UserBaseState {
    uint32_t identity;
    uint32_t generation;
    uint64_t fsBase;
    uint64_t gsBase;
    bool initialized;
};

inline bool cpuid_has_xsave(const CpuFeatures& f)
{
    return f.maxBasicLeaf >= 1u && ((f.leaf1Ecx >> 26) & 1u) != 0u;
}

inline bool cpuid_has_osxsave(const CpuFeatures& f)
{
    return f.maxBasicLeaf >= 1u && ((f.leaf1Ecx >> 27) & 1u) != 0u;
}

inline bool cpuid_has_avx(const CpuFeatures& f)
{
    return f.maxBasicLeaf >= 1u && ((f.leaf1Ecx >> 28) & 1u) != 0u;
}

inline bool cpuid_has_fxsr(const CpuFeatures& f)
{
    return f.maxBasicLeaf >= 1u && ((f.leaf1Edx >> 24) & 1u) != 0u;
}

inline bool cpuid_has_sse(const CpuFeatures& f)
{
    return f.maxBasicLeaf >= 1u && ((f.leaf1Edx >> 25) & 1u) != 0u;
}

inline bool cpuid_has_sse2(const CpuFeatures& f)
{
    return f.maxBasicLeaf >= 1u && ((f.leaf1Edx >> 26) & 1u) != 0u;
}

inline bool os_fxsr_enabled(const CpuFeatures& f)
{
    return (f.cr4 & kCr4OsFxsr) != 0u;
}

inline bool os_xsave_enabled(const CpuFeatures& f)
{
    return cpuid_has_xsave(f) && cpuid_has_osxsave(f) &&
           (f.cr4 & kCr4OsXsave) != 0u;
}

inline bool xgetbv_is_legal(const CpuFeatures& f)
{
    return os_xsave_enabled(f);
}

inline bool avx_is_usable(const CpuFeatures& f)
{
    return xgetbv_is_legal(f) && cpuid_has_avx(f) &&
           (f.xcr0 & kAvxStateMask) == kAvxStateMask;
}

inline bool canonical_address(uint64_t address)
{
    const uint64_t upper = address >> 48;
    const bool sign = ((address >> 47) & 1u) != 0u;
    return sign ? upper == 0xFFFFu : upper == 0u;
}

inline bool valid_user_bases(const UserBaseState& bases,
                             uint32_t identity,
                             uint32_t generation)
{
    return bases.initialized && identity != 0u && generation != 0u &&
           bases.identity == identity && bases.generation == generation &&
           bases.fsBase != 0u && bases.gsBase != 0u &&
           bases.fsBase < 0x0000800000000000ull &&
           bases.gsBase < 0x0000800000000000ull;
}

inline uint64_t supported_xcr0_mask(const CpuFeatures& f)
{
    if (f.maxBasicLeaf < 0xDu) return 0u;
    return (static_cast<uint64_t>(f.leafDEdx) << 32) | f.leafDEax;
}

inline bool valid_xcr0_mask(const CpuFeatures& f, uint64_t mask)
{
    const uint64_t supported = supported_xcr0_mask(f);
    if ((mask & ~supported) != 0u ||
        (mask & kLegacyStateMask) != kLegacyStateMask) return false;
    if ((mask & kXcr0Avx) != 0u &&
        (!cpuid_has_avx(f) || (mask & kLegacyStateMask) != kLegacyStateMask)) {
        return false;
    }
    // This runtime deliberately enables only x87, SSE and optional AVX/YMM.
    return (mask & ~kAvxStateMask) == 0u;
}

inline bool choose_state_plan(const CpuFeatures& f, StatePlan* out)
{
    if (!out || !cpuid_has_fxsr(f) || !cpuid_has_sse(f) || !cpuid_has_sse2(f) ||
        (f.cr0 & (kCr0Em | kCr0Ts)) != 0u || !os_fxsr_enabled(f)) return false;

    StatePlan plan{};
    if (cpuid_has_xsave(f) && f.maxBasicLeaf >= 0xDu && os_xsave_enabled(f)) {
        // XCR0 and CPUID.(D,0):EBX are populated by the caller only after it
        // has enabled CR4.OSXSAVE and set a validated XCR0 mask.
        if (!os_xsave_enabled(f) || !valid_xcr0_mask(f, f.xcr0)) return false;
        plan.format = StateFormat::Xsave;
        plan.enabledMask = f.xcr0;
        plan.requiredBytes = f.leafDEbx;
        plan.alignment = kXsaveAlignment;
        plan.avxEnabled = avx_is_usable(f);
        if (plan.requiredBytes < 576u || plan.requiredBytes == 0u) return false;
    } else {
        plan.format = StateFormat::Fxsave;
        plan.enabledMask = kLegacyStateMask;
        plan.requiredBytes = kFxsaveBytes;
        plan.alignment = kFxsaveAlignment;
        plan.avxEnabled = false;
    }
    *out = plan;
    return true;
}

inline bool valid_task_storage(const TaskStorage& storage,
                               uint32_t identity,
                               uint32_t generation,
                               const StatePlan& plan)
{
    return storage.initialized && identity != 0u && generation != 0u &&
           storage.identity == identity && storage.generation == generation &&
           storage.address != 0u && plan.requiredBytes != 0u &&
           storage.allocatedBytes == plan.requiredBytes &&
           storage.allocatedBytes <= storage.capacityBytes &&
           storage.enabledMask == plan.enabledMask &&
           storage.format == plan.format && plan.alignment != 0u &&
           (storage.address % plan.alignment) == 0u;
}

inline bool valid_kernel_entry_stack(const KernelEntryStack& stack,
                                     uint64_t identity,
                                     uint64_t generation,
                                     uint64_t minimumBytes = 4096u)
{
    if (identity == 0u || generation == 0u || stack.ownerIdentity != identity ||
        stack.ownerGeneration != generation || stack.base == 0u ||
        stack.bytes < minimumBytes || (stack.base & 0xFu) != 0u ||
        (stack.bytes & 0xFu) != 0u || stack.base > ~static_cast<uint64_t>(0u) - stack.bytes) {
        return false;
    }
    return ((stack.base + stack.bytes) & 0xFu) == 0u;
}

inline bool entry_uses_tss_rsp0(uint8_t istIndex)
{
    return (istIndex & 0x7u) == 0u;
}

inline bool valid_kernel_entry_observation(const KernelEntryObservation& o)
{
    if (!entry_uses_tss_rsp0(o.istIndex) || o.taskIdentity == 0u ||
        o.taskGeneration == 0u) return false;
    if ((o.activeCr3 & 0x000FFFFFFFFFF000ull) == 0u ||
        (o.activeCr3 & 0x000FFFFFFFFFF000ull) !=
            (o.expectedTaskCr3 & 0x000FFFFFFFFFF000ull) ||
        o.cs != 0x23u || (o.vector != 0x80u && o.vector != 0x81u) ||
        o.stackBase == 0u ||
        o.stackBytes < 4096u || o.stackBase > ~static_cast<uint64_t>(0u) - o.stackBytes) {
        return false;
    }
    const uint64_t top = o.stackBase + o.stackBytes;
    // The gate has no IST index. Hardware pushes five privilege-transition
    // words and the assembly stub pushes 15 GPRs before passing this frame.
    return o.tssRsp0 == top && o.actualFrameAddress == top - 160u &&
           o.actualFrameAddress >= o.stackBase &&
           o.actualFrameAddress + 160u <= top;
}

} // namespace amd64_extended_state
} // namespace kernel
