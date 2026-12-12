//
// CPU7D2 opt-in guard-page diagnostic (GUARD_PAGE_DIAGNOSTIC=1|2).
// See include/kernel/amd64_guard_page_diagnostic.h. Development lanes only;
// the stock kernel does not compile this file.
//

#if defined(__x86_64__) || defined(_M_X64)

#include "include/kernel/amd64_guard_page_diagnostic.h"
#include "include/kernel/amd64_guard_pages.h"
#include "include/kernel/amd64_kernel_guard_pages.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/arch.h"

#ifndef GXOS_ENABLE_GUARD_PAGE_DIAGNOSTIC
#error "amd64_guard_page_diagnostic.cpp requires GUARD_PAGE_DIAGNOSTIC"
#endif

extern "C" {
extern char gxos_amd64_boot_stack_guard[];
extern char gxos_amd64_boot_stack_bottom[];
extern char gxos_task_lifecycle_stack_guard[];
extern char gxos_task_lifecycle_stack_bottom[];
void gxos_amd64_call_on_lifecycle_stack(void (*entry)(void*), void* context);
void gxos_cpu7d2_push_until_fault(void*);
uint64_t gxos_cpu7d2_read_address(uint64_t address);
extern char gxos_cpu7d2_read_site[];
}

namespace kernel {
namespace memory {
namespace {

using namespace guard_pages;

uint64_t addr(const void* p) { return reinterpret_cast<uint64_t>(p); }

void put_kv(const char* key, uint64_t value)
{
    kernel::serial::puts(" ");
    kernel::serial::puts(key);
    kernel::serial::puts("=0x");
    kernel::serial::put_hex64(value);
}

bool listed(uint64_t va)
{
    const uint64_t* h = holes();
    for (uint32_t i = 0; h && i < hole_count(); ++i) {
        if (h[i] == va) return true;
    }
    return false;
}

[[noreturn]] void fail(const char* what)
{
    kernel::serial::puts("[CPU7D2-DIAG] FAIL ");
    kernel::serial::puts(what);
    kernel::serial::puts(" halted=1\n");
    for (;;) asm volatile ("cli; hlt");
}

} // namespace

void run_guard_page_diagnostic()
{
    const uint32_t mode = GXOS_ENABLE_GUARD_PAGE_DIAGNOSTIC;
    kernel::serial::puts("[CPU7D2-DIAG] start");
    put_kv("mode", mode);
    kernel::serial::puts(" cpus=bsp-only lapic-mmio=none\n");
    if (!active() || hole_count() != kHoleCount) fail("guards-not-active");

    if (mode == 1u) {
        const uint64_t top = addr(gxos_task_lifecycle_stack_guard) + kGuardBytes - kGuardBytes / 4u;
        if (addr(gxos_task_lifecycle_stack_bottom) != addr(gxos_task_lifecycle_stack_guard) + kGuardBytes ||
            !listed(addr(gxos_task_lifecycle_stack_guard)) || !listed(top)) {
            fail("lifecycle-guard-layout");
        }
        kernel::serial::puts("[CPU7D2-DIAG] armed case=lifecycle-overflow");
        put_kv("stack-bottom", addr(gxos_task_lifecycle_stack_bottom));
        put_kv("guard-base", addr(gxos_task_lifecycle_stack_guard));
        kernel::serial::puts(" expect=pf-then-df-on-ist3\n");
        gxos_amd64_call_on_lifecycle_stack(&gxos_cpu7d2_push_until_fault, nullptr);
        fail("overflow-returned");
    }

    if (mode == 2u) {
        // The top guard page directly below the boot stack, and its frame.
        const uint64_t page = addr(gxos_amd64_boot_stack_bottom) - 4096u;
        if (!listed(page)) fail("boot-guard-not-listed");
        // Coverage evidence: the physical identity alias of the same frame is
        // still mapped. Read only; the guard frame holds zeroed BSS.
        // Find it by walking: the guard's frame is the region's physicalBase.
        uint64_t frame = 0;
        {
            uint64_t cr3 = kernel::arch::read_cr3() & 0x000FFFFFFFFFF000ull;
            const uint64_t* t = reinterpret_cast<const uint64_t*>(cr3);
            for (uint32_t level = 0; level < 3u && t; ++level) {
                const uint64_t e = t[(page >> (39u - 9u * level)) & 0x1FFu];
                t = (e & 1u) ? reinterpret_cast<const uint64_t*>(e & 0x000FFFFFFFFFF000ull) : nullptr;
            }
            const uint64_t leaf = t ? t[(page >> 12) & 0x1FFu] : 0u;
            kernel::serial::puts("[CPU7D2-DIAG] boot-guard-leaf");
            put_kv("va", page);
            put_kv("leaf", leaf);
            kernel::serial::puts((leaf & 1u) == 0u && (leaf & (1u << 9)) != 0u ? " state=hole\n" : " state=UNEXPECTED\n");
            if ((leaf & 1u) != 0u || (leaf & (1u << 9)) == 0u) fail("boot-guard-leaf");
            frame = leaf & 0x000FFFFFFFFFF000ull;
        }
        const uint64_t identityValue = gxos_cpu7d2_read_address(frame);
        kernel::serial::puts("[CPU7D2-DIAG] identity-alias");
        put_kv("frame", frame);
        put_kv("value", identityValue);
        kernel::serial::puts(" result=readable-virtual-only-coverage\n");

        kernel::serial::puts("[CPU7D2-DIAG] armed case=boot-guard-read");
        put_kv("address", page + 0x800u);
        put_kv("site", addr(gxos_cpu7d2_read_site));
        kernel::serial::puts(" expect=pf-classified-halt\n");
        (void)gxos_cpu7d2_read_address(page + 0x800u);
        fail("guard-read-returned");
    }
    fail("unknown-mode");
}

} // namespace memory
} // namespace kernel

#endif // __x86_64__
