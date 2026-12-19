//
// AMD64 kernel stack guard pages (CPU7D2): kernel entry points.
// The policy and transactions live in amd64_kernel_guard_pages.h.
//

#ifndef KERNEL_AMD64_GUARD_PAGES_H
#define KERNEL_AMD64_GUARD_PAGES_H

#include <stdint.h>
#include "amd64_native_elf_stack.h"

namespace kernel {
namespace memory {
namespace guard_pages {

// Records the loader's kernel image placement (UEFI BootInfo). Without it
// (Multiboot) the guards stay inactive and the boot says so.
void set_boot_image(uint64_t kernelPhysicalBase, uint64_t kernelPhysicalSize);

// Called once from interrupts::init after the GDT, TSS and IDT are loaded and
// verified and before the first STI. Applies every guard hole on the kernel
// root, re-audits both kernel aliases, and reports one line. A second call is
// a no-op. Rejections roll back to an unguarded boot; an unverifiable state
// fail-stops.
void install_at_boot();

bool active();
uint32_t hole_count();          // 0 unless active
const uint64_t* holes();        // virtual addresses of the live holes

// Fault classification. If address lies in a live guard, prints the
// [CPU7D2] guard-page-hit line and returns true; the caller must then halt
// without resuming. Uses only polled serial output and static data.
bool report_if_guard_hit(const char* via, uint64_t address, uint64_t rip, uint64_t rsp,
                         uint64_t errorCode);
// CPU7D3: report_if_guard_hit also classifies the live Native ELF runtime
// stack guard ([CPU7D3] runtime-stack-guard-hit) with the same contract.

// ---- CPU7D3: the Native ELF runtime stack slot (amd64_native_elf_stack.h).
//
// The slot is planned at the end of install_at_boot, only when the fixed
// guards are active. CPU7D4: a Native ELF runs only on a guarded, verified
// slot. Without one (no UEFI BootInfo, a rejected CPU7D2 install, a slot
// planning failure, or a guard that cannot be installed and verified) the
// acquire is Refused with a [CPU7D4] runtime-stack ... result=refused line and
// the launch fails; there is no unguarded fallback in any build.
enum class RuntimeStackMode : uint8_t { None = 0, Guarded, Refused };

struct RuntimeStack {
    RuntimeStackMode mode;
    runtime_stack::Lease lease;   // Guarded only
    uint64_t owner;
    uint64_t generation;
    uint64_t guardBase;           // 0 unless Guarded
    uint64_t guardEnd;
    uint64_t stackBase;
    uint64_t stackTop;
    uint64_t peakBytes;           // set by runtime_stack_release
    bool released;
};

RuntimeStackMode runtime_stack_acquire(uint64_t owner, RuntimeStack* out);
// Moves a Guarded lease to InUse and returns the stack top to run on, or 0
// if the stack must not be used.
uint64_t runtime_stack_enter(RuntimeStack* stack);
// Restores the guard and frees the slot. Must run on the kernel stack with no
// saved continuation in the slot; fail-stops if the page tables cannot be
// verified. Returns false (and keeps the slot reserved) on a refused release.
bool runtime_stack_release(RuntimeStack* stack, uint64_t recoveryRsp);
// True while a runtime holds the slot and address is in [guard, stack top].
bool runtime_stack_owns(uint64_t address);

} // namespace guard_pages
} // namespace memory
} // namespace kernel

#endif // KERNEL_AMD64_GUARD_PAGES_H
