// Hosted regression for the .NET Support AMD64 privilege foundation
// (DOTNET_RECOVERY3-R1). It exercises the exact encoding and fail-closed
// validation functions that kernel/core/interrupts.cpp gdt_init() uses.
// It is a source/logic check on the host, not processor execution evidence.

#include "../kernel/core/include/kernel/amd64_privilege_foundation.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

using namespace kernel::amd64_privilege;
namespace c = kernel::amd64_protected_task;

static unsigned g_checks = 0;
static unsigned g_failures = 0;

#define CHECK(cond)                                                        \
    do {                                                                   \
        ++g_checks;                                                        \
        if (!(cond)) {                                                     \
            ++g_failures;                                                  \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                  \
    } while (0)

#define CHECK_FAULT(expr, expected) CHECK((expr) == FoundationFault::expected)

static void dump_contract()
{
    printf("GXOS_KERNEL_CODE_SELECTOR=0x%X\n", c::kKernelCodeSelector);
    printf("GXOS_KERNEL_DATA_SELECTOR=0x%X\n", c::kKernelDataSelector);
    printf("GXOS_USER_DATA_SELECTOR=0x%X\n", c::kUserDataSelector);
    printf("GXOS_USER_CODE_SELECTOR=0x%X\n", c::kUserCodeSelector);
    printf("GXOS_TSS_SELECTOR=0x%X\n", c::kTssSelector);
    printf("GXOS_USER_RFLAGS=0x%llX\n", (unsigned long long)c::kUserRflags);
    printf("GXOS_TRANSITION_STACK_BYTES=%llu\n", (unsigned long long)kTransitionStackBytes);
    printf("GXOS_LIFECYCLE_STACK_BYTES=%llu\n", (unsigned long long)kTransitionStackBytes);
    printf("GXOS_USER_EXIT_FRAME_GPRS=%u\n",
           (unsigned)(offsetof(c::UserExitFrame, rip) / sizeof(uint64_t)));
    printf("GXOS_MSR_FS_BASE=0xC0000100\n");
    printf("GXOS_MSR_GS_BASE=0xC0000101\n");
}

static void test_layout()
{
    // Compile-time checks live in the header; repeat the critical ones at run
    // time so the count reflects them.
    CHECK(sizeof(c::Tss64Layout) == 104u);
    CHECK(offsetof(c::Tss64Layout, rsp0) == 4u);
    CHECK(offsetof(c::Tss64Layout, rsp1) == 12u);
    CHECK(offsetof(c::Tss64Layout, rsp2) == 20u);
    CHECK(offsetof(c::Tss64Layout, ist1) == 36u);
    CHECK(offsetof(c::Tss64Layout, ist2) == 44u);
    CHECK(offsetof(c::Tss64Layout, ist3) == 52u);
    CHECK(offsetof(c::Tss64Layout, ist7) == 84u);
    CHECK(offsetof(c::Tss64Layout, iomapBase) == 102u);
    CHECK(sizeof(c::UserIretFrame) == 40u);
    CHECK(sizeof(c::UserExitFrame) == 160u);
    CHECK(offsetof(c::UserExitFrame, r15) == 0u);
    CHECK(offsetof(c::UserExitFrame, rdi) == 64u);
    CHECK(offsetof(c::UserExitFrame, rax) == 112u);
    CHECK(offsetof(c::UserExitFrame, rip) == 120u);
    CHECK(offsetof(c::UserExitFrame, cs) == 128u);
    CHECK(offsetof(c::UserExitFrame, rflags) == 136u);
    CHECK(offsetof(c::UserExitFrame, userRsp) == 144u);
    CHECK(offsetof(c::UserExitFrame, userSs) == 152u);
    CHECK(kGdtEntryCount == 7u);
    CHECK(kGdtLimit == 55u);
    CHECK(kSysretSelectorBase == 0x10u);
    CHECK(((kSysretSelectorBase + 16u) | 3u) == 0x23u);
    CHECK(((kSysretSelectorBase + 8u) | 3u) == 0x1Bu);
    CHECK(kIstExceptionStack == 1u && kIstReservedNmi == 2u &&
          kIstReservedDoubleFault == 3u);
}

static void test_selectors()
{
    CHECK(c::valid_selector_layout());
    CHECK(c::kKernelCodeSelector == 0x08u);
    CHECK(c::kKernelDataSelector == 0x10u);
    CHECK(c::kUserDataSelector == 0x1Bu);
    CHECK(c::kUserCodeSelector == 0x23u);
    CHECK(c::kTssSelector == 0x28u);
    CHECK((kGdtKernelCodeIndex << 3) == c::kKernelCodeSelector);
    CHECK((kGdtKernelDataIndex << 3) == c::kKernelDataSelector);
    CHECK(((kGdtUserDataIndex << 3) | 3u) == c::kUserDataSelector);
    CHECK(((kGdtUserCodeIndex << 3) | 3u) == c::kUserCodeSelector);
    CHECK((kGdtTssLowIndex << 3) == c::kTssSelector);
}

static void check_descriptor_bits(uint64_t d, uint8_t dpl, bool code, bool longMode)
{
    const uint8_t access = descriptor_access(d);
    CHECK((access & 0x80u) != 0u);                 // present
    CHECK(descriptor_dpl(d) == dpl);
    CHECK((access & 0x10u) != 0u);                 // S=1 code/data
    CHECK(((access & 0x08u) != 0u) == code);       // executable
    CHECK((access & 0x02u) != 0u);                 // readable / writable
    CHECK((access & 0x04u) == 0u);                 // not conforming / expand-down
    const bool l = ((d >> 53) & 1u) != 0u;
    const bool db = ((d >> 54) & 1u) != 0u;
    CHECK(l == longMode);
    if (code) CHECK(!db);                          // L=1 requires D=0
    CHECK(((d >> 16) & 0xFFFFFFull) == 0u && (d >> 56) == 0u); // base 0
}

static void test_gdt(uint64_t tssBase)
{
    uint64_t gdt[kGdtEntryCount];
    memset(gdt, 0xA5, sizeof(gdt));
    build_gdt(gdt, tssBase);

    CHECK(gdt[0] == 0u);
    check_descriptor_bits(gdt[kGdtKernelCodeIndex], 0u, true, true);
    check_descriptor_bits(gdt[kGdtKernelDataIndex], 0u, false, false);
    check_descriptor_bits(gdt[kGdtUserDataIndex], 3u, false, false);
    check_descriptor_bits(gdt[kGdtUserCodeIndex], 3u, true, true);
    CHECK(descriptor_access(gdt[kGdtKernelCodeIndex]) == 0x9Au);
    CHECK(descriptor_access(gdt[kGdtKernelDataIndex]) == 0x92u);
    CHECK(descriptor_access(gdt[kGdtUserDataIndex]) == 0xF2u);
    CHECK(descriptor_access(gdt[kGdtUserCodeIndex]) == 0xFAu);
    CHECK(gdt[kGdtKernelCodeIndex] ==
          c::flat_segment_descriptor(c::kKernelCodeAccess, c::kLongCodeFlags));
    CHECK(gdt[kGdtUserCodeIndex] ==
          c::flat_segment_descriptor(c::kUserCodeAccess, c::kLongCodeFlags));
    CHECK(gdt[kGdtUserDataIndex] ==
          c::flat_segment_descriptor(c::kUserDataAccess, 0xC0u));

    // S22R28 literal encodings (interrupts.cpp set_gdt_entry with limit 0xFFFFF).
    CHECK(gdt[kGdtKernelCodeIndex] == 0x002F9A000000FFFFull);
    CHECK(gdt[kGdtKernelDataIndex] == 0x000F92000000FFFFull);
    CHECK(gdt[kGdtUserDataIndex] == 0x00CFF2000000FFFFull);
    CHECK(gdt[kGdtUserCodeIndex] == 0x002FFA000000FFFFull);

    const uint64_t low = gdt[kGdtTssLowIndex];
    const uint64_t high = gdt[kGdtTssHighIndex];
    CHECK(tss_descriptor_base(low, high) == tssBase);
    CHECK(descriptor_limit(low) == 103u);
    CHECK(descriptor_access(low) == 0x89u);
    CHECK(descriptor_dpl(low) == 0u);
    CHECK(((low >> 44) & 1u) == 0u);               // S=0 system descriptor
    CHECK(descriptor_flags(low) == 0u);            // G=0: limit in bytes
    CHECK((high >> 32) == 0u);                     // reserved upper dword
    CHECK((high & 0xFFFFFFFFull) == (tssBase >> 32));

    CHECK_FAULT(validate_gdt(gdt, kGdtEntryCount, tssBase, false), None);
    CHECK_FAULT(validate_gdt(gdt, kGdtEntryCount, tssBase, true), TssType);

    uint64_t busy[kGdtEntryCount];
    memcpy(busy, gdt, sizeof(gdt));
    busy[kGdtTssLowIndex] |= (2ull << 40);         // CPU sets busy after LTR
    CHECK(descriptor_access(busy[kGdtTssLowIndex]) == 0x8Bu);
    CHECK_FAULT(validate_gdt(busy, kGdtEntryCount, tssBase, true), None);
    CHECK_FAULT(validate_gdt(busy, kGdtEntryCount, tssBase, false), TssType);

    // The far return and the DS/ES/FS/GS/SS reloads set the Accessed bit of
    // the descriptors they load (a guest boot showed 0x92 -> 0x93 on kernel
    // data). Post-load validation accepts exactly that bit; pre-load does not.
    uint64_t loaded[kGdtEntryCount];
    memcpy(loaded, busy, sizeof(busy));
    loaded[kGdtKernelCodeIndex] |= kDescriptorAccessedBit;
    loaded[kGdtKernelDataIndex] |= kDescriptorAccessedBit;
    CHECK(descriptor_access(loaded[kGdtKernelDataIndex]) == 0x93u);
    CHECK(descriptor_access(loaded[kGdtKernelCodeIndex]) == 0x9Bu);
    CHECK_FAULT(validate_gdt(loaded, kGdtEntryCount, tssBase, true), None);
    const uint32_t userIndices[2] = {kGdtUserDataIndex, kGdtUserCodeIndex};
    for (uint32_t index : userIndices) {
        uint64_t copy[kGdtEntryCount];
        memcpy(copy, loaded, sizeof(loaded));
        copy[index] |= kDescriptorAccessedBit;
        CHECK_FAULT(validate_gdt(copy, kGdtEntryCount, tssBase, true), None);
    }
    {
        uint64_t preload[kGdtEntryCount];
        memcpy(preload, gdt, sizeof(gdt));
        preload[kGdtKernelDataIndex] |= kDescriptorAccessedBit;
        CHECK_FAULT(validate_gdt(preload, kGdtEntryCount, tssBase, false), KernelData);
        memcpy(preload, gdt, sizeof(gdt));
        preload[kGdtKernelCodeIndex] |= kDescriptorAccessedBit;
        CHECK_FAULT(validate_gdt(preload, kGdtEntryCount, tssBase, false), KernelCode);
    }
    {
        // Only the Accessed bit is tolerated: DPL, writable and present
        // changes still fail after loading.
        const struct { uint32_t index; uint64_t mask; FoundationFault expected; } post[] = {
            {kGdtKernelDataIndex, kDescriptorAccessedBit | (3ull << 45), FoundationFault::KernelData},
            {kGdtKernelDataIndex, kDescriptorAccessedBit | (1ull << 41), FoundationFault::KernelData},
            {kGdtKernelCodeIndex, kDescriptorAccessedBit | (1ull << 53), FoundationFault::KernelCode},
            {kGdtKernelCodeIndex, kDescriptorAccessedBit | (1ull << 47), FoundationFault::KernelCode},
            {kGdtUserCodeIndex, kDescriptorAccessedBit | (1ull << 42), FoundationFault::UserCode},
            {kGdtUserDataIndex, kDescriptorAccessedBit | (1ull << 16), FoundationFault::UserData},
        };
        for (const auto& m : post) {
            uint64_t copy[kGdtEntryCount];
            memcpy(copy, busy, sizeof(busy));
            copy[m.index] ^= m.mask;
            CHECK(validate_gdt(copy, kGdtEntryCount, tssBase, true) == m.expected);
        }
    }

    struct Mutation {
        uint32_t index;
        uint64_t xorMask;
        FoundationFault expected;
    };
    const Mutation mutations[] = {
        {kGdtNullIndex, 1ull, FoundationFault::NullDescriptor},
        {kGdtKernelCodeIndex, 3ull << 45, FoundationFault::KernelCode},   // DPL 3
        {kGdtKernelCodeIndex, 1ull << 53, FoundationFault::KernelCode},   // drop L
        {kGdtKernelCodeIndex, 1ull << 47, FoundationFault::KernelCode},   // not present
        {kGdtKernelDataIndex, 3ull << 45, FoundationFault::KernelData},
        {kGdtKernelDataIndex, 1ull << 41, FoundationFault::KernelData},   // read-only
        {kGdtUserDataIndex, 3ull << 45, FoundationFault::UserData},       // DPL 0
        {kGdtUserDataIndex, 1ull << 16, FoundationFault::UserData},       // base != 0
        {kGdtUserCodeIndex, 3ull << 45, FoundationFault::UserCode},       // DPL 0
        {kGdtUserCodeIndex, 1ull << 54, FoundationFault::UserCode},       // D=1
        {kGdtUserCodeIndex, 1ull << 42, FoundationFault::UserCode},       // conforming
        {kGdtTssLowIndex, 1ull << 16, FoundationFault::TssBase},
        {kGdtTssLowIndex, 1ull, FoundationFault::TssLimit},
        {kGdtTssLowIndex, 1ull << 48, FoundationFault::TssLimit},         // limit[19:16]
        {kGdtTssLowIndex, 1ull << 45, FoundationFault::TssType},          // DPL 1
        {kGdtTssLowIndex, 1ull << 55, FoundationFault::TssType},          // G=1
        {kGdtTssHighIndex, 1ull, FoundationFault::TssBase},
        {kGdtTssHighIndex, 1ull << 40, FoundationFault::TssHigh},
    };
    for (const Mutation& m : mutations) {
        uint64_t copy[kGdtEntryCount];
        memcpy(copy, gdt, sizeof(gdt));
        copy[m.index] ^= m.xorMask;
        CHECK(validate_gdt(copy, kGdtEntryCount, tssBase, false) == m.expected);
    }
    CHECK_FAULT(validate_gdt(gdt, kGdtEntryCount, tssBase + 16u, false), TssBase);
    CHECK_FAULT(validate_gdt(gdt, kGdtEntryCount - 1u, tssBase, false), SelectorLayout);
    CHECK_FAULT(validate_gdt(nullptr, kGdtEntryCount, tssBase, false), NullState);
}

alignas(16) static uint8_t g_exception_stack[kExceptionStackBytes];
alignas(16) static uint8_t g_transition_stack[kTransitionStackBytes];

static void test_tss()
{
    const uint64_t base = reinterpret_cast<uintptr_t>(g_exception_stack);
    const uint64_t top = base + sizeof(g_exception_stack);
    const uint64_t transitionTop =
        reinterpret_cast<uintptr_t>(g_transition_stack) + sizeof(g_transition_stack);

    c::Tss64Layout tss;
    memset(&tss, 0xCC, sizeof(tss));
    build_tss(&tss, base, sizeof(g_exception_stack));
    CHECK(tss.rsp0 == 0u);
    CHECK(tss.rsp1 == 0u && tss.rsp2 == 0u);
    CHECK(tss.ist1 == top);
    CHECK((tss.ist1 & 0xFu) == 0u);
    CHECK(tss.ist2 == 0u && tss.ist3 == 0u);
    CHECK(tss.ist4 == 0u && tss.ist5 == 0u && tss.ist6 == 0u && tss.ist7 == 0u);
    CHECK(tss.iomapBase == 104u);
    CHECK(tss.iomapBase > kTssLimit);              // no bitmap inside the limit
    CHECK(tss.reserved0 == 0u && tss.reserved1 == 0u && tss.reserved2 == 0u &&
          tss.reserved3 == 0u);
    CHECK_FAULT(validate_tss(&tss, base, sizeof(g_exception_stack), false, 0u), None);

    // RSP0 policy.
    c::Tss64Layout t = tss;
    t.rsp0 = transitionTop;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), Rsp0Armed);
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, transitionTop), Rsp0Armed);
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), true, transitionTop), None);
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), true, 0u), Rsp0Armed);
    t.rsp0 = transitionTop - 16u;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), true, transitionTop), Rsp0Armed);

    // IOPB must stay closed.
    t = tss; t.iomapBase = 103u;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), IomapOpen);
    t = tss; t.iomapBase = 0u;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), IomapOpen);
    t = tss; t.iomapBase = 0xFFFFu;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), None);

    // IST1 bounds and alignment.
    t = tss; t.ist1 = 0u;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), Ist1Missing);
    t = tss; t.ist1 = top - 8u;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), Ist1Misaligned);
    t = tss; t.ist1 = top - 16u;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), Ist1OutOfBounds);
    t = tss; t.ist1 = base + 4096u;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), Ist1OutOfBounds);
    t = tss; t.ist1 = top + 16u;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), Ist1OutOfBounds);
    t = tss; t.ist1 = base;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), Ist1OutOfBounds);
    CHECK_FAULT(validate_tss(&tss, base, 2048u, false, 0u), Ist1OutOfBounds);

    // Reserved IST slots (CPU7B2 emergency NMI/#DF) stay unused.
    t = tss; t.ist2 = top;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), IstReservedInUse);
    t = tss; t.ist3 = top;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), IstReservedInUse);
    t = tss; t.ist7 = top;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), IstReservedInUse);

    // Reserved fields and unused privilege stacks.
    t = tss; t.reserved0 = 1u;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), TssReservedNonZero);
    t = tss; t.reserved3 = 1u;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), TssReservedNonZero);
    t = tss; t.rsp1 = top;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), TssReservedNonZero);
    t = tss; t.rsp2 = top;
    CHECK_FAULT(validate_tss(&t, base, sizeof(g_exception_stack), false, 0u), TssReservedNonZero);

    CHECK_FAULT(validate_tss(nullptr, base, sizeof(g_exception_stack), false, 0u), NullState);

    // An unaligned exception stack base still yields an aligned IST1 inside it.
    build_tss(&t, base + 8u, sizeof(g_exception_stack) - 16u);
    CHECK((t.ist1 & 0xFu) == 0u);
    CHECK_FAULT(validate_tss(&t, base + 8u, sizeof(g_exception_stack) - 16u, false, 0u), None);
}

