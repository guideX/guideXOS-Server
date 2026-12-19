# CPU Improvements — CPU7D4 Native ELF Stack-Guard Compatibility

- Date: 2026-12-18 (Pacific)
- Branch: `CPU_IMPROVEMENTS`
- Workspace: `D:\dev\guideXOSServer_CPU_IMPROVEMENTS` (canonical).
  - An incident touched the E: recovery checkout `E:\dev\guideXOSServer_CPU_IMPROVEMENTS` during this milestone. It was reverted; see §15. E: is clean at `0db53f2c`.
- Implementation commit: `6e04829b` (CPU7D4: Native ELF stack-guard compatibility gate and fail-closed launch).
- Evidence: `E:\CodexArtifacts\CPU7D4-20261218`.
  - The CPU7D3 evidence (`E:\CodexArtifacts\CPU7D3-20261213`) and CPU7D2 evidence (`E:\CodexArtifacts\CPU7D2-20261211`) were hashed before and after the guests and are unchanged (§14).
- Result: **Outcome B — NATIVE_ELF_STACK_COMPATIBILITY_PARTIAL** (see Outcome).

**Summary of the change:**

- **Problem.** CPU7D3 put a 16 KiB non-present guard below the 128 KiB Native ELF runtime stack. A guard only catches an overflow if the first access below the stack bottom lands inside it. Code that moves RSP down by 16 KiB or more in one step, then touches memory, can step over the guard into whatever lies below. Nothing checked that the shipped apps never do this.
- **Build gate.** CPU7D4 adds a fail-closed compatibility gate.
  - It runs a whole-program dataflow over the executable segments of the final ELF.
  - It proves an upper bound on the untouched stack gap at every instruction, then compares that bound with the kernel's own guard policy.
  - It runs in `build.ps1` for every staged Native ELF in every release profile, and in the PacMan package builder. Both runs are bound to the inspected SHA-256.
- **Launch.** A Native ELF launch now requires a planned, verified, guarded runtime stack. The CPU7D3 "unguarded" fallback is gone.
- **CPU7D3 follow-ups:**
  - A loader rebase pass that made rewritten bytes depend on the load address is fixed.
  - A new kernel diagnostic shows that the caller's IF is preserved through both normal return and fault recovery, for IF=1 (with timer progress) and IF=0.

**Not claimed:**

- **This is a static compatibility check over compiler output, not a verifier.** It relies on four stated assumptions (§4.4).
- **It does not bound total stack depth or recursion.** Ordinary deep recursion is the case the guard catches.
- **Native ELF code still runs in ring 0 and can write anywhere.**
- **The runtime does not check the gate result.** Two release profiles will launch any discovered app package, so the build gate is not a runtime boundary in those profiles (§3).
- **One committed app is incompatible.** DeveloperStudio has single-step descents of up to 86,912 bytes, and there is no source in the repository to rebuild it (§10).

## 1. Starting Git state

- **D: checkout:** branch `CPU_IMPROVEMENTS` at `3cad2d30`, the CPU7D3 report commit (implementation `ba67d175`).
  - The working tree was clean and the branch was level with `origin/CPU_IMPROVEMENTS`.
- **E: checkout:** `0db53f2c`, frozen recovery backup.
  - At the end of the milestone it is again clean at `0db53f2c` (§15).

## 2. Source → package → staging → launch path

| Stage | Where | What happens to the ELF bytes |
|---|---|---|
| Source | PacMan: `GUIDEXOS_PACMAN_SOURCE_ROOT` (external). Other apps: prebuilt `Apps/<App>/bin/amd64/*.elf` committed to the repository. | — |
| Compile/link | `scripts/build-pacman-package.ps1`: clang 22.1.8, `-O0 -mno-red-zone`, Microsoft x64 ABI (`GX_CALL`), linked by ld.lld 22.1.8 | Produces `pacman.elf` |
| **Package gate (new)** | `build-pacman-package.ps1`, straight after linking | `Assert-NativeElfStackCompatibility` on the linked file; `Assert-NativeElfInspectedBytes` after it is copied into the package; the package hash must equal the gate hash; a `stackGate` block in the package evidence |
| Signed-off pin | `build.ps1 Stage-AppModelPackages` | Compares the source ELF against the profile's `ExpectedElfHash` where one exists |
| **Staging gate (new)** | `build.ps1 Stage-AppModelPackages`, before the copy, for **every** staged Native ELF in **every** profile | `Test-NativeElfStackCompatibility`; the gate's SHA-256 must equal the source hash; after the copy, the staged bytes must hash to the inspected value; `stackGate.<id>.*` written to the build identity |
| ISO | `create-release-iso.ps1` → `build.ps1` | Bytes placed in `/Apps/<App>/` unchanged |
| Runtime admission | `native_elf_security_policy.h` | Only `ServerV03PublicPreviewPacManOnly` pins the exact PacMan hash (`eeb544bb…`, 63,640 bytes). `Development` and `ServerV03PacManOnly` admit any discovered package (§3). |
| Load | `native_elf_baremetal.cpp load_image` | Segments are copied and then rebased by `native_elf_rebase.h` (§6). **The bytes that execute are the rebased bytes, not the file bytes.** |
| Launch | `acquire_runtime_stack` → `gxos_native_call_on_stack` | Guarded slot or refusal (§7) |

