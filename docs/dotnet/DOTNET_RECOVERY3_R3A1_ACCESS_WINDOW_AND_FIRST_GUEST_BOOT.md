# DOTNET_RECOVERY3-R3A1 — Physical-Access Window Relocation and First Guest Boot

December 5, 2026 (Pacific). Build and guest directories carry stamps from `20261205T180000Z` to `20261205T200000Z`.

## Outcome

**Outcome B: partial. The window fix and the GDT fix are complete and guest-booted; the exception-entry port does not yet boot, because of a pre-existing kernel stack overflow that this work found and did not fix.**

- **Physical-access window (B).** Moved out of `g_regions` into a dedicated page-aligned BSS block. The hosted suite passes (2,831 checks), and the production and `TASK_ADDRESS_SPACE_PORT=1` kernels boot in QAC-owned guests.
- **R1 GDT post-load validation (C).** Every production build since R1 halted at `[PRIV] foundation=FAILED reason=kernel-data`, because loading a segment sets the descriptor's Accessed bit. After the narrow fix, the first guest evidence for R1, R2 and R3A exists:
  - `[PRIV] foundation=valid … tr=0x0028`;
  - with the R33 managed image: Notes surface created, `[KERNEL] Entering main loop`, 45 s stable.
- **`TASK_ADDRESS_SPACE_PORT=1`.** Boots to the main loop and prints `[TASK-MEMORY] port=ready … kernel-root=unchanged cr3-loaded=no cpl3=disabled user-execution=none`.
- **`EXCEPTION_ENTRY_PORT=1`.** Installs its entry (`[EXC] exception-entry-port=installed`), then fail-stops during managed startup with `[CPU-FATAL] irq=0x00 reason=irq-stack-canary`.
  - A gdbstub write watchpoint traced this to a **boot-stack overflow**. `gxos::runtime::virtual_memory::commit()` zero-initialises a 32 KiB local array (`newly[kMaxRegionPages]`, `kMaxRegionPages = 32768` for the production NativeAOT profile since `53053bc9`, 2026-07-25) on the 16 KiB boot stack (`boot.asm`, `resb 16384`).
  - RSP reached 0x517B138, about 52 KiB below `boot_stack_bottom`.
- **The same overflow happens in the production and port kernels.** There it silently overwrites the BSS linked below the boot stack: the virtio-rng queue, graphics state, the syscall/IRQ handler tables and the UHCI buffers. Their guest passes do **not** show an uncorrupted kernel. The exception-entry port is simply the first profile that detects it.
- **The R3A NativeAOT production image (`8E857254…`) fails to launch Notes on these kernels.** It fail-fasts with reason 6 (`RhpNewArray`: the stock allocator returned null) inside `GuideXosNotesReturnSessionC155Tests`. The same kernel runs the R33 managed image correctly, so the managed image is the variable. That profile reports a 64 KiB `NATIVEAOT-HEAP`, which is the likeliest cause. The stack overflow above is not ruled out as a contributor.

Nothing here is hardware-enforced user/kernel protection. No guest ran user code, loaded a task CR3 or entered CPL3.

## A. Starting state

| Item | Value |
| --- | --- |
| Repository / branch | `E:\dev\guideXOSServer_DOTNET_SUPPORT`, `dotnet-recovery2` |
| HEAD at start | `e085164ed4270e64509d9b84d246db83de52730a` (R3A closeout) |
| Synchronization | The owner pushed R3A; HTTPS `git ls-remote` showed `refs/heads/dotnet-recovery2 = e085164e` before any work began |
| Authorization | The owner approved both follow-ups proposed at the end of R3A: move the physical-access window out of `g_regions`, then boot the production and `TASK_ADDRESS_SPACE_PORT=1` kernels once each in a QAC-owned guest |

No reset, clean, rebase, merge, stash, checkout or force-push was used, and no other branch was written.

## B. The physical-access window fix

### Problem (pre-existing since the kernel image outgrew 0x07F00000)

`address_space.cpp` reaches physical frames by rewriting the leaf PTEs of an 8-page kernel virtual window, and it **never restores them**. The window was the fixed range 0x07F00000–0x07F08000, chosen when the kernel image ended below it. The production image now spans 0x00100000–0x0B188C70, and that range lies inside the runtime VM's region table:

- `gxos::runtime::virtual_memory::g_regions` is 128 regions × 0xC0038 bytes (0x05185B20–0x0B187720 in the R2/R3A image).
- 0x07F00000 falls inside region 60's page records.

After the first frame access, those 8 pages of `g_regions` permanently alias whatever frame was last mapped: page tables, zeroed frames or VM pages. Any use of region 60 would then read or corrupt unrelated memory. It stayed latent because the runtime rarely has 61 live regions.

