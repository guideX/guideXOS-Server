# DOTNET_RECOVERY3-R3A2: Boot-Stack Overflow Fix

December 8–9, 2026. Build and guest directories carry the stamps `20261208T010000Z` (stack audit), `20261208T020000Z` (kernels) and `20261208T030000Z` (guests).

## Outcome

**Outcome A: the boot-stack overflow found in R3A1 is fixed, and all three kernel profiles boot cleanly in QAC-owned guests.** That includes `EXCEPTION_ENTRY_PORT=1`, which fail-stopped in R3A1.

| Profile | Guest result |
| --- | --- |
| Production | PASS: `[PRIV] foundation=valid`, Notes surface created, `[BOOT-STACK] result=PASS`, main loop, 45 s stable |
| `TASK_ADDRESS_SPACE_PORT=1` | PASS: the same, plus `[TASK-MEMORY] port=ready … kernel-root=unchanged cr3-loaded=no cpl3=disabled user-execution=none` |
| `EXCEPTION_ENTRY_PORT=1` | PASS: `[EXC] exception-entry-port=installed vectors=32 … cpl3-entry=disabled`, Notes surface, `[BOOT-STACK] result=PASS`, main loop, 45 s stable, no `[CPU-FATAL]` |

Measured peak boot-stack depth at main-loop entry was 0x33F0 (13,296 bytes) in all three, leaving 0xFCC10 of the 1 MiB stack.

Nothing here is hardware-enforced user/kernel protection. No guest ran user code, loaded a task CR3 or entered CPL3.

## A. Starting state

| Item | Value |
| --- | --- |
| Branch / HEAD | `dotnet-recovery2` at `3debcceca589c43b73eb32ba6967d19d27cd1afd` (R3A1 closeout) |
| Synchronization | The owner pushed R3A1. HTTPS `git ls-remote` showed `refs/heads/dotnet-recovery2 = 3debccec` before this commit |
| Authorization | The owner approved fixing the boot-stack overflow ("Yes, fix it here") |

## B. Cause (from R3A1 §E, attempt 10)

`gxos::runtime::virtual_memory::commit()` (`runtime/memory/guidexos_virtual_memory_region_baremetal.cpp`) declared two per-call scratch arrays, `newly[kMaxRegionPages]` and `changed[kMaxRegionPages]`, and `protect()` declared one.

- With `kMaxRegionPages = 32768` (NativeAOT production profile, since `53053bc9`), the compiler reports frames of **65,600 bytes** for `commit()` and **32,816 bytes** for `protect()`.
- Every `kernel_main` path, including the NativeAOT launch, runs on the boot stack in `boot.asm`, which was **16 KiB**.
- The boot loader maps the whole image present and writable, so the overflow faulted nowhere. It silently overwrote the BSS linked below the stack:
  - virtio-rng queue storage;
  - `amd64::graphics` state;
  - the `amd64::syscall` IRQ and handler tables;
  - the UHCI buffers;
  - in the exception-port image, the interrupt-stack `s_published`/`s_layout`.

## C. Fix

1. **VM backend (`guidexos_virtual_memory_region_baremetal.cpp`).**
   - The per-page marks are now two bools in `PageRecord` (`pendingNew`, `pendingProtection`). They occupy padding after `committed`, and `static_assert(sizeof(PageRecord) == 3 * sizeof(std::uint64_t))` pins that, so `g_regions` keeps its size.
   - `commit()` and `protect()` clear the marks for their range on entry and on every return path. `rollbackNewPages()` acts only on `pendingNew` pages and clears the range.
   - Behavior is otherwise unchanged.
   - Both functions now fit in a 1,024-byte frame (`-Wframe-larger-than=1024 -Werror`).
2. **Boot stack (`kernel/arch/amd64/boot.asm`).**
   - The stack is now 1 MiB (`BOOT_STACK_BYTES`).
   - A kernel-wide `-fstack-usage` audit found other pre-existing large static frames. The Navigator smoke and probe functions in `kernel_apps.cpp` reach 268,464 bytes, and 29 frames exceed 4 KiB (listed in the audit output). Removing the VM arrays alone would not make 16 KiB safe for those paths. They were not reached in these boots (13 KiB peak), but nothing guaranteed it.
   - Before calling `kernel_main`, `boot.asm` paints the whole stack with `BOOT_STACK_PAINT` (`rep stosq`) and preserves `kernel_main`'s RCX/RDX arguments in R12/R13.
3. **Depth report.**
   - New `kernel/arch/amd64/include/arch/boot_stack.h` is freestanding and shared with the hosted test. It finds the lowest overwritten qword.
   - `main.cpp` prints `[BOOT-STACK] result=PASS|FAIL size=… peak-used=… headroom=… exhausted=…` just before the main-loop marker. This is gated on `__x86_64__`.
   - `result=FAIL` means less than 256 KiB of headroom remains, or the bottom qword was overwritten.
   - `run-recovery3-qac-guest.py` treats `[BOOT-STACK] result=FAIL` as a failure marker.

## D. Hosted qualification