**Analyzed versus loaded.**

- **The gap.** The gate inspects file bytes. The CPU executes those bytes after the loader's static rebase rewrites movabs immediates, no-base SIB disp32 fields and aligned data words.
- **How CPU7D4 closes it.**
  - The inspector contains an exact model of the loader's pass 1/pass 2 decisions on the original bytes.
  - That model is cross-checked field-for-field against the kernel header's own decisions, compiled into a hosted test. All eight committed and pinned ELFs show 0 differences: 15,435 fields for DeveloperStudio, 185 for the pinned PacMan.
  - Any rewrite window that overlaps more than one instruction, or touches a stack-relevant instruction, fails the gate.
- **A loader defect fixed on the way.** The pre-CPU7D4 loader rescanned bytes it had already rewritten, so which fields it rewrote could depend on the load delta (§6).

**Toolchain versions** (recorded in each gate report and in the build identity):

| Tool | Version |
|---|---|
| clang / ld.lld | 22.1.8 (`ca7933e47d3a`) |
| GNU objdump (gate disassembler) | Binutils for MinGW-W64 2.46.0.20260210 (`C:\mingw64\bin\objdump.exe`) |
| NASM (fixtures) | 2.16.03 |
| g++ (hosted rebase test) | 15.2.0 (MinGW-W64) |
| PowerShell | 7.7.1; the gate also runs under Windows PowerShell 5.1 (pinned PacMan, 0 findings) |

The gate refuses any disassembler whose version line does not start with `GNU objdump`. LLVM objdump uses a different operand syntax; it is rejected with `disassembler-unavailable`, and a fixture covers this.

## 3. Gate kinds, enforcement points and bypasses

| Kind | Present? | Detail |
|---|---|---|
| CI gate | No CI in this repository | The hosted runner `test-native-elf-stack-gate.ps1` checks the committed packages and the pin, but nothing runs it automatically. |
| Package-time gate | **Yes** | PacMan builder and `build.ps1` staging, every profile. There is no skip switch: `native-elf-stack-gate.psm1` exposes none, and a wiring test fails if one is added. A missing tool, an exception or a skipped inspection all fail the build. |
| Runtime admission | Partial (pre-existing) | Only the public-preview profile pins the PacMan hash. The kernel does not read the gate result. |
| Attestation | Build identity only | `stackGate.<id>=passed`, `.sha256`, `.maxGap` and `.disassembler` in `build-identity.txt` (example in §14). These are unsigned records inside the signed-off build output. No new cryptographic protocol was introduced. |

**Bypasses, stated plainly:**

1. **Runtime admission in `Development` and `ServerV03PacManOnly`.**
   - These profiles launch any `/Apps/*` package found at run time.
   - Someone who edits the ISO or FAT image after the build can add or replace an ELF that never passed the gate.
   - Closing this needs runtime hash admission, which is a public-ABI and policy change. That was out of scope here and is recommended as follow-up (§17).
2. **DeveloperStudio in `Development` (default `build.ps1` profile).**
   - The pinned binary fails the gate on frame size only (23 × `stack-gap-limit`).
   - `build.ps1` accepts that one case and prints a yellow warning, verdict `development-known-incompatible`, only when all of these hold:
     - the profile is `Development`;
     - the app is `DeveloperStudio`;
     - the source hash equals the profile's pinned `ExpectedElfHash`;
     - every finding is `stack-gap-limit`.
   - **When it runs, its large frames are not guard-protected.** Any other failure, in any other profile or app, fails the build.
