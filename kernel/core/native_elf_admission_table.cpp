// CPU7D5: the Native ELF admission table linked into this kernel.
//
// build.ps1 writes kernel/build/<arch>/generated/native_elf_admission_table.inc
// from the stack-gate results of the packages it is about to stage, forces
// this file to recompile, and then checks that kernel.elf contains exactly
// that table. A kernel built any other way gets the empty table below and
// refuses every Native ELF launch.

#include "include/kernel/native_elf_admission.h"

namespace kernel {
namespace native_elf {

#if __has_include("native_elf_admission_table.inc")
alignas(16) extern const uint8_t g_admissionTable[] = {
#include "native_elf_admission_table.inc"
};
#else
alignas(16) extern const uint8_t g_admissionTable[] = {
    'G', 'X', 'N', 'E', 'A', 'D', 'M', '1',
    1, 0, 64, 0, 0, 2, 0, 0,  // format 1, header 64, record 512, count 0
    64, 0, 0, 0, 0, 0, 0, 0,  // total 64, profile none
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};
#endif

extern const uint32_t g_admissionTableBytes = static_cast<uint32_t>(sizeof(g_admissionTable));

} // namespace native_elf
} // namespace kernel
