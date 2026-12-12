//
// CPU7D1 kernel page-editor diagnostic (opt-in: PAGE_EDITOR_DIAGNOSTIC=1).
//
// Supplies the AMD64 Platform for amd64_kernel_page_editor.h and exercises
// it on the middle page of a three-page block this file owns. Nothing else
// is ever authorized. Every edit is restored and verified before the boot
// continues. The non-present phase never touches the page, so no fault is
// raised. The stock kernel does not compile this file.
//

#if defined(__x86_64__) || defined(_M_X64)

#include "include/kernel/amd64_page_editor_diagnostic.h"
#include "include/kernel/amd64_kernel_page_editor.h"
#include "include/kernel/amd64_boot_page_tables.h"
#include "include/kernel/amd64_guard_pages.h"
#include "include/kernel/amd64_kernel_guard_pages.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/arch.h"
#include "../arch/amd64/include/arch/cpu_capabilities.h"
#include "../../guideXOSBootLoader/guidexOSBootInfo.h"

extern "C" {
extern char __kernel_start[];
extern char __kernel_end[];
extern char __bss_start[];
extern char gxos_amd64_interrupt_stacks_begin[];
extern char gxos_amd64_interrupt_stacks_end[];
extern char gxos_exception_stack[];
extern char gxos_amd64_nested_fatal_stack[];
extern char gxos_amd64_irq_stack[];
extern char gxos_amd64_nmi_stack[];
extern char gxos_amd64_double_fault_stack[];
extern char gxos_amd64_machine_check_stack[];
extern char gxos_amd64_user_entry_stack_bottom[];
extern char gxos_task_lifecycle_stack_top[];
}

namespace kernel {
namespace memory {
namespace {

using namespace page_editor;
using guideXOS::amd64_boot_paging::kIdentityLimit;

constexpr uint32_t kIa32Efer = 0xC0000080u;
constexpr uint64_t kEferNxe = 1ull << 11;
constexpr uint64_t kCr4Pge = 1ull << 7;
constexpr uint64_t kExpectedImageBase = 0x100000u;
constexpr uint64_t kStackWindow = 0x8000u;  // covers the 16 KiB boot stack around RSP

// The only memory the diagnostic may edit: page 1. Pages 0 and 2 are the
// neighbours whose leaves must never change.
alignas(4096) static uint8_t s_testPages[3 * 4096];

struct DiagContext {
    bool suppressInvalidate;  // negative TLB control only
    uint32_t writes;
    uint32_t invalidations;
};

static DiagContext s_ctx;

static uint64_t* map_table(void*, uint64_t physical)
{
    if (physical >= kIdentityLimit) return nullptr;
    return reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(physical));
}
static uint64_t read_cr0(void*) { return kernel::arch::read_cr0(); }
static uint64_t read_cr3(void*) { return kernel::arch::read_cr3(); }
static uint64_t read_cr4(void*) { return kernel::arch::read_cr4(); }
static uint64_t read_efer(void*) { return kernel::arch::read_msr(kIa32Efer); }
static uint64_t read_rsp(void*)
{
    uint64_t rsp;
    asm volatile ("mov %%rsp, %0" : "=r"(rsp));
    return rsp;
}
static void write_entry(void* context, uint64_t* entry, uint64_t value)
{
    *reinterpret_cast<volatile uint64_t*>(entry) = value;
    asm volatile ("" : : : "memory");
    ++static_cast<DiagContext*>(context)->writes;
}
static void invalidate(void* context, uint64_t va)
{
    DiagContext* ctx = static_cast<DiagContext*>(context);
    if (ctx->suppressInvalidate) return;
    kernel::arch::invalidate_tlb_entry(va);
    ++ctx->invalidations;
}
static uint64_t enter_critical(void*)
{
    uint64_t flags;
    asm volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}
static void leave_critical(void*, uint64_t saved)
{
    if ((saved & (1ull << 9)) != 0u) asm volatile ("sti" : : : "memory");
}
[[noreturn]] static void fail_stop(void*, const char* reason)
{
    asm volatile ("cli" : : : "memory");
    kernel::serial::puts("[CPU7D1] FATAL page-editor fail-stop reason=");
    kernel::serial::puts(reason);
    kernel::serial::puts(" halted=1\n");
    for (;;) asm volatile ("cli; hlt" : : : "memory");
}

static Platform make_platform()
{
    Platform p{};
    p.context = &s_ctx;
    p.mapTable = &map_table;
    p.readCr0 = &read_cr0;
    p.readCr3 = &read_cr3;
    p.readCr4 = &read_cr4;
    p.readEfer = &read_efer;
    p.readStackPointer = &read_rsp;
    p.writeEntry = &write_entry;
    p.invalidatePage = &invalidate;
    p.enterCritical = &enter_critical;
    p.leaveCritical = &leave_critical;
    p.failStop = &fail_stop;
    return p;
}

struct __attribute__((packed)) DescriptorPointer {
    uint16_t limit;
    uint64_t base;
};

static void put_kv(const char* key, uint64_t value)
{
    kernel::serial::puts(" ");
    kernel::serial::puts(key);
    kernel::serial::puts("=0x");
    kernel::serial::put_hex64(value);
}

static void put_ks(const char* key, const char* value)
{
    kernel::serial::puts(" ");
    kernel::serial::puts(key);
    kernel::serial::puts("=");
    kernel::serial::puts(value);
}

static uint64_t addr(const void* p) { return reinterpret_cast<uint64_t>(p); }

static volatile uint64_t* words(uint64_t va) { return reinterpret_cast<volatile uint64_t*>(va); }

static uint64_t pattern(uint32_t i) { return 0xC7D1000000000000ull ^ (static_cast<uint64_t>(i) * 0x9E3779B97F4A7C15ull); }

struct Diagnostic {
    const guideXOS::BootInfo* boot;
    Platform platform;
    Policy policy;
    AuthorizedRegion region;
    ProtectedRange protectedRanges[8];
    // CPU7D2: the production guard holes, plus one slot for the test page.
    uint64_t guardHoles[guard_pages::kHoleCount + 1u];
    uint32_t guardHoleCount;
    uint64_t imageBase;
    uint64_t imageEnd;
    uint64_t kernelPhysical;
    uint64_t target;
    uint64_t targetFrame;
    uint64_t neighbourLow;
    uint64_t neighbourHigh;
    uint64_t originalLeaf;
    uint64_t neighbourLowLeaf;
    uint64_t neighbourHighLeaf;
    uint32_t bootTables;
    bool ok;
    const char* failure;