3. **Jump-table index bound (assumption A1).**
   - The gate resolves clang `-O0` jump tables by reading consecutive 8-byte entries from read-only data while each entry is an instruction boundary.
   - It trusts the compiler's bounds check and does not prove it.

## 4. Compatibility contract

### 4.1 Policy (read from the kernel headers, not duplicated)

`Get-NativeElfStackPolicy` reads `kGuardPages` and the slack constant from the kernel headers by regex. If they are missing it throws, and the build fails.

| Value | Source | CPU7D4 value |
|---|---|---|
| Guard bytes G | `kGuardPages × 4096` | 16,384 |
| Max untouched gap | G − slack | 15,360 |
| Exception-frame allowance | fixed policy | 192 (actual worst case 191) |

- A policy where slack is smaller than the frame allowance is rejected (`policy-invalid`).
- A 2-page guard policy tightens the limit. Both cases have fixtures.

### 4.2 Gap model

- **The tracked value.** Let L be the lowest stack address known to have been touched, and U = L − RSP the untouched gap.
- **Why U must stay below 15,360.** Every implicit or RSP-relative access is at or above RSP − 192. An interrupted ordinary exception pushes at most 191 bytes onto the current stack; IRQ, NMI, #DF and #MC use IST stacks. So if U < 15,360 at every instruction, the first access below the stack bottom lands in the guard.
- **Analysis.** A whole-program dataflow over every instruction of every PF_X `PT_LOAD` segment. It uses segments, not sections, so stripped ELFs are handled identically. U is an upper bound joined by maximum, with widening after 64 raises.
- **Indirect targets.** Every instruction boundary is also an entry with U = max(0, J), where J is the largest gap at any unresolved indirect jump. So code reached only indirectly is still covered.

**Transfer rules:**

| Form | Rule |
|---|---|
| `push` | check U+8, then U = min(U+8, 0) |
| `call` | the return-address push touches: target gets min(U+8, 0), fallthrough gets min(U, −8) |
| `pop` | U = min(U, 0) − 8 |
| `sub $imm,%rsp` / `add $-imm,%rsp` / `lea -d(%rsp),%rsp` | U += imm. Consecutive descents accumulate; a fixture covers this. |
| RSP-relative load or store at d ≥ 0 | U = min(U, d) |
| `and $-2^k,%rsp` | U += 2^k − 1 (alignment); mask must be a power-of-two alignment up to 64 KiB, and the added gap is still checked against the limit |
| probe loops (`sub $0x1000; or $0,(%rsp)` …) | accepted when every step touches |

### 4.3 Rejected (fail closed)

- Dynamic RSP writes: `sub %reg,%rsp`, alloca-style.
- Frame-pointer restores: `leave`, `mov %rbp,%rsp`, `lea …(%rbp),%rsp`.
- Other RSP writes: `xchg` with RSP, partial-register writes to RSP, `pop %rsp`, 16-bit push.
- Accesses or pointers below RSP; an odd or oversized `and` mask.
- Undecodable bytes; direct branches into the middle of an instruction; execution falling off a segment.
- Unsupported stack or control instructions.
- Malformed or unsupported ELF layouts, 17 patched variants: bad magic, class, machine, program-header bounds, W+X segments, zero-filled executable bytes, entry outside code, executable code inside a loader rebase span, and others.
- A loader rebase window that spans an instruction boundary, or covers an instruction that touches the stack.
- A missing or foreign disassembler; an invalid policy.

Each finding has a code, a virtual address, a file offset, the disassembled instruction and a one-line explanation. For example: `stack-gap-limit 0x… sub $0x6220,%rsp: untouched gap 25,128 ≥ 15,360`.

### 4.4 Assumptions the gate does not prove

- **A1 — indirect targets.** Indirect transfers land on instruction boundaries of the linear decode, and a compiler jump-table index stays inside its table.
- **A2 — callee behaviour.** Callees return to the call site with RSP restored (SysV / Microsoft x64).
- **A3 — read-only data.** Read-only segments are not written at run time.
- **A4 — non-stack pointers.** Accesses through non-RSP pointers are not stack growth.

### 4.5 Limits

- **No bound on total stack use or recursion depth.** An app can still exhaust its 128 KiB; the guard then catches it, and that is a kernel fail-stop (CPU7D3).
- **No defence against arbitrary privileged writes.** The app runs in ring 0.
- **No isolation.** It is a compatibility property of compiler output, and an adversarial binary can violate A1–A4.