static void test_loaded_state()
{
    const uint64_t gdtBase = 0x0000000000234560ull;
    CHECK_FAULT(validate_loaded_state(0x28u, kGdtLimit, gdtBase, gdtBase, 0u), None);
    CHECK_FAULT(validate_loaded_state(0x00u, kGdtLimit, gdtBase, gdtBase, 0u), TaskRegister);
    CHECK_FAULT(validate_loaded_state(0x2Bu, kGdtLimit, gdtBase, gdtBase, 0u), TaskRegister);
    CHECK_FAULT(validate_loaded_state(0x28u, 23u, gdtBase, gdtBase, 0u), GdtrMismatch);
    CHECK_FAULT(validate_loaded_state(0x28u, kGdtLimit, gdtBase + 8u, gdtBase, 0u), GdtrMismatch);
    CHECK_FAULT(validate_loaded_state(0x28u, kGdtLimit, gdtBase, gdtBase, 1u), NotBootstrapCpu);
}

static void test_rsp0_requests()
{
    const uint64_t owned = reinterpret_cast<uintptr_t>(g_transition_stack);
    const uint64_t top = owned + sizeof(g_transition_stack);
    const uint64_t bytes = top - owned;
    CHECK(rsp0_request_valid(true, 0u, owned, bytes, owned, top));
    CHECK(!rsp0_request_valid(false, 0u, owned, bytes, owned, top));   // foundation invalid
    CHECK(!rsp0_request_valid(true, 1u, owned, bytes, owned, top));    // not BSP
    CHECK(!rsp0_request_valid(true, 0u, owned + 16u, bytes, owned, top));
    CHECK(!rsp0_request_valid(true, 0u, owned, bytes - 16u, owned, top));
    CHECK(!rsp0_request_valid(true, 0u, 0u, 0u, 0u, 0u));              // default profile
    CHECK(!rsp0_request_valid(true, 0u, owned + 8u, bytes, owned + 8u, top + 8u));
    CHECK(!rsp0_request_valid(true, 0u, owned, 2048u, owned, owned + 2048u));
    CHECK(!rsp0_request_valid(true, 0u, top, 0u, top, owned));
}

static void test_names()
{
    for (uint32_t i = 0; i <= static_cast<uint32_t>(FoundationFault::NullState); ++i) {
        const char* name = fault_name(static_cast<FoundationFault>(i));
        CHECK(name != nullptr && strcmp(name, "unknown") != 0);
    }
    CHECK(strcmp(fault_name(static_cast<FoundationFault>(999u)), "unknown") == 0);
}

int main(int argc, char** argv)
{
    if (argc > 1 && strcmp(argv[1], "--dump-contract") == 0) {
        dump_contract();
        return 0;
    }
    test_layout();
    test_selectors();
    test_gdt(0x0000000000245A80ull);
    test_gdt(0xFFFF8000DEADB000ull);
    test_gdt(reinterpret_cast<uintptr_t>(&g_failures) & ~0xFull);
    test_tss();
    test_loaded_state();
    test_rsp0_requests();
    test_names();
    printf("AMD64_PRIVILEGE_FOUNDATION checks=%u failures=%u\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
