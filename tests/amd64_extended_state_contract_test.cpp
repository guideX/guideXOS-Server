#include "kernel/amd64_extended_state_contract.h"

using namespace kernel::amd64_extended_state;

static int expect(bool value, int code)
{
    return value ? 0 : code;
}

int main()
{
    CpuFeatures cpu{};
    cpu.maxBasicLeaf = 0xDu;
    cpu.leaf1Ecx = (1u << 26) | (1u << 27) | (1u << 28);
    cpu.leaf1Edx = (1u << 24) | (1u << 25) | (1u << 26);
    cpu.leafDEax = 0x7u;
    cpu.leafDEbx = 832u;
    cpu.cr0 = 0x80000033u;
    cpu.cr4 = kCr4OsFxsr | kCr4OsXsave;
    cpu.xcr0 = kAvxStateMask;

    if (int e = expect(cpuid_has_xsave(cpu) && cpuid_has_osxsave(cpu) &&
                       cpuid_has_avx(cpu) && cpuid_has_fxsr(cpu) && cpuid_has_sse(cpu), 1)) return e;
    if (int e = expect(os_xsave_enabled(cpu) && xgetbv_is_legal(cpu) &&
                       avx_is_usable(cpu), 2)) return e;
    if (int e = expect(valid_xcr0_mask(cpu, kLegacyStateMask) &&
                       valid_xcr0_mask(cpu, kAvxStateMask), 3)) return e;
    if (int e = expect(!valid_xcr0_mask(cpu, kXcr0Avx) &&
                       !valid_xcr0_mask(cpu, kAvxStateMask | (1ull << 17)), 4)) return e;

    StatePlan plan{};
    if (int e = expect(choose_state_plan(cpu, &plan) &&
                       plan.format == StateFormat::Xsave &&
                       plan.enabledMask == kAvxStateMask &&
                       plan.requiredBytes == 832u && plan.alignment == 64u &&
                       plan.avxEnabled, 5)) return e;

    TaskStorage storage{};
    storage.address = 0x100040u;
    storage.allocatedBytes = plan.requiredBytes;
    storage.capacityBytes = 1024u;
    storage.identity = 7u;
    storage.generation = 11u;
    storage.enabledMask = plan.enabledMask;
    storage.format = plan.format;
    storage.initialized = true;
    if (int e = expect(valid_task_storage(storage, 7u, 11u, plan), 6)) return e;
    if (int e = expect(!valid_task_storage(storage, 7u, 12u, plan) &&
                       !valid_task_storage(storage, 8u, 11u, plan), 7)) return e;
    storage.address += 16u;
    if (int e = expect(!valid_task_storage(storage, 7u, 11u, plan), 8)) return e;

    cpu.cr4 &= ~kCr4OsXsave;
    if (int e = expect(!os_xsave_enabled(cpu) && !xgetbv_is_legal(cpu) &&
                       !avx_is_usable(cpu), 9)) return e;
    cpu.cr4 |= kCr4OsXsave;
    cpu.xcr0 = kLegacyStateMask;
    if (int e = expect(!avx_is_usable(cpu), 10)) return e;

    CpuFeatures legacy = cpu;
    legacy.maxBasicLeaf = 1u;
    legacy.leaf1Ecx = 0u;
    legacy.leafDEax = legacy.leafDEbx = legacy.leafDEcx = legacy.leafDEdx = 0u;
    legacy.cr4 = kCr4OsFxsr;
    legacy.xcr0 = 0u;
    if (int e = expect(choose_state_plan(legacy, &plan) &&
                       plan.format == StateFormat::Fxsave &&
                       plan.requiredBytes == kFxsaveBytes &&
                       plan.alignment == kFxsaveAlignment && !plan.avxEnabled, 11)) return e;
    legacy.cr0 |= kCr0Ts;
    if (int e = expect(!choose_state_plan(legacy, &plan), 12)) return e;

    KernelEntryStack stack{};
    stack.base = 0xFFFF800000010000ull;
    stack.bytes = 16384u;
    stack.ownerIdentity = 7u;
    stack.ownerGeneration = 11u;
    if (int e = expect(valid_kernel_entry_stack(stack, 7u, 11u), 13)) return e;
    if (int e = expect(!valid_kernel_entry_stack(stack, 7u, 12u), 14)) return e;
    stack.base += 8u;
    if (int e = expect(!valid_kernel_entry_stack(stack, 7u, 11u), 15)) return e;

    KernelEntryObservation observation{};
    observation.taskIdentity = 0x523300u;
    observation.taskGeneration = 11u;
    observation.activeCr3 = 0x21000u;
    observation.expectedTaskCr3 = 0x21000u;
    observation.stackBase = 0xFFFF800000010000ull;
    observation.stackBytes = 16384u;
    observation.tssRsp0 = observation.stackBase + observation.stackBytes;
    observation.actualFrameAddress = observation.tssRsp0 - 160u;
    observation.vector = 0x81u;
    observation.cs = 0x23u;
    if (int e = expect(valid_kernel_entry_observation(observation), 16)) return e;
    observation.vector = 0x80u;
    if (int e = expect(valid_kernel_entry_observation(observation), 21)) return e;
    observation.vector = 0x81u;
    observation.istIndex = 2u;
    if (int e = expect(!entry_uses_tss_rsp0(observation.istIndex) &&
                       !valid_kernel_entry_observation(observation), 17)) return e;
    observation.istIndex = 0u;
    observation.tssRsp0 += 16u;
    if (int e = expect(!valid_kernel_entry_observation(observation), 18)) return e;

    UserBaseState bases{};
    bases.identity = 0x523300u;
    bases.generation = 11u;
    bases.fsBase = 0x7F8000001100ull;
    bases.gsBase = 0x7F8000003100ull;
    bases.initialized = true;
    if (int e = expect(valid_user_bases(bases, bases.identity, bases.generation), 19)) return e;
    bases.fsBase = 0u;
    if (int e = expect(!valid_user_bases(bases, bases.identity, bases.generation), 20)) return e;
    bases.fsBase = 0x7F8000001100ull;
    bases.gsBase = 0xFFFF800000000000ull;
    if (int e = expect(!valid_user_bases(bases, bases.identity, bases.generation), 21)) return e;

    if (int e = expect(extended_state_active_after_isolation_handoff(true, false), 22)) return e;
    if (int e = expect(!extended_state_active_after_isolation_handoff(true, true), 23)) return e;
    if (int e = expect(!extended_state_active_after_isolation_handoff(false, false), 24)) return e;

    return 0;
}