## 5. Gate implementation

| File | Role |
|---|---|
| `scripts/native-elf-stack-inspector.cs` | ELF parser, objdump driver, decoder of objdump text, loader-rebase model, jump-table resolver, dataflow. C# 5, loaded with `Add-Type`. |
| `scripts/native-elf-stack-gate.psm1` | `Get-NativeElfStackPolicy`, `Resolve-NativeElfObjdump`, `Test-` / `Assert-NativeElfStackCompatibility`, `Assert-NativeElfInspectedBytes`. Writes `<label>.stack-gate.txt` and `.json` reports. |
| `scripts/check-native-elf-stack.ps1` | Command line: exit 0 only if every ELF passes, 1 on any finding or error |

**Byte binding.**

- The gate reads the file once and hashes exactly those bytes. Objdump disassembles a copy of the raw segment bytes, not the file path.
- Callers must compare the reported SHA-256 with the bytes they then copy (`Assert-NativeElfInspectedBytes`), so any change between inspection and packaging fails the build.
- Neither the package ABI nor the signing workflow changed.

## 6. Loader rebase (`kernel/core/include/kernel/native_elf_rebase.h`)

- **New home.** The four rebase passes moved out of `native_elf_baremetal.cpp` into a freestanding header. The hosted test compiles that same header, so the test exercises the kernel's own code.
- **Defect fixed.**
  - Before: each pass rescanned bytes an earlier rewrite had already changed. A rewritten movabs immediate or disp32 could form a new "match", depending on the load delta.
  - Synthetic cascades show the effect. In the movabs case the legacy loader rewrites two fields where one was intended. In the disp32 case it corrupts a `call rel32`.
  - Now: a bitmap marks every rewritten byte; a pass never reads marked bytes, and decisions depend only on the original file bytes.
- **New refusals.**
  - A disp32 rewrite that overflows refuses the load: `load FAIL=rebase-refused`.
  - An image above 4 GiB refuses the load: `load FAIL=image-above-4gib`.
- **Legacy comparison.** On all eight real ELFs, for five deltas each, the legacy and new loaders rewrite identical fields, so the fix changes nothing for shipped apps. The test reports this for information only.

## 7. Production launch is fail-closed

- **Unguarded mode removed.** `RuntimeStackMode` is now `{ None, Guarded, Refused }`; CPU7D3's `Unguarded` mode and its bookkeeping are gone.
- **Refusals.**
  - Slot-planning failure: `[CPU7D4] runtime-stack=unavailable reason=slot-plan detail=<status> native-elf-launch=refused`.
  - Fixed guards inactive or install rejected: the existing lines now carry `native-elf-launch=refused`.
  - Every later acquire returns `Refused`: `[CPU7D4] runtime-stack acquire owner=… result=refused reason=<reason> fallback=none policy=fail-closed`.
- **What a refused launch does.** `acquire_runtime_stack` returns false for anything but `Guarded`. The launch logs `launch FAIL=runtime-stack-guard-unavailable policy=fail-closed fallback=none`, and the app does not run; boot and desktop continue.
- **No development fallback.** None was needed: every lane plans its slot.
- **Tests:**
  - plan failure: `RUNTIME_STACK_DIAGNOSTIC=5` simulates a foreign range covering the stack (§12);
  - inactive guards and install rejection: hosted guard-page tests, 25/25 mutations;
  - activation failure and the normal path: CPU7D3 hosted tests, 37/37 mutations, plus the WHPX guests;
  - source-wiring checks: a hosted test fails if `Unguarded` reappears or `acquire_runtime_stack` accepts any mode other than `Guarded`.

## 8. RFLAGS diagnostic (`RUNTIME_STACK_DIAGNOSTIC=4`)

- **Default off.** Compiled only for this lane value; Makefile filters `1 2 3 4 5`.
- **What it does.**
  - Requires the caller to have IF=1.
  - For each case, `gxos_cpu7d4_call_with_flags` sets the requested IF/DF, calls the production `gxos_native_call_on_stack`, and records RFLAGS inside the app and after return.
  - It then restores the caller's original flags and runs `cld`.
- **Cases:** `if1-normal`, `if1-ud2-recovery`, `if0-normal`, `if0-ud2-recovery`, `df1-if0-normal`, `df1-if0-ud2-recovery`.
- **Checks for every case:**
  - result, or #UD (vector 6) on the recovery path;
  - flags inside the app equal the forced flags;
  - flags at return equal the forced flags, for both normal return and fault recovery;
  - the caller's IF/DF are restored afterwards.