    void fail(const char* step)
    {
        if (ok) failure = step;
        ok = false;
        kernel::serial::puts("[CPU7D1] check-failed step=");
        kernel::serial::puts(step);
        kernel::serial::puts("\n");
    }

    uint64_t leaf(uint64_t va)
    {
        LeafView view{};
        if (query(policy, platform, va, view) != Status::Committed) return ~0ull;
        return view.entry;
    }

    uint64_t* leaf_pointer(uint64_t va)
    {
        LeafView view{};
        if (query(policy, platform, va, view) != Status::Committed) return nullptr;
        return view.leaf;
    }

    uint32_t count_boot_tables()
    {
        uint32_t count = 0;
        const uint64_t arenaBase = boot->TaskFrameArenaBase;
        const uint64_t arenaEnd = arenaBase + boot->TaskFrameArenaSize;
        const auto status = check_boot_page_tables(policy.kernelRoot, arenaBase, arenaEnd,
            [](void*, uint64_t p) -> void* {
                return p < kIdentityLimit ? reinterpret_cast<void*>(static_cast<uintptr_t>(p)) : nullptr;
            }, nullptr, count);
        return status == BootPageTableStatus::Ok ? count : 0u;
    }

    LeafRangeResult audit(uint64_t va, uint64_t pages, uint64_t physical,
                          const uint64_t* holes, uint32_t holeCount)
    {
        return check_kernel_leaf_range(policy.kernelRoot, va, pages, physical, holes, holeCount,
            [](void*, uint64_t p) -> void* {
                return p < kIdentityLimit ? reinterpret_cast<void*>(static_cast<uintptr_t>(p)) : nullptr;
            }, nullptr);
    }

    bool neighbours_unchanged()
    {
        return leaf(neighbourLow) == neighbourLowLeaf && leaf(neighbourHigh) == neighbourHighLeaf;
    }

