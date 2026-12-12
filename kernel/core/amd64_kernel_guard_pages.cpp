//
// AMD64 kernel stack guard pages (CPU7D2): kernel binding.
//
// Supplies the Platform for the CPU7D1 page editor, builds the guard plan
// from the linked stack symbols, installs every hole once before the first
// STI, re-audits the kernel virtual and identity aliases with the CPU4 leaf
// walker, and classifies #PF/#DF addresses against the live guards.
//

#if defined(__x86_64__) || defined(_M_X64)

#include "include/kernel/amd64_guard_pages.h"
#include "include/kernel/amd64_kernel_guard_pages.h"
#include "include/kernel/amd64_kernel_page_editor.h"
#include "include/kernel/amd64_boot_page_tables.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/arch.h"
#include "../arch/amd64/include/arch/cpu_capabilities.h"

extern "C" {
extern char __kernel_start[];
extern char __kernel_end[];
extern char __bss_start[];
extern char gxos_amd64_boot_stack_guard[];
extern char gxos_amd64_boot_stack_bottom[];
extern char gxos_amd64_boot_stack_top[];
extern char gxos_amd64_interrupt_stacks_end[];
extern char gxos_exception_stack[];
extern char gxos_exception_stack_end[];
extern char gxos_amd64_nested_fatal_stack[];
extern char gxos_amd64_nested_fatal_stack_end[];
extern char gxos_amd64_irq_stack[];
extern char gxos_amd64_irq_stack_end[];
extern char gxos_amd64_nmi_stack[];
extern char gxos_amd64_nmi_stack_end[];
extern char gxos_amd64_double_fault_stack[];
extern char gxos_amd64_double_fault_stack_end[];
extern char gxos_amd64_machine_check_stack[];
extern char gxos_amd64_machine_check_stack_end[];
extern char gxos_amd64_user_entry_stack_guard[];
extern char gxos_amd64_user_entry_stack_bottom[];
extern char gxos_amd64_user_entry_stack_top[];
extern char gxos_task_lifecycle_stack_guard[];
extern char gxos_task_lifecycle_stack_bottom[];
extern char gxos_task_lifecycle_stack_top[];
extern volatile uint64_t gxos_amd64_exception_depth;
extern volatile uint64_t gxos_amd64_nmi_during_fatal_count;
}