- **Timer.** For IF=1 cases, a bounded wait (≤ 400 M `pause`) must see a PIT tick. Nothing waits on the PIT while IF=0. A final tick check follows the matrix.
- **Failure handling.** Prints `[CPU7D3-DIAG] FAIL <reason> halted=1`. Recovery itself is unchanged; no new recovery path was added.

## 9. Hosted tests and mutation results

Run from `E:\CodexArtifacts\CPU7D4-20261218\hosted\pre-commit`: 18 runners, all exit 0.

| Runner | Result |
|---|---|
| `test-native-elf-stack-gate.ps1` (new) | 98 checks, 0 failures; mutations 19/19 rejected, 0 evaluation failures |
| `test-native-elf-rebase.ps1` (new) | 144 checks, 0 failures; inspector ↔ kernel header cross-check 0 differences on 8 ELFs; mutations 11/11 |
| `test-amd64-native-elf-stack.ps1` (CPU7D3) | PASS, mutations 37/37 |
| `test-amd64-kernel-guard-pages.ps1` (CPU7D2) | PASS, mutations 25/25 |
| `test-amd64-kernel-page-editor.ps1` (CPU7D1) | PASS, mutations 34/34 |
| `test-amd64-pic-ack`, `-exception-entry`, `-context-switch`, `-per-cpu`, `-processor-inventory`, `-cpu-capabilities`, `-bsp-apic*`, `-boot-page-tables`, `-memory-foundation`, `-protected-task-contract` (CPU1–CPU7C4) | PASS |
| `test-native-elf-security-policy.ps1` | PASS |
| `check-amd64-stack-frames.ps1` (kernel frame gate) | PASS |

**Gate fixtures** (NASM + ld.lld, each with an expected verdict):

| Group | Fixtures |
|---|---|
| Baselines and gap limit | valid; gap below / at / above limit |
| Accumulation and touches | consecutive descents (touched and untouched); touch-high and touch-low |
| RSP arithmetic | lea descent; add-negative; dynamic sub; alloca-style; and-align / large / odd |
| Frame-pointer restores | leave; `mov %rbp,%rsp` |
| Probes | probe loop (touching and untouching) |
| Calls and pushes | call-push at the limit and inside it; push touches; push limit; callee frame after call |
| Indirect transfers | indirect jump (unresolved, touched); indirect call; tail call (plain, after a descent); clang `-O0` jump table (C) |
| Malformed code | undecodable byte; branch into an instruction; falls off; access and pointer below RSP |
| Unusual RSP writes | xchg, partial and pop of RSP; 16-bit push |
| Rebase interaction | rebase window spanning instructions; rebase window inside a stack instruction; ordinary rebase |
| ELF variants | strip-all; strip-sections; 17 malformed-ELF patches |
| Tool and policy | foreign disassembler; slack below the frame allowance; missing objdump; 2-page policy; missing `kGuardPages` |
| Binding and CLI | byte binding; CLI exit codes |
| Pin | `native_elf_security_policy.h` pin parsed and compared with the pinned PacMan |

**Gate mutations.**

- Each of the 19 mutations removes one rule from the inspector or module: push not touching, call not touching, consecutive descents reset, jump tables unbounded, objdump not version-checked, frame allowance ignored, rebase spans ignored, and so on.
- Every one is rejected by at least one fixture.
- Mutants use non-constant conditions, because `Add-Type` turns compiler warnings into errors. The harness counts a mutant that fails to compile as an evaluation failure, not a rejection; there were 0 such failures.

## 10. Census of committed Native ELF packages

| ELF | Verdict | Max gap | Notes |
|---|---|---|---|
| PacMan (pinned, `eeb544bbb2e2574eeaed7bb7f0bad61ea24f6945231b7757223a225b30b8e1cc`, built by every lane) | **PASS** | 10,552 | largest step 10,544; 13/13 jump tables resolved; J = 0; 185 rebase windows |
| PacMan (committed `Apps/PacMan`, `22b5…`) | PASS | — | |
| PacManPGM1ReadyInputValidation | PASS | — | |
| AudioBeep, HelloWorld, MissileCommand, ResourceViewer | PASS | — | |
| DeveloperStudio | **FAIL** | 86,912 | 23 × `stack-gap-limit` only (for example `sub $0x6220,%rsp`). Prebuilt, hash-pinned (Phase 25), no source here. Accepted only in `Development` with a warning (§3). |