| Suite | Result |
| --- | --- |
| New `scripts/test-dotnet-vm-commit-stack.ps1`, with `-StackUsageObjDir` = the audit build | `DOTNET_VM_COMMIT_STACK_HOSTED=PASS total_checks=84`. Details below |
| `scripts/test-dotnet-task-memory.ps1`, against R2 objects; expected changes `arch/boot.o`, `core/address_space.o`, `core/interrupts.o`, `core/main.o`, `runtime/memory/guidexos_virtual_memory_region_baremetal.o` | `DOTNET_TASK_MEMORY_HOSTED=PASS total_checks=2834` |
| `scripts/test-amd64-exception-entry.ps1` (R2), with the R3A2 exception-port kernel | `AMD64_EXCEPTION_ENTRY_HOSTED=PASS total_checks=4412` |
| `scripts/test-amd64-privilege-foundation.ps1` (R1) | `AMD64_PRIVILEGE_FOUNDATION_HOSTED=PASS total_checks=466` |

What the new suite checks:

- **Frame bound.** The backend compiles in both profiles under the 1,024-byte frame limit. The pre-R3A2 revision fails it (65,600 B and 32,816 B).
- **Rollback test (43 checks).** `tests/dotnet_vm_commit_rollback_test.cpp` drives the real backend in the production profile against a fake frame pool and page table. It covers plain and overlapping commits; frame-exhaustion, map-failure and protection-failure rollbacks; retries; and `protect()` failure and success. `query()` cross-checks metadata against the page table at every step.
- **Mutants.** All 4 are killed.
- **Boot-stack test (13 checks).** `tests/amd64_boot_stack_test.cpp`; `boot.asm` and the header agree on size and paint; the paint happens before RSP is loaded; the arguments are preserved.
- **Size margin.** The 1 MiB stack is at least 3× the largest audited frame.

How the existing suites were adjusted:

- **R1, R2 and R3A.** They pinned all of `runtime/`. They now require that `runtime/` changed only in the one backend file.
- **R3A `main.cpp` confinement check.** It now also allows the `__x86_64__` boot-stack report lines.

## E. Guest boots

All three used the same media and settings:

- R33 candidate ramdisk `055B9FDC…`, `BOOTX64.EFI` `D72A35DA…`, edk2 `33090CC0…`;
- TCG, 1 vCPU, 1 GiB;
- QEMU paused, with QMP/QAC admission before `cont`;
- required markers in order, the main loop, then 45 s of stability.

Each run was preceded by a wait for QAC to report the lane idle (no QEMU, no sessions).

| Directory (`out/dotnet/c188-external-app-identity/`, not committed) | Kernel | Result |
| --- | --- | --- |
| `recovery3-r3a2-guest-kernel-20261208T030000Z` | `1252F46B` | PASS |
| `recovery3-r3a2-guest-port-20261208T030000Z` | `6D99879F` | PASS. `arena-physical=0x32F59000 frames=0x200 tables-checked=0x600 fixture-cycles=4` |
| `recovery3-r3a2-guest-excport-20261208T030000Z` | `D290C28F` | PASS |

## F. Build identities

Shared feature set: the 49 production `GXOS_NATIVEAOT_*` features, `ARCH=amd64`.

| Artifact | SHA-256 |
| --- | --- |
| Production `recovery3-r3a2-kernel-20261208T020000Z/bin/kernel.elf` | `1252F46BD2DE7D4B4CF8C4A45B1CD69984E4DF3B6E461E49261D6BD3A0DC96A7` |
| `TASK_ADDRESS_SPACE_PORT=1` `recovery3-r3a2-port-20261208T020000Z` | `6D99879F211BE1A7900C9F5567FA533569D75D0853FFAF6FC25DC98AC5F3E552` |
| `EXCEPTION_ENTRY_PORT=1` `recovery3-r3a2-excport-20261208T020000Z` | `D290C28F4B8B03B3F262C27620FF4C378A2B3519934244941C465357EB43E811` |
| Stack audit build (production + `-fstack-usage`, before the `boot.asm` change) | `recovery3-r3a2-stackaudit-20261208T010000Z` |

## G. Residual risks

1. **No guard page.** An overflow of the 1 MiB stack would still corrupt silently. The paint only detects it afterwards, at main-loop entry, and the reading can under-report by qwords that happen to equal the paint. A real guard needs the kernel to unmap a page below `boot_stack_bottom`.
2. **Large frames remain.**
   - The 29 frames over 4 KiB (up to 268 KiB in the Navigator smoke and probe paths) are unchanged. 1 MiB covers each one about 3.9× over, but not arbitrary nesting.
   - Other kernel threads have their own stacks, and this work did not audit them against these frames.
3. **The fix is newer than the R33/R35 evidence.** The earlier guest-proven candidates ran with the overflow. Their evidence was gathered on kernels whose BSS below the stack was being overwritten.
4. **The R3A NativeAOT image (`8E857254…`) is unchanged.** It still fails its Notes launch (reason-6 allocation, 64 KiB heap profile; R3A1 §G.2). These boots used the R33 managed image. Whether the overflow contributed to that failure has not been re-tested.
5. **Coverage is one TCG boot per profile.** Input, NIC traffic and app interaction were not exercised.

## H. Git closeout

- The implementation commit follows R3A1's `3debccec` on `dotnet-recovery2`.
- Push is left to the owner: SSH from Claude's terminal hangs.
- No `out/` artifacts, kernels, images or secrets were committed.
- No reset, clean, rebase, merge, stash, checkout or force-push was used.
- `v1.1_DOTNET_SUPPORT`, Main Integration and CPU Improvements were not touched.
