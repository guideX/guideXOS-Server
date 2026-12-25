# RECOVERY10 Mainline compatibility decisions

## Compared refs

The live Mainline ref was fetched from GitHub and rechecked at
`798ba6aa64aa510e293937c2088c6495864942e4`. RECOVERY9R3 was
`1392c7b5c2837d76f04f0bd708811e5d37729a42`. Their recalculated merge base is
`7df44761eeaf7bbc93662b21a82fb651e63bcf12`; the complete divergence is 32
RECOVERY9R3 commits and 42 Mainline commits. The candidate merge commit is
`6e261a791cefc3f25515dded7052ae275c9a1e16`, with Mainline as its second
parent. No change was made to the Mainline worktree or branch.

## Ownership and ABI matrix

| Area | Mainline contract reviewed | RECOVERY10 decision | Status |
| --- | --- | --- | --- |
| Task-owned RSP0 | S22R34 derives the kernel entry stack from the current protected task identity/generation and publishes its supervisor stack in the TSS. | Keep Mainline task ownership and TSS.RSP0 path. The synchronous shell REXX private stack remains a separate CPL0 mapping; it does not replace task RSP0. | Forward-ported; hosted contracts pass |
| Exception and IRQ entry | Mainline keeps normalized exception frames, task identity, CR3 restoration and timer dispatch in the shared handlers. | Preserve Mainline handlers. RECOVERY9 native diagnostic includes and REXX guarded exception logic remain behind their existing REXX diagnostic macros. | Forward-ported; native candidate not guest-qualified |
| INT 0x80 / 0x81 | S22R36 retains the CPL3 resource service on 0x80. S22R34's 0x81 is a diagnostic entry probe with IST0. | Preserve Mainline gates, DPL and service ABI. REXX does not install or repurpose either vector. | Forward-ported; hosted syscall and stack contracts pass |
| Protected-task lifecycle | S22R31-S22R36 own task completion/fault state, cancellation, stable continuations, cleanup, resource handles and per-task processor state. | Retain Mainline state transitions and resource ownership. REXX CLI execution is not wired as a protected task and cannot alter their ownership. | Forward-ported; lifecycle regressions pass |
| Scheduling and cancellation | S22R30-S22R33 provide timer eligibility, runnable scheduling, noncooperative cancellation and off-dispatch reaping. | Keep Mainline scheduling/cancellation behavior and its default-off diagnostic switches. REXX remains a synchronous shell command behind RC 127. | Forward-ported; hosted contracts pass |
| Xstate and FS/GS | S22R34 owns per-task XSAVE/FXSAVE and FS/GS restoration at kernel entry/exit. | Preserve the Mainline state save/restore sequence. The REXX guarded-stack flags restore is conditional on its existing integration macro and does not replace the S22R34 restore hook. | Forward-ported; extended-state contract passes |
| Package build script | Mainline and RECOVERY9R3 each added required setup behavior. | Keep RECOVERY9R3's `Add-Type -ErrorAction Stop` and source staging directory creation. | Conflict resolved |

## Conflict decisions

Only three paths conflicted. In `kernel/core/interrupts.cpp`, the three
RECOVERY9 and Mainline diagnostic include groups remain independently guarded
by their owning macros. In `kernel/arch/amd64/protected_task.asm`, the Mainline
S22R34 processor-state restore and S22R33 continuation register restore stay
in place; the RECOVERY7 saved-RFLAGS restore is limited to the guarded REXX
path. In `scripts/build-pacman-package.ps1`, both RECOVERY9R3 setup lines were
retained. The resolved files passed the S22R33 continuation, S22R36 INT 0x80,
exception, scheduler, termination, resource syscall and extended-state
contract regressions.

## Compatibility limit

This is a forward-port candidate with Mainline ancestry, not a Mainline merge.
The shared native exception and protected-task assembly paths changed, so
RECOVERY9R3's native guest evidence remains historical evidence for its
declared profile and has not been re-qualified on RECOVERY10. No fresh
exclusive QAC admission was available in this environment. RECOVERY9R3's
unqualified boundaries remain unqualified.
