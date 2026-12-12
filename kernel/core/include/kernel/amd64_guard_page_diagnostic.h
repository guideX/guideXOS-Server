//
// CPU7D2 opt-in guard-page diagnostic (GUARD_PAGE_DIAGNOSTIC=1|2, TCG lanes).
//   1: overflow the task-lifecycle stack with pushes. The push into the
//      guard faults, the #PF frame push faults again, and the CPU delivers
//      #DF on IST3, which reports the guard and halts.
//   2: read the boot-stack guard through a pointer while RSP is valid. The
//      #PF is delivered normally and the dispatcher reports and halts.
// Neither mode returns. The stock kernel does not compile this.
//

#ifndef KERNEL_AMD64_GUARD_PAGE_DIAGNOSTIC_H
#define KERNEL_AMD64_GUARD_PAGE_DIAGNOSTIC_H

namespace kernel {
namespace memory {

[[noreturn]] void run_guard_page_diagnostic();

} // namespace memory
} // namespace kernel

#endif // KERNEL_AMD64_GUARD_PAGE_DIAGNOSTIC_H