### Fix

- `kernel/core/address_space.cpp`: the window is now `alignas(4096) unsigned char g_physicalAccessWindowPages[8 * 4096]`, a dedicated BSS block of the image.
  - Nothing else is linked on its pages.
  - The bootloader maps the whole image with 4 KiB PTEs (`paging.cpp` `MapRange` refuses large pages), so every slot has a leaf PTE.
  - The block's own LoaderData frames are simply never referenced again.
  - The slot bound uses the named constant.
  - The fixed address is gone.
- `kernel/core/include/kernel/address_space.h`: `physicalAccessWindowBase()` and `physicalAccessWindowBytes()`, so other code can avoid the window.
- R3A adapter:
  - `dotnet_task_memory_platform.cpp` now validates the arena against the live window rather than a constant.
  - The 0x07F00000 constants were removed from `dotnet_task_memory.h`.
  - The two R3A tests use their own simulated window.

Linked result:

| Kernel | Window | `g_regions` | Other symbols inside the window |
| --- | --- | --- | --- |
| Production (`20261205T180000Z`) | 0x002E9000–0x002F1000 | from 0x0518DB20 | none; the next symbol is at exactly 0x002F1000 |
| Port (`20261205T180000Z`) | 0x002F1000–0x002F9000 | from 0x053A0B20 | none; arena at 0x0288D000 |

## C. The GDT post-load validation fix (found by the first guest boot)

The first production boot (§E, attempt 2) reached `[KERNEL] Desktop drawn` and then halted:

```
[PRIV] foundation=FAILED reason=kernel-data action=halt
```

**Cause.** R1's `validate_gdt()` (`amd64_privilege_foundation.h`, a .NET-only header added in `bf1a36c9`) compares every code and data descriptor exactly, both before loading and again after `lgdt`, the far return, the DS/ES/FS/GS/SS reloads and `ltr`. Loading a segment register makes the CPU set the descriptor's **Accessed** bit in memory, so the post-load check saw 0x93 instead of 0x92 and fail-stopped.

R1's hosted test modeled only the TSS busy bit, not the Accessed bit. **Every production build since R1, including R2 and R3A, halts here.** R1, R2 and R3A were explicitly not guest-qualified, and this boot is the first guest evidence for any of them.

**Fix (narrow).** After loading, a code or data descriptor may equal the expected value or the expected value plus only the Accessed bit (bit 40). Before loading, the compare stays exact. Every other bit is still compared exactly after loading.

R1's test gains 39 checks:

- the post-load accept with kernel code and data at 0x9B/0x93;
- the user descriptors with the Accessed bit;
- pre-load rejection of a preset Accessed bit;
- six post-load mutations that combine the Accessed bit with a real change (DPL, writable, present, L, conforming, base), all still rejected.

The new cases fail against the old header (9 failures).

## D. Hosted qualification

All suites were run against the `20261205T190000Z` builds (§F) with absolute paths.

| Suite | Result |
| --- | --- |
| `scripts/test-dotnet-task-memory.ps1` with `-BaselineObjDir` = R2 production objects and `-ExpectedChangedObjects core/address_space.o,core/interrupts.o` | `DOTNET_TASK_MEMORY_HOSTED=PASS total_checks=2831`: adapter 352, ledger 2,326, window 15, script 138, all 16 mutants killed, S22R27 shared regression PASS |
| `scripts/test-amd64-privilege-foundation.ps1` (R1) | `AMD64_PRIVILEGE_FOUNDATION_HOSTED=PASS total_checks=466` (logic 388, script 78) |
| `scripts/test-amd64-exception-entry.ps1` (R2), with the rebuilt `EXCEPTION_ENTRY_PORT=1` kernel | `AMD64_EXCEPTION_ENTRY_HOSTED=PASS total_checks=4412` (harness 4,212, script 200, CPU7C2 equivalence 114,304 and Main 32 with 0 failures, all mutants killed) |

Production objects compared with the R2 production build: only `core/address_space.o` (the window) and `core/interrupts.o` differ. `interrupts.o` includes `amd64_privilege_foundation.h`. Every other object is byte-identical, apart from the NASM COFF TimeDateStamp.

The first attempt at the task-memory suite reported 3 script failures. All three came from passing relative object directories, which the script resolves against another directory. The suite itself was unchanged when it was re-run with absolute paths.

## E. Guest boots

All boots used `scripts/dotnet/run-recovery3-qac-guest.py` with the same settings:

- QAC acceptance lane, verified idle beforehand;
- TCG, `pc`, 1 vCPU, 1 GiB, edk2 firmware `33090CC0…`, vvfat ESP;
- QEMU started paused, with QMP admission (ESP present in `query-block`, exactly one QAC-managed session) before `cont`;
- requires `[KERNEL] Entering main loop (waiting for input)...` and 45 s of stability;
- refuses on `[PageFault]`, `[GPF]`, `[CPU-FATAL]`, `[PRIV]`/`[CPL3]`/`[EXC]` failures, or a CPU reset after `[KERNEL]` first appears;
- on failure, captures registers, the stack and optional memory ranges.

Directories are under `out/dotnet/c188-external-app-identity/` (not committed).

| # | Directory | Kernel / ramdisk | Result |
| --- | --- | --- | --- |
| 1 | `recovery3-r3a1-guest-production-20261205T180000Z` (`output-attempt1-admission-check`) | `762EE590` / R3A staged | Not resumed: the runner did not find the ESP in `query-block` (path compared with doubled escaping). Runner fixed |
| 2 | same, `output` | `762EE590` / R3A staged | FAIL, two causes. A false "CPU reset" (QEMU's two power-on resets; the runner now takes a baseline when `[KERNEL]` first appears). The real halt was `[PRIV] foundation=FAILED reason=kernel-data` after `[KERNEL] Desktop drawn`, which led to §C |
| 3 | `…production-20261205T190000Z` | `DECBDC02` / R3A staged (`8B4CB7A0`) | FAIL. `[PRIV] foundation=valid`; IDT, PIC, storage and VFS up; Notes launch reached `C150-APP-INSTANCE id=4`, then no output until the 420 s deadline |
| 4 | `…production-20261205T191500Z` | same | FAIL, same. Registers: RIP 0x10010C277 in all samples = the managed image's `guideXosFailFast` (`mov ecx,7; int 0x29; jmp $`) |
| 5 | `…production-20261205T192500Z` | same | FAIL, same. Stack: returned from `RhpNewArray`'s path where the stock allocator returned null (reason 6), called from `Encoding.GetString` in `GuideXosNotesReturnSessionC155Tests.RunCaptureCases` |
| 6 | `…control-r33ramdisk-20261205T193500Z` | `DECBDC02` / R33 candidate ramdisk `055B9FDC` | **PASS**. `[PRIV] foundation=valid`; Notes context, `NOTES.TXT` read, `C150-SURFACE`/`C111-SURFACE` create; main loop; 45 s stable; 2 power-on resets only |
| 7 | `…port-20261205T190000Z` | `859FC27B` / `055B9FDC` | **PASS**. `[TASK-MEMORY] port=ready arena-virtual=0x288D000 arena-physical=0x33055000 frames=0x200 tables-checked=0x600 fixture-cycles=4 kernel-root=unchanged cr3-loaded=no cpl3=disabled user-execution=none`; Notes surface; main loop; 45 s stable |
| 8 | `…excport-20261205T190000Z` | `A7211731` / `055B9FDC` | FAIL. `[PRIV] … ist1=irq ist2=nmi ist3=double-fault ist4=machine-check`, `[EXC] exception-entry-port=installed vectors=32 … cpl3-entry=disabled`; during managed startup: `[CPU-FATAL] irq=0x00 reason=irq-stack-canary rsp=0x5198E60 stack=unpublished policy=halt` |
| 9 | `…excport-20261205T194500Z` | same | FAIL, same. Memory dump: 0x5183000–0x5188000 all zero, including `s_published`, `s_layout`, `s_irq_handlers` and `s_handlers`, which had been set |
| 10 | `…excport-watch-20261205T200000Z` | same | FAIL, same, with a gdbstub write watchpoint on `s_published` (0x5183024). It hit in `memset` (0x109B53), filling 0x517B1A0–0x51831A0 (32 KiB), called from `gxos::runtime::virtual_memory::commit` (return 0x229FCA), with RSP 0x517B138 |

One launch of attempt 10 was refused before it started: another project's QAC-managed guest (CPU Improvements CPU7D1) held the lane. That session was not touched; the boot ran once QAC reported the lane idle.

Boot 6 is the production qualification for this kernel. Boot 3's ramdisk differs from it only in `/APPS/GXOSAPP.ELF`.

The serial logs show a pre-existing `[VFS] ERROR: No mount point` / `File not found` for desktop settings files in every boot, including the R33 evidence. The failure markers do not include it.

## F. Build identities

Shared feature set: the 49 production `GXOS_NATIVEAOT_*` features, `ARCH=amd64`, built with `mingw32-make` and `sh.exe` removed from PATH.

| Artifact | SHA-256 |
| --- | --- |
| Production kernel `recovery3-r3a1-kernel-20261205T190000Z/bin/kernel.elf` | `DECBDC0272BBED55EA5D57DEA759ACEC0E962D7C716A93AEADDA77A5B7B5BB79` |
| `TASK_ADDRESS_SPACE_PORT=1` kernel `recovery3-r3a1-port-20261205T190000Z` | `859FC27BDAC0FB8C83F976279F7D2F778DD1D0A01AC5019DD910BBF55CD50E99` |
| `EXCEPTION_ENTRY_PORT=1` kernel `recovery3-r3a1-excport-20261205T190000Z` | `A7211731B6E31D4B5CADC5C918D07886C7C2317B504F9B490147FB4B9D9A12B6` |
| Production kernel before the GDT fix `recovery3-r3a1-kernel-20261205T180000Z` | `762EE590F75C55FF098A3BF1075F581B91DB1DD39BEED2C9E9D73CD82F7F6C82` |
| `BOOTX64.EFI` (R33 candidate; bootloader source unchanged since 2026-09-09) | `D72A35DA882892BA97356A1C006562ABA2908D9DD909152B96DCBB655D6C2D9B` |
| R33 candidate ramdisk (`c188r33-settings-handoff/candidate-20261117T050157105Z-…/esp/ramdisk.img`) | `055B9FDCFEAB8C65D8292F2008F11D6CC39B9134CC3C57B11AC9F30320701374` |
| R33 ramdisk with `/APPS/GXOSAPP.ELF` replaced, via `stage-c188-ramdisk.ps1`, by the R3A NativeAOT production image `8E8572543DA6991164ACC9394B554DFDADF3CA3F29CA4CC1C60EC517BEC11558` (185 other files preserved) | `8B4CB7A05CEB3CEC394E07943E109E472FE99050E1404881B8A76B91B7902206` |
| edk2 `edk2-x86_64-code.fd` | `33090CC07675BAA5190D9F1E84BF5176B33BCBFA9BACAC522961150CDB6DBB2A` |

Window placement: production 0x002E9000, port 0x002F1000, exception port 0x002EE000. In each image no other symbol starts inside the window, and the window lies below `g_regions`.

## G. Residual risks

1. **Boot-stack overflow (pre-existing, not fixed here; blocks the exception-entry port).**
   - `runtime/memory/guidexos_virtual_memory_region_baremetal.cpp` declares `std::uint8_t newly[kMaxRegionPages] = {}` in `commit()` and `changed[kMaxRegionPages]` on the decommit path: 32 KiB each in the NativeAOT production profile. They run on the 16 KiB boot stack.
   - In every NativeAOT production kernel since `53053bc9` this silently overwrites the BSS below `boot_stack_bottom`. In the production image that is about 0x5170000–0x5187000: the virtio-rng request/queue storage, `amd64::graphics` state, `amd64::syscall` `s_irq_handlers`/`s_handlers`, and the UHCI QH/TD/frame list.
   - The earlier guest-proven candidates (R33/R35) were presumably exposed in the same way, depending on what was linked there.
   - Fix options, either of which needs owner approval since it changes production kernel behavior:
     - move the per-page scratch arrays off the stack (bit-packed or static, under the existing VM lock);
     - give the kernel a larger boot stack with a guard page.
2. **R3A NativeAOT production image.** It does not complete the Notes launch on these kernels (reason-6 allocation failure, 64 KiB heap profile). Rebuilding the managed image with the profile used by the R33 candidate, or diagnosing its heap, is separate work.
3. **Guest coverage is a single TCG boot per profile.**
   - Input, NIC traffic and app interaction were not exercised.
   - `TASK_ADDRESS_SPACE_PORT=1` builds the fixture tables but never loads them.
   - Nothing is hardware-enforced protection.
4. **The window's pages are never restored.** By design the window's PTEs are rewritten and never restored. Its 8 slots now belong to that one BSS block, so nothing else aliases them, but the block's original LoaderData frames go unused (32 KiB).

## H. Git closeout

- Implementation commit: `286f458122fb9e39152e4f4716f69640443531f9` on `dotnet-recovery2`, parent `e085164ed4270e64509d9b84d246db83de52730a`.
- Push: SSH from Claude's terminal hangs, as in R3A, so both commits were left local for the owner to push. The owner then verifies with HTTPS `git ls-remote origin refs/heads/dotnet-recovery2`.
- No `out/` artifacts, kernels, images or secrets were committed.
- No reset, clean, rebase, merge, stash, checkout or force-push was used.
- The `v1.1_DOTNET_SUPPORT`, Main Integration and CPU Improvements branches were not touched.