    void report_alias(const char* name, uint64_t va)
    {
        const uint64_t entry = leaf(va);
        const uint64_t frame = entry & kFrameMask;
        const uint64_t identity = (entry == ~0ull) ? ~0ull : leaf(frame);
        kernel::serial::puts("[CPU7D1] alias");
        put_ks("page", name);
        put_kv("va", va);
        put_kv("leaf", entry);
        put_kv("frame", frame);
        put_kv("identity-leaf", identity);
        put_ks("virtual", entry == ~0ull ? "unwalkable" :
               ((entry & kPresent) == 0u ? "not-present" :
                ((entry & kWritable) != 0u ? "present-writable" : "present-read-only")));
        put_ks("identity", identity == ~0ull ? "unwalkable" :
               ((identity & kPresent) == 0u ? "not-present" :
                ((identity & kFrameMask) != frame ? "other-frame" :
                 ((identity & kWritable) != 0u ? "present-writable" : "present-read-only"))));
        kernel::serial::puts("\n");
    }

    // A rejection must leave every leaf it could have touched unchanged.
    void expect_reject(const char* name, const Policy& probePolicy, uint64_t va, Operation op,
                       bool probe, Status expected)
    {
        Transaction tx{};
        const uint32_t writesBefore = s_ctx.writes;
        const Status s = apply(tx, probePolicy, platform, va, op, probe);
        const bool unchanged = s_ctx.writes == writesBefore && leaf(target) == originalLeaf &&
                               neighbours_unchanged() && tx.state == TxState::Idle;
        kernel::serial::puts("[CPU7D1] reject");
        put_ks("case", name);
        put_ks("status", status_name(s));
        put_ks("expected", status_name(expected));
        put_ks("leaves", unchanged ? "unchanged" : "CHANGED");
        kernel::serial::puts("\n");
        if (s != expected || !unchanged) fail(name);
    }

    void restore_or_stop(Transaction& tx, const char* step)
    {
        const Status s = restore(tx, policy, platform);
        if (s == Status::Unsafe) fail_stop(nullptr, step);
        if (s != Status::Restored) fail(step);
    }

