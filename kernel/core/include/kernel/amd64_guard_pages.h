//
// AMD64 kernel stack guard pages (CPU7D2): kernel entry points.
// The policy and transactions live in amd64_kernel_guard_pages.h.
//

#ifndef KERNEL_AMD64_GUARD_PAGES_H
#define KERNEL_AMD64_GUARD_PAGES_H

#include <stdint.h>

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

} // namespace guard_pages
} // namespace memory
} // namespace kernel

#endif // KERNEL_AMD64_GUARD_PAGES_H