**The contract was not weakened to make anything pass.** PacMan passes at its existing hash with 4,808 bytes of margin.

## 10a. Where to find the evidence

- **Survey:** `E:\CodexArtifacts\CPU7D4-20261218\survey`.
- **Hosted:** `E:\CodexArtifacts\CPU7D4-20261218\hosted`.
- **Lane gate reports:** `lanes\<lane>\out\native-elf-stack-gate\<BuildId>\PacMan.stack-gate.txt`. For example, the stock lane: `stack gate PASS: max gap 10552 < 15360`.

## 11. TCG qualification

TCG lanes were built from `6e04829b` in clean clones. Every guest uses its own unique `gxos-cpu7d4-…` token, has a hard deadline, and is quit through QMP.

| Run | Lane | Result |
|---|---|---|
| `tcg1-stock` | stock | Boots to heartbeat `0x190`. `guard-pages=active`, runtime slot reserved. |
| `tcg2-rs-ifmatrix` | `RUNTIME_STACK_DIAGNOSTIC=4` | All six cases `result=passed`, then `if-matrix=passed cases=0x6 caller-if=restored timer=progressing`; heartbeat `0x190` afterwards. IF=1 cases: `timer-progress=0x1`. IF=0 cases: `timer-progress=not-required`. |
| `tcg3-rs-lifecycle` | `=1` | CPU7D3 lifecycle unchanged: normal return ×2, ordinary #UD recovery, release `result=ok holes-restored=4` |
| `tcg4-rs-overflow` | `=2` | Push overflow: `runtime-stack-guard-hit via=double-fault`, `CPU-FATAL vector=#DF … halted=1`, all canaries OK. Fail-stop, not recovered. |
| `tcg5-rs-read` | `=3` | Guard read: `runtime-stack-guard-hit via=page-fault`, `containment=kernel-fail-stop recovery=refused` |
| `tcg6-guard-overflow` | `GUARD_PAGE_DIAGNOSTIC=1` | CPU7D2 lifecycle-stack overflow: `guard-page-hit via=double-fault … policy=halt-no-recovery` |

**Timer counts in the IF matrix.**

- `ticks-during` counts ticks across the whole case, including acquire, release and serial output that run with the caller's IF=1.
- So a delta of 1 in an IF=0 case (`if0-ud2-recovery`) is a tick delivered outside the forced IF=0 window.
- The IF=0 checks compare RFLAGS directly and do not rely on the PIT.

**Answer to the CPU7D3 follow-up:** ordinary fault recovery preserves the caller's IF:

- IF=1 → 1, with the timer progressing afterwards;
- IF=0 → 0;
- DF=1 → 1 at return.

The caller's original flags are restored in every case.

## 12. WHPX qualification

| Run | Lane | Result |
|---|---|---|
| `whpx1-stock` | stock | PacMan launched (F12) on the guarded slot. 0xD input events, 0x105 frames, `exit result=0 requested=1 fault=none`, release `result=ok holes-restored=4`, `lifecycle PASS window/resource cleanup complete`. |
| `whpx2-stock-relaunch` | stock | Two launches. Runtime 1: 0x106 frames, 0xD input events. Runtime 2 (generation 2, same slot): 0x159 frames, 0x8 input events. Both `exit result=0 fault=none`, both `lifecycle PASS`. |
| `whpx3-rs-planfail` | `RUNTIME_STACK_DIAGNOSTIC=5` | See below. |
| `whpx4-cpl3-control` | CPL3 + probe + inventory | `[CPL3] status=passed cycles=3`. PacMan then launches, exits and passes lifecycle on the guarded slot. |

**Plan failure (`whpx3-rs-planfail`).**

- **At boot:**
  - `[CPU7D4] runtime-stack=unavailable reason=slot-plan detail=shared-allocation native-elf-launch=refused`
  - the diagnostic's acquire is `refused`
  - `plan-failure=refused boot=continues`
- **On the user's F12:**
  - `launch begin`
  - then `[CPU7D4] runtime-stack acquire owner=0x2 result=refused reason=slot-plan fallback=none policy=fail-closed`
  - then `launch FAIL=runtime-stack-guard-unavailable policy=fail-closed fallback=none`
