# RECOVERY6 kernel stack-protection design

## Decision

Use a combination of a page-aligned, per-invocation CPL0 stack with an unmapped lower guard page, compiler stack probing for large frames, and an exception-entry path that reaches dedicated emergency stacks before touching the exhausted REXX stack. Keep the interpreter disabled until the mapping, exception, and cumulative-budget work is implemented and qualified.

An inaccessible page alone is not sufficient. A 6,368-byte static frame is larger than one 4 KiB page, and current AMD64 flags explicitly disable stack argument probing, stack checking, and stack protection. Without probing or explicit stack-budget checks, a single frame may skip past a one-page guard. A guard fault is also unsafe if the CPU or exception stub first pushes its frame on the exhausted REXX stack.

## Option review

| Mechanism | What exists | Missing guarantee | Decision |
| --- | --- | --- | --- |
| Page-aligned stack plus guard | The current helper owns and frees one 1 MiB heap buffer. `TaskAddressSpace` has an unmapped guard page for CPL3 task stacks. `physical_frame_owner` manages frames. | No generic per-invocation CPL0 reservation/map/unmap contract was found. The CPL3 task API does not define ownership, supervisor access, or teardown for this synchronous kernel stack. | Required, with a new kernel guarded-stack ownership API; do not reuse the CPL3 contract as-is. |
| Software stack budget | Parser/compiler nesting caps are 128; VM routine and DO limits are 64; INTERPRET is 16. Static frames are reported. | The current recursive graph has not been correlated into a complete path budget, and dynamic kernel/provider frames and exception entry are unresolved. Entry-only checks cannot catch a single large frame without compiler probes. | Use checks at interpreter and callback boundaries as defense in depth, not as the sole protection. |
| Safe exception entry | Normal IRQs already use IST1 and the 16 KiB exception stack. | CPU exception gates use IST0. The page-fault handler prints and halts, but only after entry code has used the interrupted stack. The double-fault handler halts and has no dedicated IST assignment. | Required. #PF and #DF need independent valid emergency entry stacks and terminal handling. Audit other same-CPL exceptional entries that can arrive while REXX owns RSP. |

## Implementation contract for the next phase

1. Add a generic guarded supervisor-stack reservation API with explicit page ownership, supervisor mapping permissions, guard placement, alignment, and rollback-safe allocation. The REXX helper owns the reservation for one admitted invocation and releases every mapped frame after normal return. Allocation failure remains a fail-closed invocation error.
2. Place the low guard immediately below the usable stack. Verify all stack-growing code touches every intervening page. Enable a supported compiler stack-probe mode and inspect generated code for the selected GCC/MinGW kernel profile; add explicit remaining-capacity checks at interpreter recursion and callback boundaries where compiler behavior alone is insufficient.
3. Configure IDT/TSS entry so a guard-triggered #PF is delivered on a dedicated emergency IST stack before any push to the REXX stack. Give #DF its own emergency IST stack. Define policy for NMI, machine-check, and other same-CPL exceptions that could arrive at arbitrary REXX stack depth; either deliver them on a safe stack or prove a bounded interrupted-stack reserve.
4. Keep emergency fault handling independent of REXX cleanup. A guard violation is terminal for the kernel invocation and must not unwind on the exhausted stack. Preserve the normalized 176-byte software exception-frame contract, nested-exception rules, CPL3 task recovery, Native ELF recovery, and ordinary IRQ IST1 behavior. #DF uses a safe terminal halt path if #PF entry itself cannot complete.
5. Before enabling the shell, derive an explicit cumulative per-phase budget and reserve that includes interpreter recursion, the largest static frame, VFS/allocator/console targets, the Microsoft x64 switch shadow space and return address, asynchronous entry allowance, and an emergency reserve. Do not infer this from the nominal 1 MiB size or hosted high-water observations.
6. Add hosted tests for reservation rollback and bounds, probe behavior, callback-budget rejection, and no double release. Add kernel contract tests for IDT IST selection, TSS stack ownership, guard mapping permissions, fault-frame delivery, terminal failure behavior, and preservation of CPL3 and Native ELF contracts. Native page-fault acceptance is required before the shell gate changes.

## Files for the future kernel-side change

Expected touch points are `kernel/shell/rexx_private_stack.cpp`, `kernel/shell/rexx_private_stack.h`, and `kernel/arch/amd64/rexx_private_stack.asm`; a new guarded kernel-stack owner/map API built around `kernel/core/physical_frame_owner.cpp` and `kernel/core/include/kernel/physical_frame_owner.h`; mapping integration with `kernel/core/task_address_space.cpp` and `kernel/core/include/kernel/task_address_space.h` or a new supervisor mapping module; `kernel/core/interrupts.cpp` and its AMD64 exception stubs for TSS IST/IDT entry; `kernel/arch/amd64/syscall.cpp` for #PF/#DF dispatch; and `kernel/arch/amd64/Makefile.arch` plus `kernel/Makefile` for supported probing flags. Add focused tests beside the current private-stack hosted tests and architecture contract tests.

RECOVERY6 changes none of the paging, TSS, IDT, exception-dispatch, scheduler, or CPL3/Native ELF implementation. The existing hosted guard-page test validates the assembly switch boundary only; it is not evidence of a kernel guard mapping.
