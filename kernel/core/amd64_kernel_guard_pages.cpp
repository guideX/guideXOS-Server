//
// AMD64 kernel stack guard pages (CPU7D2): kernel binding.
//
// Supplies the Platform for the CPU7D1 page editor, builds the guard plan
// from the linked stack symbols, installs every hole once before the first
// STI, re-audits the kernel virtual and identity aliases with the CPU4 leaf
// walker, and classifies #PF/#DF addresses against the live guards.
//

#if defined(__x86_64__) || defined(_M_X64)

#include <stddef.h>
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
extern char gxos_native_runtime_stack_guard[];
extern char gxos_native_runtime_stack_bottom[];
extern char gxos_native_runtime_stack_top[];
uintptr_t gxos_kernel_heap_base();
size_t gxos_kernel_heap_total_bytes();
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
// CPU7D3 runtime slot: heap, 10 fixed guards, 9 fixed stacks, guard state.
constexpr uint32_t kRuntimeForeignCount = 21;
// The CPU7D2 protected ranges plus the runtime usable stack and the heap.
constexpr uint32_t kRuntimeProtectedCount = kProtectedCount + 2u;

struct RuntimeSlot {
    bool planned;
    const char* unavailableReason;
    runtime_stack::Slot slot;
    ProtectedRange foreign[kRuntimeForeignCount];
    ProtectedRange protectedRanges[kRuntimeProtectedCount];
    Policy policy;
    bool unguardedBusy;
    uint64_t unguardedGeneration;
};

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
    RuntimeSlot runtime;  // inside s_state, so protected range 14 covers it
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

// ---- CPU7D3 runtime stack slot

void plan_runtime_slot(const LayoutInput& in)
{
    RuntimeSlot& rt = s_state.runtime;
    ProtectedRange* f = rt.foreign;
    uint32_t n = 0;
    const uint64_t heap = static_cast<uint64_t>(gxos_kernel_heap_base());
    f[n++] = {heap, heap + static_cast<uint64_t>(gxos_kernel_heap_total_bytes())};
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        f[n++] = {s_state.plan.guardBase[i], s_state.plan.guardBase[i] + kGuardBytes};
    }
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        if (i == kInterruptTrailingGuard) continue;
        f[n++] = {in.stacks[i].base, in.stacks[i].top};
    }
    f[n++] = {addr(&s_state), addr(&s_state) + sizeof(s_state)};

    runtime_stack::Layout layout{};
    layout.imageBase = in.imageBase;
    layout.imageEnd = in.imageEnd;
    layout.bssStart = in.bssStart;
    layout.kernelPhysical = in.kernelPhysical;
    layout.guardBase = addr(gxos_native_runtime_stack_guard);
    layout.stackBase = addr(gxos_native_runtime_stack_bottom);
    layout.stackTop = addr(gxos_native_runtime_stack_top);
    layout.foreign = f;
    layout.foreignCount = n;
    runtime_stack::PlanStatus planned = runtime_stack::PlanStatus::Ok;
    if (n != kRuntimeForeignCount ||
        runtime_stack::plan_slot(rt.slot, layout, planned) != runtime_stack::Result::Ok) {
        rt.unavailableReason = "layout";
        kernel::serial::puts("[CPU7D3] runtime-stack=unguarded reason=layout");
        put_ks("detail", runtime_stack::plan_status_name(planned));
        kernel::serial::puts("\n");
        return;
    }
    for (uint32_t i = 0; i < kProtectedCount; ++i) rt.protectedRanges[i] = s_state.protectedRanges[i];
    rt.protectedRanges[kProtectedCount] = {layout.stackBase, layout.stackTop};
    rt.protectedRanges[kProtectedCount + 1u] = f[0];
    rt.policy = Policy{s_state.policy.kernelRoot, s_state.policy.imageVirtualBase,
                       s_state.policy.imageVirtualEnd, s_state.policy.physicalLimit,
                       &rt.slot.plan.region, 1u, rt.protectedRanges, kRuntimeProtectedCount};
    rt.planned = true;
    const runtime_stack::Plan& plan = rt.slot.plan;
    kernel::serial::puts("[CPU7D3] runtime-stack");
    put_ks("slot", runtime_stack::slot_state_name(rt.slot.state));
    put_kv("guard", plan.guardBase);
    put_kv("guard-end", plan.guardBase + runtime_stack::kGuardBytes);
    put_kv("stack", plan.stackBase);
    put_kv("stack-top", plan.stackTop);
    put_kv("usable-bytes", runtime_stack::kUsableBytes);
    put_kv("guard-bytes", runtime_stack::kGuardBytes);
    put_kv("guard-frame", plan.guardPhysical);
    put_kv("stack-frame", plan.stackPhysical);
    put_kv("entry-rsp", runtime_stack::entry_call_rsp(plan.stackTop));
    put_kv("foreign", n);
    put_ks("owner", "native-elf");
    put_ks("concurrency", "single-runtime");
    kernel::serial::puts("\n");
}