- **Desktop behaviour:** the PacMan window does not appear. The screenshot after the attempt shows the normal desktop and taskbar. The heartbeat keeps advancing to at least `0x33F4`. There is no fault and no fail-stop.

## 13. Regressions

- **CPU7D2:** guard pages active (`count=0xA … virtual-audit=ok identity-audit=ok`) in every lane; the lifecycle-overflow fail-stop is unchanged (§11).
- **CPU7D3:** the slot is reserved in every lane; lifecycle, overflow and read diagnostics are unchanged; PacMan runs on the guarded slot under WHPX, including relaunch.
- **CPL3:** passes (§12).
- **CPU7C2 interrupt stacks:** `verified` in every lane.

## 14. QAC classifier, watchdog and artifact preservation

- **Watchdog self-test:** `RESULT=PASS`.
  - The watchdog withdrew its own client and left the decoy running.
  - The test then stopped the decoy it had started itself.
- **Every guest (10 runs: 6 TCG, 4 WHPX acceptance):**
  - started only when QAC reported 0 QEMU processes and 0 managed sessions;
  - ended with 0 owned processes after the run, no forced kill, no QMP error, and the ISO hash unchanged;
  - no other workstream's session was touched.
- **Formal classifier:** `Get-QacS22R10GuestResult` (empty lines filtered) returned **`INCOMPLETE`** for all four WHPX runs: "No existing PacMan gameplay PASS/FAIL marker was observed." (`classifier.txt`)
  - This matches CPU7D2 and CPU7D3. No marker was added or fabricated, and the classifier was not changed.
  - The gameplay and lifecycle verdict rests on the kernel's own `lifecycle PASS`, exit and runtime-stack lines, the input-event counts, and the screenshots.
- **Protected artifacts:**
  - `protected-before.json` and `protected-after.json` hash 69 files: the CPU7D3 protected list, the CPU7D3 lane ISOs and kernels, and the CPU7D3 identities.
  - The two sets are identical, and all 50 entries also match the CPU7D3 record.

## 15. Build and artifact identities

**Lanes.** Commit `6e04829b`, profile `ServerV03PacManOnly`, `create-release-iso.ps1 -RequireCleanWorktree -BootstrapTools`. Full list in `identities.json`.

| Lane | Build ID | kernel.elf SHA-256 | ISO SHA-256 |
|---|---|---|---|
| stock | `80669a2c-02de-432c-bf04-40dd4f3291c3` | `232e25109a8732b8e6585f28bc311283f683be90bae69a76f9e1c9d963a9aca0` | `3447b18dfdba3e43b0129ce5a3ae2d5f8af0f709815b55b3779bf7de8a3ee905` |
| rs-ifmatrix | `3efd0631-6247-4398-b0f4-6d07f9e4c927` | `3acc9e45eac14aa6923860e8400fd68c10d8e0d283d67657619d5cc8f9c9a27f` | `ccee57798e33e45b1785911b8df5f49b26a88f066de283d2799bf861e22fc5bc` |
| rs-planfail | `ccb78c61-f50d-4551-bcd6-ce54bd7a7610` | `60df0b27c890859c01ebe604489ff363e50c484d66fc0cf4ece4804eed8c5d24` | `a02babd8bf9a1777f1c44ed54f779cec50656c97f97e70aecde73ee3ce0cb97e` |
| rs-lifecycle | `1e880956-1fd6-4e5e-837b-05d43ab9658f` | `ea0aab40bf762ff2607198f84f585ed7478d0aef9326ecf7536f3194ad4ecef0` | `f2c7a39567a04e999c41e731c4c108c82c30dff1d9652d0792d9901d955d1fbb` |
| rs-overflow | `e314132e-8efc-48a6-82eb-b12fcfac7571` | `988708a9e81a6ca6fffdfef0880a61b49bfbd768ff7f15af9306e942cc54efc7` | `49539fe3c2bda50f19b01c3918637ec5abe73cb2a099e72fe14e78b5cbe4c0b3` |
| rs-read | `2bc4fe66-90bd-4156-84b4-6fb7a80fd1c6` | `34bbea32b1fa2bcf6984b63440f3df1be850553412552e67b0f3e91852b94f73` | `f4799a4f1bd11ac258faffb026712d0a533446ccc2b607a01f7f02108e1e8ba2` |
| guard-overflow | `53b633c9-8666-46cc-9700-6d8ff14f0ce4` | `a5ef73559a33b43e881fb3cd79493e1e12518469baa064c6b3bd57951e09259b` | `87a3dbb9efdb65b57ab07ae6c3e6554e4707dc513d9236fd726e83ed8e726111` |
| cpl3 | `771f8477-9c31-4848-b73e-0dfda2db55a0` | `1b0707469e2a7538ad5fa9cb61a19716bed0d2f7c9d444a3ef9e3c6857a096bf` | `4f3275f35aa613b18f2c1b5e8a33a72dd4efc2646d001dfd2ab58d266b9bf5d6` |

