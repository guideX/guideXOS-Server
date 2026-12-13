# RECOVERY7 kernel compatibility boundary

**Implementation commits:** `03a62b16832c297d719b08a335c3c2142ed8fc6b`, `d00c2131720d9b4d1a37194db513191e7f85dc32`, `9d77eaa76b015fa2a9baacf307674f1881999f80`, `e0891c98ee7b5eef056398d1d72571d2b3358dd7`.

## Source and ownership

- The published `integration/rexx-recovery6` ref is `7874b4a025cca2bcb144ba7608243fb382045444`, tree `d6f990e2773ba15d93c7488d64746bd77bb4579e`.
- The local recovery6 branch was at `76bfe4784b87371cd91361a6baa3b4d71716b09c`, with the same tree but a different history. It is preserved. `integration/rexx-recovery7` was created at the published SHA.
- Mainline is at `36b396fcc834a5dd976439c19a4c1f2e9d360776`, matching the published `main` ref. Its worktree was clean at inspection.
- The original interpreter checkout is on `REXX_SUPPORT` and contains 8,243 untracked paths, including retained build/evidence outputs. They remain untouched.

## Paging and frame ownership

The selected baseline's `physical_frame_owner` is the authoritative 4 KiB frame owner. It uses a firmware-reserved, fixed-capacity arena, explicit `FrameKind` records, and single-core IRQ exclusion; it does not claim SMP synchronization. Its public allocator accepts task frame kinds and task IDs. `amd64_memory_foundation` supplies physical identity mapping, current CR3, NX enablement, `invlpg`, and IRQ exclusion.

`TaskAddressSpace` is not a supervisor-stack allocator. It clones the current kernel PML4, reserves PML4 index 255 for one CPL3 window, accepts only task-private code/data/stack frames there, and installs user-accessible leaf mappings. Its guard-page test checks that a user stack page is absent. These ownership and privilege rules do not support the REXX CPL0 stack. RECOVERY7 must extend the existing frame owner and add an explicitly supervisor-only mapping contract; it must not pass the REXX stack through `map_task_frame`.

The baseline has no general kernel virtual-range allocator. Any new stack VA therefore needs an explicit reserved-range contract, collision checks against the active kernel root, supervisor-only intermediate and leaf permissions, and failure-safe page-table/TLB teardown. The frame arena and address-space platform are reusable contracts; a parallel heap/frame allocator is not.

## Exception, TSS, and processor-state boundary

The selected baseline uses the existing GDT and TSS selector layout. TSS IST1 points at the 16 KiB exception-dispatch stack. In the S22R30 diagnostic profile, IST2 points at the 16 KiB timer stack; otherwise the IRQ policy continues to route IRQs through IST1. Exception gates currently have IST0, so the normalized stub pushes its 176-byte software frame on the interrupted stack before switching to IST1. The CPL3 exit gate `0x80` is an IST0 interrupt gate and must keep using the current TSS.RSP0 ownership.

Mainline adds S22R34 task-owned RSP0 selection, a diagnostic `0x81` IST0 probe, and generation-bound task entry-stack checks in `kernel/core/interrupts.cpp` and `protected_task.cpp`. It also has eager, feature-gated x87/SSE/AVX state management while the kernel compiler profile disables SIMD. RECOVERY7 will not import those changes into the older integration source. Any emergency-entry port to Mainline must preserve its per-task RSP0 updates, IST0 `0x80`/`0x81` behavior, FS/GS ordering, xstate save/restore, and scheduler-owned stack lifetime.

An IST switch causes the processor to save the interrupted SS:RSP even for same-CPL entry. Thus the exception-frame offsets remain `vector/error/RIP/CS/RFLAGS/RSP/SS = 120/128/136/144/152/160/168`, but the frame's last two words become valid for CPL0 exceptions only when their gates use IST. The C++ contract must describe this distinction explicitly; Native ELF's CPL3 recovery and its `gxos_native_exception_dispatch` ownership checks must remain unchanged.

## RECOVERY7 integration constraints

1. Keep all new mappings and emergency-stack policy under the opt-in RECOVERY7 integration configuration; the normal `REXX_INTEGRATION=0` profile must retain its existing build behavior.
2. Preserve GDT/TSS selectors, TSS.RSP0 setters/owners, vector `0x80`, IRQ routing, Native ELF recovery, protected-task fault continuation, and the existing nested-exception fatal policy.
3. Give stack-overflow classification a separate bounded terminal path. It must not return through ordinary REXX cleanup or Native ELF application-stack recovery.
4. Never release a guarded mapping until the assembly switch has restored the original kernel RSP and page invalidation has completed.
5. The shared `interrupts.cpp` changes have a documented forward-port boundary because Mainline changed that file for S22R34. Do not resolve that future merge by overwriting either branch's behavior.

## Current compatibility finding

The Mainline features are architecturally separable from the RECOVERY7 mechanism: IST3-IST7 are available in both TSS layouts, and emergency IST stacks do not own or replace TSS.RSP0. The integration implementation can remain isolated if it only extends IST assignment and leaves the `0x80` gate and TSS entry-stack setter code intact. The Mainline port will require a deliberate merge of those narrow IST changes with the newer per-task RSP0 and xstate paths; no Mainline source was modified or imported during this audit.

## RECOVERY7 source review

The guarded stack uses the existing shared PML4[0] kernel branch and the fixed PDPT[508] slot; it does not clone or modify task-private PML4[255] mappings. The added frames use a new `KernelSupervisorStack` frame kind in the existing owner. This uses the baseline's single-core interrupt-exclusion contract and does not claim SMP safety.

The IDT uses IST3 for general exceptions, IST4 for #PF, IST5 for #DF, IST6 for NMI, and IST7 for machine check. TSS.RSP0 and IST1/IST2 initialization are left intact. The `0x80` exit gate is still installed with IST0, and IRQ routing is unchanged. The normalized exception-frame offsets are preserved because an IST switch causes the processor to save SS:RSP; runtime hardware delivery was not tested.

Current build/tests: the opt-in integration profile builds PE and ELF; the default-off dry run contains no REXX source or RECOVERY7 compile flags. Hosted memory, exception-contract, protected-task, CPL3-fault-gate, timer-contract, and Native ELF security-policy tests pass. These checks establish source/build compatibility only, not native TSS/IDT behavior.

## Forward-port constraints

When porting this code to Mainline, merge the narrow exception IST selection into Mainline's current `interrupts.cpp`; do not replace the per-task TSS.RSP0 updates or vector `0x81` IST0 diagnostic. Preserve the existing `0x80` behavior, FS/GS ordering, protected-task ownership checks, and xstate save/restore rules. The guarded window also needs a fresh Mainline collision and shared-PML4 audit. The RECOVERY7 branch has not been merged into Mainline.