uint64_t usable_peak_bytes(uint64_t base, uint64_t top)
{
    const volatile uint64_t* words = reinterpret_cast<const volatile uint64_t*>(base);
    const uint64_t count = (top - base) / 8u;
    for (uint64_t i = 0; i < count; ++i) {
        if (words[i] != 0u) return (count - i) * 8u;
    }
    return 0u;
}

void zero_usable(uint64_t base, uint64_t top)
{
    volatile uint64_t* words = reinterpret_cast<volatile uint64_t*>(base);
    const uint64_t count = (top - base) / 8u;
    for (uint64_t i = 0; i < count; ++i) words[i] = 0u;
}

void put_runtime_line(const char* event, const RuntimeStack& s)
{
    kernel::serial::puts("[CPU7D3] runtime-stack ");
    kernel::serial::puts(event);
    put_kv("owner", s.owner);
    put_kv("generation", s.generation);
    put_ks("guard", s.mode == RuntimeStackMode::Guarded ? "active"
                    : s.mode == RuntimeStackMode::Unguarded ? "unavailable" : "refused");
    put_ks("slot", s_state.runtime.planned ? runtime_stack::slot_state_name(s_state.runtime.slot.state)
                                           : "unplanned");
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
    plan_runtime_slot(in);
}

bool active() { return s_state.active; }
uint32_t hole_count() { return s_state.active ? kHoleCount : 0u; }
const uint64_t* holes() { return s_state.active ? s_state.plan.holes : nullptr; }