**Gate record in the stock build identity:**

```
stackGate.pacman=passed
stackGate.pacman.sha256=eeb544bbb2e2574eeaed7bb7f0bad61ea24f6945231b7757223a225b30b8e1cc
stackGate.pacman.maxGap=10552
stackGate.pacman.disassembler=GNU objdump (Binutils for MinGW-W64 x86_64, built by Brecht Sanders, r7) 2.46.0.20260210
artifact.pacman.elf.sha256=eeb544bbb2e2574eeaed7bb7f0bad61ea24f6945231b7757223a225b30b8e1cc
```

**Inspector source** at `6e04829b` (working-tree bytes): SHA-256 `09136865552233b5e63905c9895e548b3334d39e8a1f3c9502a5a398ec0a3c27`.

**E: checkout incident.**

- **What happened.** This session's process working directory is the frozen E: checkout. A .NET `[IO.File]` call with a relative path therefore wrote an in-progress CPU7D4 edit into `E:\dev\guideXOSServer_CPU_IMPROVEMENTS\kernel\core\native_elf_baremetal.cpp`.
- **How it was found and reverted.** It was found during the milestone. The leaked file and its diff were saved to `E:\CodexArtifacts\CPU7D4-20261218\incident\`, and then only that file was restored with `git checkout --`.
- **Second relative write.** It hit the E: `kernel\Makefile` with identical content, so nothing changed.
- **What was not affected.** No commit, reset or clean touched E:. It is clean at `0db53f2c` at the end of the milestone.
- **Prevention.** All later file writes used absolute D: paths.

## 16. Remaining limitations

1. **The runtime does not check the gate result** in `Development` or `ServerV03PacManOnly` (§3, bypass 1).
2. **DeveloperStudio is incompatible.** It runs unprotected against frame-skips in `Development` builds. Fixing it needs its source rebuilt with stack probes (`-mstack-probe-size` / no `-mno-stack-arg-probe`) or smaller frames, or a guard of at least 88 KiB.
3. **Assumptions A1–A4 (§4.4) are trusted, not proved.** In particular, jump-table bounds and callee ABI conformance.
4. **No CI runs the gate on every commit.** Enforcement happens when a build runs.
5. **Native ELF apps still run in ring 0** (out of scope: ring-3 migration).

## 17. Recommended next scope

- **Runtime hash admission for every profile.** The kernel would refuse any Native ELF whose hash is not in a build-time manifest of gated packages. This closes bypass 1 without a new cryptographic protocol.
- **DeveloperStudio.** Obtain its source and rebuild it to pass the gate, or retire it from the `Development` profile.
- **CI.** Run `test-native-elf-stack-gate.ps1` and `check-native-elf-stack.ps1` over `Apps/*` in CI.

## Outcome

**Outcome B — NATIVE_ELF_STACK_COMPATIBILITY_PARTIAL.**

**Qualified:**

- **The gate.** A fail-closed gate is enforced on the build and package path in every profile, bound to the inspected bytes. It has 98 checks with 19/19 mutations rejected, and the loader model behind it is cross-checked against the kernel.
- **PacMan.** The release app passes with margin, at its pinned hash.
- **Launch.** Native ELF launch is fail-closed without a guarded stack. This is shown on a real guest: the launch is refused and the desktop continues.
- **CPU7D3 follow-ups.** The IF/DF preservation follow-up is closed, on TCG with timer progress. The unguarded fallback is removed.
- **Regressions.** CPU7C1–CPU7D3 and CPL3 all pass.

**Why not A:**

- the runtime still admits ungated packages in two profiles;
- one committed app (DeveloperStudio) is incompatible and cannot be rebuilt here;
- the gate rests on stated assumptions rather than a proof.

## Repository result

- Implementation: `6e04829b`. This report is committed on top of it.
- Pushed to `origin/CPU_IMPROVEMENTS` with a normal push; not merged into `main`.