namespace kernel {
namespace memory {
namespace guard_pages {
namespace {

using namespace page_editor;
using guideXOS::amd64_boot_paging::kIdentityLimit;

constexpr uint32_t kIa32Efer = 0xC0000080u;
constexpr uint64_t kExpectedImageBase = 0x100000u;
constexpr uint32_t kProtectedCount = 15;

struct State {
    uint64_t kernelPhysical;
    uint64_t kernelSize;
    bool bootImage;
    bool attempted;
    bool active;
    Plan plan;
    ProtectedRange protectedRanges[kProtectedCount];
    Policy policy;
    Transaction txs[kHoleCount];
};

State s_state;

uint64_t addr(const volatile void* p) { return reinterpret_cast<uint64_t>(p); }

uint64_t* map_table(void*, uint64_t physical)
{
    if (physical >= kIdentityLimit) return nullptr;
    return reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(physical));
}
void* map_physical(void*, uint64_t physical)
{
    if (physical >= kIdentityLimit) return nullptr;
    return reinterpret_cast<void*>(static_cast<uintptr_t>(physical));
}
uint64_t read_cr0(void*) { return kernel::arch::read_cr0(); }
uint64_t read_cr3(void*) { return kernel::arch::read_cr3(); }
uint64_t read_cr4(void*) { return kernel::arch::read_cr4(); }
uint64_t read_efer(void*) { return kernel::arch::read_msr(kIa32Efer); }
uint64_t read_rsp(void*)
{
    uint64_t rsp;
    asm volatile ("mov %%rsp, %0" : "=r"(rsp));
    return rsp;
}
void write_entry(void*, uint64_t* entry, uint64_t value)
{
    *reinterpret_cast<volatile uint64_t*>(entry) = value;
    asm volatile ("" : : : "memory");
}
void invalidate(void*, uint64_t va) { kernel::arch::invalidate_tlb_entry(va); }
uint64_t enter_critical(void*)
{
    uint64_t flags;
    asm volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}
void leave_critical(void*, uint64_t saved)
{
    if ((saved & (1ull << 9)) != 0u) asm volatile ("sti" : : : "memory");
}
[[noreturn]] void fail_stop(void*, const char* reason)
{
    asm volatile ("cli" : : : "memory");
    kernel::serial::puts("[CPU7D2] FATAL guard-pages fail-stop reason=");
    kernel::serial::puts(reason);
    kernel::serial::puts(" halted=1\n");
    for (;;) asm volatile ("cli; hlt" : : : "memory");
}

Platform make_platform()
{
    Platform p{};
    p.context = &s_state;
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

void put_kv(const char* key, uint64_t value)
{
    kernel::serial::puts(" ");
    kernel::serial::puts(key);
    kernel::serial::puts("=0x");
    kernel::serial::put_hex64(value);
}

void put_ks(const char* key, const char* value)
{
    kernel::serial::puts(" ");
    kernel::serial::puts(key);
    kernel::serial::puts("=");
    kernel::serial::puts(value);
}

void report_inactive(const char* reason, const char* detail)
{
    kernel::serial::puts("[CPU7D2] guard-pages=inactive");
    put_ks("reason", reason);
    if (detail) put_ks("detail", detail);
    kernel::serial::puts("\n");
}

// Lowest byte of the boot stack written since the loader zeroed the BSS.
uint64_t boot_stack_peak_bytes()
{
    const volatile uint64_t* words = reinterpret_cast<const volatile uint64_t*>(gxos_amd64_boot_stack_bottom);
    const uint64_t count = (addr(gxos_amd64_boot_stack_top) - addr(gxos_amd64_boot_stack_bottom)) / 8u;
    for (uint64_t i = 0; i < count; ++i) {
        if (words[i] != 0u) return (count - i) * 8u;
    }
    return 0u;
}

bool make_layout(LayoutInput& in)
{
    in = LayoutInput{};
    in.imageBase = kExpectedImageBase;
    in.imageEnd = (kExpectedImageBase + s_state.kernelSize + kPageOffsetMask) & ~kPageOffsetMask;
    in.bssStart = addr(__bss_start);
    in.kernelPhysical = s_state.kernelPhysical;
    if (addr(__kernel_start) != kExpectedImageBase || addr(__kernel_end) > in.imageEnd) return false;

    in.guardBase[kBootStackGuard] = addr(gxos_amd64_boot_stack_guard);
    in.stacks[kBootStackGuard] = {addr(gxos_amd64_boot_stack_bottom), addr(gxos_amd64_boot_stack_top)};
    const StackSpan interrupt[6] = {
        {addr(gxos_exception_stack), addr(gxos_exception_stack_end)},
        {addr(gxos_amd64_nested_fatal_stack), addr(gxos_amd64_nested_fatal_stack_end)},
        {addr(gxos_amd64_irq_stack), addr(gxos_amd64_irq_stack_end)},
        {addr(gxos_amd64_nmi_stack), addr(gxos_amd64_nmi_stack_end)},
        {addr(gxos_amd64_double_fault_stack), addr(gxos_amd64_double_fault_stack_end)},
        {addr(gxos_amd64_machine_check_stack), addr(gxos_amd64_machine_check_stack_end)},
    };
    for (uint32_t i = 0; i < 6u; ++i) {
        in.guardBase[kExceptionGuard + i] = interrupt[i].base - kGuardBytes;
        in.stacks[kExceptionGuard + i] = interrupt[i];
    }
    in.guardBase[kInterruptTrailingGuard] = addr(gxos_amd64_interrupt_stacks_end) - kGuardBytes;
    in.stacks[kInterruptTrailingGuard] = interrupt[5];
    in.guardBase[kUserEntryGuard] = addr(gxos_amd64_user_entry_stack_guard);
    in.stacks[kUserEntryGuard] = {addr(gxos_amd64_user_entry_stack_bottom), addr(gxos_amd64_user_entry_stack_top)};
    in.guardBase[kLifecycleGuard] = addr(gxos_task_lifecycle_stack_guard);
    in.stacks[kLifecycleGuard] = {addr(gxos_task_lifecycle_stack_bottom), addr(gxos_task_lifecycle_stack_top)};
    return true;
}

void make_protected_ranges(const LayoutInput& in)
{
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
    ProtectedRange* r = s_state.protectedRanges;
    r[0] = {in.imageBase, in.bssStart};  // code, read-only data, data
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        if (i == kInterruptTrailingGuard) continue;  // same stack as kMachineCheckGuard
        const uint32_t slot = i < kInterruptTrailingGuard ? 1u + i : i;
        r[slot] = {in.stacks[i].base, in.stacks[i].top};
    }
    r[10] = {idt.base, idt.base + idt.limit + 1u};
    r[11] = {gdt.base, gdt.base + gdt.limit + 1u};
    r[12] = {tssBase, tssEnd};
    r[13] = {addr(&gxos_amd64_exception_depth), addr(&gxos_amd64_nmi_during_fatal_count) + 8u};
    r[14] = {addr(&s_state), addr(&s_state) + sizeof(s_state)};
}

} // namespace

void set_boot_image(uint64_t kernelPhysicalBase, uint64_t kernelPhysicalSize)
{
    s_state.kernelPhysical = kernelPhysicalBase;
    s_state.kernelSize = kernelPhysicalSize;
    s_state.bootImage = kernelPhysicalBase != 0u && kernelPhysicalSize != 0u &&
                        (kernelPhysicalBase & kPageOffsetMask) == 0u;
}

void install_at_boot()
{
    if (s_state.attempted) return;
    s_state.attempted = true;
    if (!s_state.bootImage) {
        report_inactive("no-uefi-bootinfo", nullptr);
        return;
    }

    const auto caps = kernel::arch::amd64::read_cpu_capabilities();
    const uint32_t physicalBits = caps.physical_address_bits;
    LayoutInput in{};
    if (physicalBits < 32u || physicalBits > 52u || !make_layout(in)) {
        report_inactive("image-inputs", nullptr);
        return;
    }
    const PlanStatus planned = build_plan(in, s_state.plan);
    if (planned != PlanStatus::Ok) {
        report_inactive("layout", plan_status_name(planned));
        return;
    }
    make_protected_ranges(in);
    s_state.policy = Policy{kernel::arch::read_cr3() & kFrameMask, in.imageBase, in.imageEnd,
                            1ull << physicalBits, s_state.plan.regions, kGuardCount,
                            s_state.protectedRanges, kProtectedCount};
    const Platform platform = make_platform();
    const uint64_t peak = boot_stack_peak_bytes();

    const InstallResult r = install(s_state.txs, s_state.plan, s_state.policy, platform);
    if (r.status == Status::Unsafe) fail_stop(nullptr, "install-unsafe");
    if (r.status != Status::Committed) {
        kernel::serial::puts("[CPU7D2] guard-pages=inactive reason=install-rejected");
        put_ks("status", status_name(r.status));
        put_ks("guard", guard_name(r.failedHole / kGuardPages));
        put_kv("hole", s_state.plan.holes[r.failedHole]);
        put_kv("rolled-back", r.restored);
        kernel::serial::puts(" restore=verified\n");
        return;
    }

    // Both aliases, leaf by leaf, under the CPU4 rules: the virtual alias may
    // hold exactly the guard holes, the identity alias none.
    const uint64_t pages = (in.imageEnd - in.imageBase) >> 12;
    const LeafRangeResult virt = check_kernel_leaf_range(s_state.policy.kernelRoot, in.imageBase, pages,
        in.kernelPhysical, s_state.plan.holes, kHoleCount, &map_physical, nullptr);
    const LeafRangeResult ident = check_kernel_leaf_range(s_state.policy.kernelRoot, in.kernelPhysical, pages,
        in.kernelPhysical, nullptr, 0u, &map_physical, nullptr);
    const uint32_t bad = verify_installed(s_state.txs, s_state.plan, s_state.policy, platform);
    if (virt.status != LeafRangeStatus::Ok || virt.authorizedHoles != kHoleCount ||
        virt.pagesChecked != pages || ident.status != LeafRangeStatus::Ok ||
        ident.authorizedHoles != 0u || ident.pagesChecked != pages || bad != kHoleCount) {
        kernel::serial::puts("[CPU7D2] guard-pages audit-failed");
        put_ks("virtual", leaf_range_status_name(virt.status));
        put_kv("virtual-holes", virt.authorizedHoles);
        put_kv("virtual-at", virt.firstBadVirtual);
        put_ks("identity", leaf_range_status_name(ident.status));
        put_kv("identity-at", ident.firstBadVirtual);
        put_kv("verify-bad-hole", bad);
        kernel::serial::puts("\n");
        for (uint32_t h = kHoleCount; h-- > 0;) {
            if (restore(s_state.txs[h], s_state.policy, platform) != Status::Restored) {
                fail_stop(nullptr, "audit-rollback-unsafe");
            }
        }
        report_inactive("audit", "rolled-back");
        return;
    }

    s_state.active = true;
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        kernel::serial::puts("[CPU7D2] guard");
        put_ks("name", guard_name(i));
        put_kv("base", s_state.plan.guardBase[i]);
        put_kv("end", s_state.plan.guardBase[i] + kGuardBytes);
        put_kv("frame", s_state.plan.regions[i].physicalBase);
        put_kv("leaf", s_state.txs[i * kGuardPages].appliedEntry);
        kernel::serial::puts("\n");
    }
    kernel::serial::puts("[CPU7D2] guard-pages=active");
    put_kv("count", kGuardCount);
    put_kv("pages", kHoleCount);
    put_kv("guard-bytes", kGuardBytes);
    put_kv("max-step-bytes", kMaxStackStepBytes);
    put_ks("virtual-audit", leaf_range_status_name(virt.status));
    put_kv("virtual-holes", virt.authorizedHoles);
    put_ks("identity-audit", leaf_range_status_name(ident.status));
    put_kv("checked", pages);
    put_kv("boot-stack-peak-bytes", peak);
    put_ks("identity-alias", "mapped-writable");
    put_ks("cpus", "bsp-only");
    kernel::serial::puts("\n");
}

bool active() { return s_state.active; }
uint32_t hole_count() { return s_state.active ? kHoleCount : 0u; }
const uint64_t* holes() { return s_state.active ? s_state.plan.holes : nullptr; }

bool report_if_guard_hit(const char* via, uint64_t address, uint64_t rip, uint64_t rsp, uint64_t errorCode)
{
    if (!s_state.active) return false;
    const uint32_t id = classify(s_state.plan, address);
    if (id == kGuardCount) return false;
    kernel::serial::puts("[CPU7D2] guard-page-hit");
    put_ks("via", via);
    put_ks("guard", guard_name(id));
    put_kv("address", address);
    put_kv("guard-base", s_state.plan.guardBase[id]);
    put_kv("rip", rip);
    put_kv("rsp", rsp);
    put_kv("error", errorCode);
    put_ks("policy", "halt-no-recovery");
    kernel::serial::puts("\n");
    return true;
}

} // namespace guard_pages
} // namespace memory
} // namespace kernel

#endif // __x86_64__