bool report_if_guard_hit(const char* via, uint64_t address, uint64_t rip, uint64_t rsp, uint64_t errorCode)
{
    if (!s_state.active) return false;
    const uint32_t id = classify(s_state.plan, address);
    if (id == kGuardCount) {
        // CPU7D3: the live Native ELF runtime guard, from the slot record only.
        const RuntimeSlot& rt = s_state.runtime;
        if (!rt.planned || !runtime_stack::classify(rt.slot, address)) return false;
        kernel::serial::puts("[CPU7D3] runtime-stack-guard-hit");
        put_ks("via", via);
        put_ks("guard", "native-elf-runtime-stack");
        put_kv("owner", rt.slot.owner);
        put_kv("generation", rt.slot.generation);
        put_ks("slot", runtime_stack::slot_state_name(rt.slot.state));
        put_kv("address", address);
        put_kv("guard-base", rt.slot.plan.guardBase);
        put_kv("guard-end", rt.slot.plan.guardBase + runtime_stack::kGuardBytes);
        put_kv("stack-base", rt.slot.plan.stackBase);
        put_kv("rip", rip);
        put_kv("rsp", rsp);
        put_kv("error", errorCode);
        put_ks("policy", "halt-no-recovery");
        kernel::serial::puts("\n");
        return true;
    }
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

RuntimeStackMode runtime_stack_acquire(uint64_t owner, RuntimeStack* out)
{
    RuntimeSlot& rt = s_state.runtime;
    *out = RuntimeStack{};
    out->owner = owner;
    if (!rt.planned) {
        // No fixed guards on this boot (reported at boot): same slot, unguarded.
        if (rt.unguardedBusy || owner == 0u) {
            out->mode = RuntimeStackMode::Refused;
            put_runtime_line("acquire", *out);
            put_ks("result", "busy");
            kernel::serial::puts("\n");
            return out->mode;
        }
        rt.unguardedBusy = true;
        out->mode = RuntimeStackMode::Unguarded;
        out->generation = ++rt.unguardedGeneration;
        out->stackBase = addr(gxos_native_runtime_stack_bottom);
        out->stackTop = addr(gxos_native_runtime_stack_top);
        zero_usable(out->stackBase, out->stackTop);
        put_runtime_line("acquire", *out);
        put_ks("reason", s_state.active ? (rt.unavailableReason ? rt.unavailableReason : "unplanned")
                                        : "fixed-guards-inactive");
        put_kv("stack", out->stackBase);
        put_kv("stack-top", out->stackTop);
        kernel::serial::puts("\n");
        return out->mode;
    }

    const Platform platform = make_platform();
    const runtime_stack::Result r = runtime_stack::acquire(rt.slot, rt.policy, platform, owner, out->lease);
    if (r == runtime_stack::Result::Unsafe) fail_stop(nullptr, "runtime-stack-acquire-unsafe");
    if (r != runtime_stack::Result::Ok) {
        out->mode = RuntimeStackMode::Refused;
        put_runtime_line("acquire", *out);
        put_ks("result", runtime_stack::result_name(r));
        put_ks("editor", status_name(rt.slot.lastEditorStatus));
        put_kv("failed-hole", rt.slot.failedHole);
        put_ks("fallback", "none");
        kernel::serial::puts("\n");
        return out->mode;
    }
    out->mode = RuntimeStackMode::Guarded;
    out->generation = out->lease.generation;
    out->guardBase = out->lease.guardBase;
    out->guardEnd = out->lease.guardBase + runtime_stack::kGuardBytes;
    out->stackBase = out->lease.stackBase;
    out->stackTop = out->lease.stackTop;
    zero_usable(out->stackBase, out->stackTop);
    put_runtime_line("acquire", *out);
    put_kv("guard-base", out->guardBase);
    put_kv("guard-end", out->guardEnd);
    put_kv("stack", out->stackBase);
    put_kv("stack-top", out->stackTop);
    put_kv("holes", runtime_stack::kGuardPages);
    put_kv("hole-leaf", rt.slot.txs[0].appliedEntry);
    put_kv("cr3", kernel::arch::read_cr3() & kFrameMask);
    put_ks("verify", "holes,usable,neighbours");
    kernel::serial::puts("\n");
    return out->mode;
}

uint64_t runtime_stack_enter(RuntimeStack* stack)
{
    if (!stack) return 0u;
    if (stack->mode == RuntimeStackMode::Unguarded) return stack->stackTop;
    if (stack->mode != RuntimeStackMode::Guarded) return 0u;
    uint64_t top = 0u;
    const runtime_stack::Result r = runtime_stack::enter(s_state.runtime.slot, stack->lease, top);
    if (r != runtime_stack::Result::Ok) {
        put_runtime_line("enter", *stack);
        put_ks("result", runtime_stack::result_name(r));
        kernel::serial::puts("\n");
        return 0u;
    }
    return top;
}

bool runtime_stack_release(RuntimeStack* stack, uint64_t recoveryRsp)
{
    RuntimeSlot& rt = s_state.runtime;
    if (!stack || stack->released) {
        kernel::serial::puts("[CPU7D3] runtime-stack release result=double-release\n");
        return false;
    }
    if (stack->mode == RuntimeStackMode::Unguarded) {
        if (!rt.unguardedBusy || stack->generation != rt.unguardedGeneration) {
            kernel::serial::puts("[CPU7D3] runtime-stack release result=stale-lease\n");
            return false;
        }
        stack->peakBytes = usable_peak_bytes(stack->stackBase, stack->stackTop);
        rt.unguardedBusy = false;
        stack->released = true;
        put_runtime_line("release", *stack);
        put_kv("peak-bytes", stack->peakBytes);
        kernel::serial::puts("\n");
        return true;
    }
    if (stack->mode != RuntimeStackMode::Guarded) return false;
    stack->peakBytes = usable_peak_bytes(stack->stackBase, stack->stackTop);
    const Platform platform = make_platform();
    const runtime_stack::Result r = runtime_stack::release(rt.slot, stack->lease, rt.policy, platform,
                                                           recoveryRsp);
    if (r == runtime_stack::Result::Unsafe) fail_stop(nullptr, "runtime-stack-release-unsafe");
    put_runtime_line("release", *stack);
    put_ks("result", runtime_stack::result_name(r));
    if (r == runtime_stack::Result::Ok) {
        stack->released = true;
        put_kv("holes-restored", runtime_stack::kGuardPages);
        put_kv("leaf", rt.slot.txs[0].originalEntry);
        put_kv("peak-bytes", stack->peakBytes);
        put_kv("acquisitions", rt.slot.acquisitions);
        put_kv("releases", rt.slot.releases);
    }
    kernel::serial::puts("\n");
    return r == runtime_stack::Result::Ok;
}

bool runtime_stack_owns(uint64_t address)
{
    const RuntimeSlot& rt = s_state.runtime;
    if (rt.planned) {
        return (rt.slot.state == runtime_stack::SlotState::GuardActive ||
                rt.slot.state == runtime_stack::SlotState::InUse) &&
               address >= rt.slot.plan.guardBase && address <= rt.slot.plan.stackTop;
    }
    return rt.unguardedBusy && address >= addr(gxos_native_runtime_stack_bottom) &&
           address <= addr(gxos_native_runtime_stack_top);
}

} // namespace guard_pages
} // namespace memory
} // namespace kernel

#endif // __x86_64__