    bool setup();
    void inventory();
    void rejections();
    void read_only_transaction();
    void tlb_control();
    void hole_transaction();
    void intervening_modification();
    void scoped_early_exit();
    void final_checks();
};

bool Diagnostic::setup()
{
    const uint64_t cr0 = kernel::arch::read_cr0();
    const uint64_t cr3 = kernel::arch::read_cr3();
    const uint64_t cr4 = kernel::arch::read_cr4();
    const uint64_t efer = kernel::arch::read_msr(kIa32Efer);
    kernel::serial::puts("[CPU7D1] paging");
    put_kv("cr0", cr0);
    put_kv("cr3", cr3);
    put_kv("cr4", cr4);
    put_kv("efer", efer);
    put_ks("levels", (cr4 & kCr4La57) != 0u ? "5" : "4");
    put_ks("wp", (cr0 & kCr0WriteProtect) != 0u ? "1" : "0");
    put_ks("pge", (cr4 & kCr4Pge) != 0u ? "1" : "0");
    put_ks("pcide", (cr4 & kCr4Pcide) != 0u ? "1" : "0");
    put_ks("nxe", (efer & kEferNxe) != 0u ? "1" : "0");
    kernel::serial::puts("\n");

    const auto caps = kernel::arch::amd64::read_cpu_capabilities();
    const uint32_t physicalBits = caps.physical_address_bits;
    if (!boot || physicalBits < 32u || physicalBits > 52u ||
        boot->KernelPhysicalBase == 0u || boot->KernelPhysicalSize == 0u ||
        (boot->KernelPhysicalBase & kPageOffsetMask) != 0u ||
        addr(__kernel_start) != kExpectedImageBase) {
        fail("setup-inputs");
        return false;
    }
    imageBase = kExpectedImageBase;
    imageEnd = (imageBase + boot->KernelPhysicalSize + kPageOffsetMask) & ~kPageOffsetMask;
    kernelPhysical = boot->KernelPhysicalBase;
    if (addr(__kernel_end) > imageEnd || addr(__bss_start) <= imageBase ||
        addr(__bss_start) >= imageEnd) {
        fail("setup-image-span");
        return false;
    }

    target = addr(s_testPages) + 4096u;
    neighbourLow = addr(s_testPages);
    neighbourHigh = addr(s_testPages) + 8192u;
    targetFrame = kernelPhysical + (target - imageBase);
    if ((addr(s_testPages) & kPageOffsetMask) != 0u) {
        fail("setup-test-page-alignment");
        return false;
    }

    DescriptorPointer idt{}, gdt{};
    uint16_t tr = 0;
    asm volatile ("sidt %0" : "=m"(idt));
    asm volatile ("sgdt %0" : "=m"(gdt));
    asm volatile ("str %0" : "=r"(tr));
    uint64_t tssBase = 0, tssEnd = 0;
    if (tr != 0 && static_cast<uint32_t>(tr & ~7u) + 15u <= gdt.limit) {
        const uint64_t* d = reinterpret_cast<const uint64_t*>(gdt.base + (tr & ~7u));
        const uint64_t low = d[0], high = d[1];
        tssBase = ((low >> 16) & 0xFFFFFFu) | (((low >> 56) & 0xFFu) << 24) | ((high & 0xFFFFFFFFu) << 32);
        const uint64_t limit = (low & 0xFFFFu) | (((low >> 48) & 0xFu) << 16);
        tssEnd = tssBase + limit + 1u;
    }
    const uint64_t rspPage = read_rsp(nullptr) & ~kPageOffsetMask;

    protectedRanges[0] = {imageBase, addr(__bss_start)};  // code, read-only data, data
    protectedRanges[1] = {addr(gxos_amd64_interrupt_stacks_begin), addr(gxos_amd64_interrupt_stacks_end)};
    protectedRanges[2] = {addr(gxos_amd64_user_entry_stack_bottom), addr(gxos_task_lifecycle_stack_top)};
    protectedRanges[3] = {rspPage - kStackWindow, rspPage + kStackWindow + kPageBytes};
    protectedRanges[4] = {idt.base, idt.base + idt.limit + 1u};
    protectedRanges[5] = {gdt.base, gdt.base + gdt.limit + 1u};
    protectedRanges[6] = {tssBase, tssEnd};
    protectedRanges[7] = {addr(&s_ctx), addr(&s_ctx) + sizeof(s_ctx)};

    region = AuthorizedRegion{target, 1u, targetFrame, MappingClass::DiagnosticTestPage,
                              kAllowClearWritable | kAllowClearPresent | kAllowAccessedProbe};
    policy = Policy{cr3 & kFrameMask, imageBase, imageEnd, 1ull << physicalBits,
                    &region, 1u, protectedRanges, 8u};
    platform = make_platform();
    guardHoleCount = guard_pages::hole_count();
    for (uint32_t i = 0; i < guardHoleCount && i < guard_pages::kHoleCount; ++i) {
        guardHoles[i] = guard_pages::holes()[i];
    }
    guardHoles[guardHoleCount] = target;

    kernel::serial::puts("[CPU7D1] layout");
    put_kv("image", imageBase);
    put_kv("image-end", imageEnd);
    put_kv("kernel-physical", kernelPhysical);
    put_kv("bss", addr(__bss_start));
    put_kv("test-page", target);
    put_kv("test-frame", targetFrame);
    put_kv("idt", idt.base);
    put_kv("gdt", gdt.base);
    put_kv("tss", tssBase);
    put_kv("rsp-page", rspPage);
    kernel::serial::puts(" maxphyaddr=");
    kernel::serial::put_hex32(physicalBits);
    kernel::serial::puts("\n");
    return true;
}

void Diagnostic::inventory()
{
    bootTables = count_boot_tables();
    const uint64_t pages = (imageEnd - imageBase) >> 12;
    const LeafRangeResult v = audit(imageBase, pages, kernelPhysical, guardHoles, guardHoleCount);
    const LeafRangeResult id = audit(kernelPhysical, pages, kernelPhysical, nullptr, 0);
    kernel::serial::puts("[CPU7D1] boot-tables");
    put_kv("pages", bootTables);
    kernel::serial::puts(" virtual-alias=");
    kernel::serial::puts(leaf_range_status_name(v.status));
    put_kv("checked", v.pagesChecked);
    kernel::serial::puts(" identity-alias=");
    kernel::serial::puts(leaf_range_status_name(id.status));
    put_kv("checked", id.pagesChecked);
    put_kv("guard-holes", v.authorizedHoles);
    kernel::serial::puts("\n");
    if (v.authorizedHoles != guardHoleCount) fail("alias-audit-guard-holes");
    if (bootTables == 0u || v.status != LeafRangeStatus::Ok || id.status != LeafRangeStatus::Ok ||
        v.pagesChecked != pages || id.pagesChecked != pages) {
        fail("alias-audit");
    }

    // CPU7C2 stack block: every stack page, every separator and the edges.
    const uint64_t stacks[6] = {addr(gxos_exception_stack), addr(gxos_amd64_nested_fatal_stack),
                                addr(gxos_amd64_irq_stack), addr(gxos_amd64_nmi_stack),
                                addr(gxos_amd64_double_fault_stack), addr(gxos_amd64_machine_check_stack)};
    static const char* const separatorNames[7] = {"separator-before-exception", "separator-before-nested-fatal",
        "separator-before-irq", "separator-before-nmi", "separator-before-double-fault",
        "separator-before-machine-check", "separator-trailing"};
    static const char* const stackNames[6] = {"exception-stack-bottom", "nested-fatal-stack-bottom",
        "irq-stack-bottom", "nmi-stack-bottom", "double-fault-stack-bottom", "machine-check-stack-bottom"};
    report_alias("below-block(boot-stack-top-page)", addr(gxos_amd64_interrupt_stacks_begin) - kPageBytes);
    for (uint32_t i = 0; i < 6u; ++i) {
        report_alias(separatorNames[i], stacks[i] - kPageBytes);
        report_alias(stackNames[i], stacks[i]);
    }
    report_alias(separatorNames[6], addr(gxos_amd64_interrupt_stacks_end) - kPageBytes);
    report_alias("above-block(state-words)", addr(gxos_amd64_interrupt_stacks_end));
    report_alias("tss-rsp0-stack-bottom", addr(gxos_amd64_user_entry_stack_bottom) & ~kPageOffsetMask);

    // The diagnostic page and its identity alias. Touch the page first so
    // the CPU has already set A and D in the baseline leaf.
    for (uint32_t i = 0; i < 512u; ++i) words(target)[i] = pattern(i);
    neighbourLowLeaf = leaf(neighbourLow);
    neighbourHighLeaf = leaf(neighbourHigh);
    originalLeaf = leaf(target);
    report_alias("diagnostic-test-page", target);
    const uint64_t identity = leaf(targetFrame);
    if (originalLeaf == ~0ull || (originalLeaf & kFrameMask) != targetFrame ||
        (originalLeaf & (kPresent | kWritable | kUser)) != (kPresent | kWritable) ||
        identity == ~0ull || (identity & kFrameMask) != targetFrame ||
        (identity & (kPresent | kWritable)) != (kPresent | kWritable)) {
        fail("test-page-mapping");
    }
}

void Diagnostic::rejections()
{
    Policy p = policy;
    expect_reject("unaligned", p, target + 8u, Operation::ClearPresent, false, Status::NotPageAligned);
    expect_reject("non-canonical", p, 0x0000800000000000ull, Operation::ClearPresent, false, Status::NonCanonical);
    expect_reject("neighbour-page", p, neighbourLow, Operation::ClearPresent, false, Status::NotAuthorized);
    expect_reject("identity-alias-of-test-page", p, targetFrame, Operation::ClearPresent, false, Status::NotAuthorized);
    expect_reject("separator-unauthorized", p, addr(gxos_amd64_nmi_stack) - kPageBytes,
                  Operation::ClearPresent, false, Status::NotAuthorized);

    // Regions that name protected memory are refused even when authorized.
    AuthorizedRegion r = region;
    p.regions = &r;
    r.virtualBase = addr(gxos_exception_stack); r.physicalBase = kernelPhysical + (r.virtualBase - imageBase);
    expect_reject("live-exception-stack", p, r.virtualBase, Operation::ClearPresent, false, Status::Protected);
    r.virtualBase = addr(gxos_amd64_interrupt_stacks_begin); r.physicalBase = kernelPhysical + (r.virtualBase - imageBase);
    expect_reject("separator-inside-protected-block", p, r.virtualBase, Operation::ClearPresent, false, Status::Protected);
    r.virtualBase = (reinterpret_cast<uint64_t>(&make_platform) & ~kPageOffsetMask); r.physicalBase = kernelPhysical + (r.virtualBase - imageBase);
    expect_reject("kernel-text", p, r.virtualBase, Operation::ClearPresent, false, Status::Protected);
    r.virtualBase = read_rsp(nullptr) & ~kPageOffsetMask; r.physicalBase = kernelPhysical + (r.virtualBase - imageBase);
    expect_reject("current-stack", p, r.virtualBase, Operation::ClearPresent, false, Status::Protected);

    // Wrong frame in the authorization: the alias does not match ownership.
    r = region; r.physicalBase = targetFrame + kPageBytes;
    expect_reject("frame-mismatch", p, target, Operation::ClearPresent, false, Status::FrameMismatch);
    r = region; r.allowed = kAllowClearWritable;
    expect_reject("operation-not-allowed", p, target, Operation::ClearPresent, false, Status::OperationNotAllowed);
    r = region; r.allowed = kAllowClearPresent | kAllowClearWritable;
    expect_reject("probe-not-allowed", p, target, Operation::ClearWritable, true, Status::OperationNotAllowed);

    p = policy;
    p.kernelRoot = policy.kernelRoot ^ kPageBytes;
    expect_reject("root-mismatch", p, target, Operation::ClearPresent, false, Status::RootMismatch);
}

void Diagnostic::read_only_transaction()
{
    volatile uint64_t* page = words(target);

    Transaction tx{};
    const uint64_t flags = enter_critical(nullptr);
    const uint32_t invalidationsBefore = s_ctx.invalidations;
    const Status s = apply(tx, policy, platform, target, Operation::ClearWritable, true);
    const uint64_t afterApply = leaf(target);
    uint64_t sample = 0;
    uint64_t afterRead = 0;
    if (s == Status::Committed) {
        sample = page[7];
        afterRead = leaf(target);
    }
    leave_critical(nullptr, flags);

    kernel::serial::puts("[CPU7D1] tx-read-only");
    put_ks("apply", status_name(s));
    put_kv("original", originalLeaf);
    put_kv("applied", tx.appliedEntry);
    put_kv("leaf-after-apply", afterApply);
    put_kv("leaf-after-read", afterRead);
    put_kv("invlpg", s_ctx.invalidations - invalidationsBefore);
    kernel::serial::puts("\n");
    if (s == Status::WriteProtectDisabled) {
        kernel::serial::puts("[CPU7D1] tx-read-only skipped reason=cr0.wp-clear\n");
        return;
    }
    if (s != Status::Committed || (afterApply & kWritable) != 0u || (afterApply & kPresent) == 0u ||
        (afterApply & kFrameMask) != targetFrame || sample != pattern(7) || !neighbours_unchanged()) {
        fail("tx-read-only-apply");
    }
    // A was cleared in the applied leaf. After INVLPG the read must walk the
    // new leaf, which sets A; a stale TLB entry would leave A clear.
    const bool refill = (afterRead & kAccessed) != 0u;
    kernel::serial::puts("[CPU7D1] tlb-refill");
    put_ks("accessed-before-read", (afterApply & kAccessed) != 0u ? "1" : "0");
    put_ks("accessed-after-read", refill ? "1" : "0");
    put_ks("result", refill ? "observed" : "not-observed");
    kernel::serial::puts("\n");
    if (!refill) fail("tlb-refill");

    // The identity alias of the same frame is still writable while the
    // virtual alias is read-only: the alias bypasses the protection.
    volatile uint64_t* alias = words(targetFrame);
    alias[9] = 0xA11A5B7FA55ull;
    const bool bypass = page[9] == 0xA11A5B7FA55ull;
    alias[9] = pattern(9);
    kernel::serial::puts("[CPU7D1] identity-alias");
    put_ks("write-through-identity", bypass ? "visible-through-read-only-virtual" : "not-visible");
    put_ks("result", bypass ? "writable-bypass" : "no-bypass");
    kernel::serial::puts("\n");

    const uint32_t writesBefore = s_ctx.writes;
    const Status r = restore(tx, policy, platform);
    const uint64_t restored = leaf(target);
    const Status again = restore(tx, policy, platform);
    kernel::serial::puts("[CPU7D1] tx-read-only");
    put_ks("restore", status_name(r));
    put_ks("restore-again", status_name(again));
    put_kv("leaf-after-restore", restored);
    put_kv("restore-writes", s_ctx.writes - writesBefore);
    kernel::serial::puts("\n");
    if (r == Status::Unsafe) fail_stop(nullptr, "tx-read-only-restore");
    if (r != Status::Restored || again != Status::AlreadyRestored || s_ctx.writes - writesBefore != 1u ||
        (restored & ~(kAccessed | kDirty)) != (originalLeaf & ~(kAccessed | kDirty)) ||
        !neighbours_unchanged()) {
        fail("tx-read-only-restore");
    }
    page[11] = pattern(11);  // writable again through the virtual alias
}

void Diagnostic::tlb_control()
{
    // Negative control: the same edit with INVLPG suppressed. The read is
    // expected to hit the stale translation, so A stays clear. Observation
    // only; the restore below uses the real INVLPG.
    volatile uint64_t* page = words(target);
    Transaction tx{};
    const uint64_t flags = enter_critical(nullptr);
    (void)page[3];  // make sure the translation is cached
    s_ctx.suppressInvalidate = true;
    const Status s = apply(tx, policy, platform, target, Operation::ClearWritable, true);
    s_ctx.suppressInvalidate = false;
    uint64_t afterRead = ~0ull;
    if (s == Status::Committed) {
        (void)page[3];
        afterRead = leaf(target);
    }
    leave_critical(nullptr, flags);
    if (s == Status::WriteProtectDisabled) return;
    kernel::serial::puts("[CPU7D1] tlb-control");
    put_ks("invlpg", "suppressed");
    put_ks("apply", status_name(s));
    put_ks("accessed-after-read", (afterRead & kAccessed) != 0u ? "1" : "0");
    put_ks("result", (afterRead & kAccessed) == 0u ? "stale-translation-used" : "walked-anyway");
    kernel::serial::puts("\n");
    if (s != Status::Committed) fail("tlb-control-apply");
    if (s == Status::Committed) restore_or_stop(tx, "tlb-control-restore");
    if ((leaf(target) & ~(kAccessed | kDirty)) != (originalLeaf & ~(kAccessed | kDirty))) fail("tlb-control-leaf");
}

void Diagnostic::hole_transaction()
{
    const uint32_t tablesBefore = count_boot_tables();
    Transaction tx{};
    const Status s = apply(tx, policy, platform, target, Operation::ClearPresent, false);
    const uint64_t hole = leaf(target);
    // Nothing touches the page while it is not present.
    const uint64_t threePages[1] = {target};
    const LeafRangeResult permitted = audit(neighbourLow, 3u, kernelPhysical + (neighbourLow - imageBase), threePages, 1u);
    const LeafRangeResult unlisted = audit(neighbourLow, 3u, kernelPhysical + (neighbourLow - imageBase), nullptr, 0u);
    const LeafRangeResult whole = audit(imageBase, (imageEnd - imageBase) >> 12, kernelPhysical, guardHoles, guardHoleCount + 1u);
    const LeafRangeResult identity = audit(kernelPhysical, (imageEnd - imageBase) >> 12, kernelPhysical, nullptr, 0u);
    const uint32_t tablesDuring = count_boot_tables();
    Transaction second{};
    const Status again = apply(second, policy, platform, target, Operation::ClearPresent, false);

    kernel::serial::puts("[CPU7D1] tx-hole");
    put_ks("apply", status_name(s));
    put_kv("leaf", hole);
    put_ks("audit-permitted", leaf_range_status_name(permitted.status));
    put_kv("holes", permitted.authorizedHoles);
    put_ks("audit-unlisted", leaf_range_status_name(unlisted.status));
    put_kv("at", unlisted.firstBadVirtual);
    put_ks("audit-kernel", leaf_range_status_name(whole.status));
    put_kv("kernel-holes", whole.authorizedHoles);
    put_ks("audit-identity", leaf_range_status_name(identity.status));
    put_ks("second-apply", status_name(again));
    put_kv("tables", tablesDuring);
    kernel::serial::puts("\n");
    if (s != Status::Committed || (hole & kPresent) != 0u || (hole & kHoleMarker) == 0u ||
        (hole & kFrameMask) != targetFrame || permitted.status != LeafRangeStatus::Ok ||
        permitted.authorizedHoles != 1u || unlisted.status != LeafRangeStatus::UnexpectedHole ||
        unlisted.firstBadVirtual != target || whole.status != LeafRangeStatus::Ok ||
        whole.authorizedHoles != guardHoleCount + 1u || identity.status != LeafRangeStatus::Ok ||
        again != Status::AlreadyEdited || second.state != TxState::Idle ||
        tablesDuring != tablesBefore || !neighbours_unchanged()) {
        fail("tx-hole-apply");
    }

    const Status r = restore(tx, policy, platform);
    if (r == Status::Unsafe) fail_stop(nullptr, "tx-hole-restore");
    const uint64_t restored = leaf(target);
    bool intact = true;
    for (uint32_t i = 0; i < 512u; ++i) {
        if (words(target)[i] != pattern(i)) intact = false;
    }
    kernel::serial::puts("[CPU7D1] tx-hole");
    put_ks("restore", status_name(r));
    put_kv("leaf-after-restore", restored);
    put_ks("contents", intact ? "intact" : "CHANGED");
    kernel::serial::puts("\n");
    if (r != Status::Restored || restored != originalLeaf || !intact) fail("tx-hole-restore");
}

void Diagnostic::intervening_modification()
{
    Transaction tx{};
    const Status s = apply(tx, policy, platform, target, Operation::ClearPresent, false);
    uint64_t* entry = leaf_pointer(target);
    Status refused = Status::InvalidArgument;
    uint64_t kept = 0;
    if (s == Status::Committed && entry) {
        // An unrelated change to the (non-present) leaf: software bit 10.
        *reinterpret_cast<volatile uint64_t*>(entry) = tx.appliedEntry | (1ull << 10);
        refused = restore(tx, policy, platform);
        kept = leaf(target);
        *reinterpret_cast<volatile uint64_t*>(entry) = tx.appliedEntry;  // undo our own change
    }
    const Status r = restore(tx, policy, platform);
    if (r == Status::Unsafe) fail_stop(nullptr, "intervening-restore");
    kernel::serial::puts("[CPU7D1] tx-intervening");
    put_ks("apply", status_name(s));
    put_ks("restore-over-modified", status_name(refused));
    put_kv("leaf-kept", kept);
    put_ks("restore-after-undo", status_name(r));
    kernel::serial::puts("\n");
    if (s != Status::Committed || refused != Status::InterveningModification ||
        kept != (tx.appliedEntry | (1ull << 10)) || r != Status::Restored ||
        leaf(target) != originalLeaf) {
        fail("tx-intervening");
    }
}

static bool scoped_edit_returns_early(const Policy& policy, const Platform& platform,
                                      uint64_t target, uint64_t* leafDuring)
{
    ScopedEdit edit(policy, platform);
    if (edit.apply(target, Operation::ClearPresent, false) != Status::Committed) return false;
    LeafView view{};
    if (query(policy, platform, target, view) == Status::Committed) *leafDuring = view.entry;
    return true;  // early exit: the destructor must restore the leaf
}

void Diagnostic::scoped_early_exit()
{
    uint64_t during = 0;
    const bool applied = scoped_edit_returns_early(policy, platform, target, &during);
    const uint64_t after = leaf(target);
    kernel::serial::puts("[CPU7D1] scoped-edit");
    put_ks("applied", applied ? "1" : "0");
    put_kv("leaf-during", during);
    put_kv("leaf-after-scope", after);
    kernel::serial::puts("\n");
    if (!applied || (during & kPresent) != 0u || after != originalLeaf) fail("scoped-edit");
}

void Diagnostic::final_checks()
{
    const uint32_t tables = count_boot_tables();
    const uint64_t pages = (imageEnd - imageBase) >> 12;
    const LeafRangeResult v = audit(imageBase, pages, kernelPhysical, guardHoles, guardHoleCount);
    const LeafRangeResult id = audit(kernelPhysical, pages, kernelPhysical, nullptr, 0);
    const bool leaves = leaf(target) == originalLeaf && neighbours_unchanged();
    kernel::serial::puts("[CPU7D1] final");
    put_kv("tables", tables);
    put_ks("virtual-alias", leaf_range_status_name(v.status));
    put_ks("identity-alias", leaf_range_status_name(id.status));
    put_ks("leaves", leaves ? "original" : "CHANGED");
    put_kv("writes", s_ctx.writes);
    put_kv("invlpg", s_ctx.invalidations);
    kernel::serial::puts("\n");
    if (tables != bootTables || v.status != LeafRangeStatus::Ok || id.status != LeafRangeStatus::Ok ||
        !leaves) {
        fail("final");
    }
}

} // namespace

bool run_page_editor_diagnostic(const guideXOS::BootInfo* bootInfo)
{
    kernel::serial::puts("[CPU7D1] page-editor-diagnostic start cpus=bsp-only smp=0 production-guard-pages=see-CPU7D2 lapic-mmio=none\n");
    Diagnostic d{};
    d.boot = bootInfo;
    d.ok = true;
    d.failure = "none";
    if (d.setup()) {
        d.inventory();
        if (d.ok) {
            d.rejections();
            d.read_only_transaction();
            d.tlb_control();
            d.hole_transaction();
            d.intervening_modification();
            d.scoped_early_exit();
        }
        d.final_checks();
    }
    kernel::serial::puts("[CPU7D1] page-editor-diagnostic=");
    kernel::serial::puts(d.ok ? "passed" : "failed");
    kernel::serial::puts(" first-failure=");
    kernel::serial::puts(d.failure);
    kernel::serial::puts("\n");
    return d.ok;
}

} // namespace memory
} // namespace kernel

#endif
