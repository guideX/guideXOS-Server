# DOTNET RECOVERY3-R3A4 — Toolchain Pinning, Managed Heap Budget, and Notes Input Acceptance

## Outcome

**`R3A4_TOOLCHAIN_ACCEPTED_INPUT_PENDING`** (Outcome C)

- **MSVC 14.51.36231 is pinned.** Production builds:
  - request it explicitly;
  - verify it before and after the build;
  - never fall back to another toolset.
- **The arena was measured in the guest.** All 16 telemetry lines were consistent. In the measured window:
  - the arena was initialized once;
  - nothing failed fast and nothing ran out of memory.
- **Notes text input is not yet qualified.** In the single authorized guest run, the host runner read the first pointer report after a multi-step move instead of the settled one. It then steered the pointer out of the Notes window before it could click.
  - The cause is proven from the guest serial and the QMP transcript (§F3).
  - The runner is fixed and the fix passes the hosted checks.
  - No second boot was made, as the brief requires.
- **The heap result is a finding, not an acceptance.**
  - The ordinary Notes launch leaves **6,928 bytes** of the 64 KiB arena.
  - Every managed pointer callback then retains **64 bytes** that are never reclaimed.
  - At that rate the arena reaches fail-fast reason 6 after about 108 more input callbacks.
  - Even after input is qualified, this does not support an operational Notes baseline at 64 KiB. The arena was not enlarged.

R3A3 acceptance is unchanged.

## A. Baseline

| Item | Value |
| --- | --- |
| Repository | `D:\dev\guideXOSServer_DOTNET_SUPPORT`, branch `dotnet-recovery2` |
| Starting HEAD | `269c15c23201700264d9ff42e7acc8223b2fcabe` (clean, tracking `origin/dotnet-recovery2`) |
| Implementation commit | `ce31e151075239886db451a98ded6523d1406a2b` |
| R3A3 candidate | `recovery3-r3a3-nativeaot-msvc1451-20261213T050000Z`, ELF `81003AA41362AC3A51330E785E1CB7BC8C5AC1BB33C113601A9FB3CD21528E79` (re-verified before and after the run) |
| R3A3 guest | kernel `1252F46B…`, `BOOTX64.EFI` `D72A35DA…`, staged ramdisk `423B6D96…` (re-verified after the run) |
| R33 ramdisk | `E:\CodexArtifacts\guideXOSServerV1.1_DOTNET_SUPPORT\c188r33-settings-handoff\candidate-20261117T050157105Z-0fcf…\esp\ramdisk.img`, `055B9FDCFEAB8C65D8292F2008F11D6CC39B9134CC3C57B11AC9F30320701374`. It was only read: copied, then re-hashed |
| R3A3 78-check suite | Run at `269c15c2` in a temporary detached worktree, which was removed afterwards: `DOTNET_NATIVEAOT_LAUNCH_PROFILE_HOSTED=PASS total_checks=78 failures=0` |

The separate `guideXOSServerV1.1_DOTNET_SUPPORT` repository and its branch were not modified. The stale `E:\dev\guideXOSServer_DOTNET_SUPPORT` checkout (HEAD `409a9587`) was not modified either.

## B. Toolchain pinning

**Lock: `tools/dotnet/msvc-toolset.lock.json`** (`GUIDEXOS_MSVC_TOOLSET_LOCK_V1`, SHA-256 `3BF074561DE1357BBA732C9804A79C2E0D96B64F659543C03473A471C476FF17`)

- `vcToolsVersion` is `14.51.36231`, host and target x64.
- It requires the component `Microsoft.VisualStudio.Component.VC.Tools.x86.x64`.
- It expects compiler `19.51` and linker `14.51`.
- It is the only place that names the version; a hosted check enforces this.

**Resolver: `scripts/dotnet/msvc-toolset-pin.ps1`**

1. It discovers installations with documented `vswhere -all -prerelease -requires …VC.Tools.x86.x64`.
2. It requires `VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\{cl,link}.exe`. Their file versions must match the lock's major.minor.
3. If the toolset is missing, it stops with a clear error that lists the installed toolsets and says it does not fall back.
4. It writes `msvc-pinned-env.bat`, which:
   - clears any inherited `VCToolsVersion`/`VCToolsInstallDir`;
   - calls `vcvars64.bat -vcvars_ver=14.51.36231`;
   - checks `VCToolsVersion`, `VCToolsInstallDir` and the first `cl.exe`/`link.exe` on `PATH`. On a mismatch it fails with `GXOS-MSVC-PIN result=FAIL reason=…`.
5. It records provenance in `msvc-toolset.json` (`GUIDEXOS_MSVC_TOOLSET_PROVENANCE_V1`): paths, file versions, SHA-256 of `cl.exe`/`link.exe`, and the probe output.

It never writes Visual Studio configuration, the registry or the installer.

**Wiring**

- `build-c188-production-nativeaot.ps1` passes the lock to `build-managed-hostlog-proof.ps1`, which uses the pinned script in place of `vcvars64.bat`.
- That script forwards the lock to `build-runtime-pack.ps1`, whose 10 `vcvars` calls now all use the pinned script and fail on a non-zero exit.
- Pinned publishes add `--disable-build-servers`, so a resident compiler server from another toolset cannot be reused.
- Unrelated profiles (C188 candidate, R12R4R5 GC ownership, candidate kernel) do not request the pin.

**Post-build gate: `scripts/dotnet/r3a4-production-build-gate.ps1`.** After the R3A3 launch-profile gate passes, the production builder fails unless:

- the managed build and the runtime pack recorded the same pinned `cl.exe`/`link.exe` under the 14.51.36231 directory;
- the build log names no other `VC\Tools\MSVC\<version>` and resolves the pinned tools first;
- the PE optional header shows linker 14.51, and the Rich header contains build 36263;
- the runtime manifest shows heap telemetry on, 65536 bytes, `Primary64KiB`;
- the ELF contains the telemetry and Notes-evidence strings.

**Evidence: final candidate `out/dotnet/c188-external-app-identity/recovery3-r3a4-nativeaot-20261218T235347Z`**

- Built from clean `ce31e151` in 1 min 40 s, with `VCToolsVersion` unset in the parent shell. Output: `C188_PRODUCTION_NATIVEAOT=PASS`, `r3a4BuildGate=PASS`.

| Item | Value |
| --- | --- |
| ELF | `HostLogProof.elf`, 2,084,864 bytes, `8F98F0672EB92616F330200D14030344C814DF03677729066C29A78DA137202C` |
| `cl.exe` | `C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\cl.exe`, 19.51.36263.0, `3C95E24AFE7643CB6C1070B6D75DCB70DB280CAAE969681C009029C675FDF38E` |
| `link.exe` | same directory, 14.51.36263.0, `5E35F6D82FF40DC54085497E3C5A417ACDA1F18AFFB87B7D095C92A22018D624` |
| PE evidence | linker 14.51; Rich builds `[33811, 35721, 36263]` (the same set as R3A3) |
| Other toolsets present | 14.44.35207 and 14.52.37025 (the default). Neither appears in the build log |

The interim candidate `recovery3-r3a4-nativeaot-20261218T234519Z` (`68AE17DC…`) was built from the uncommitted tree and is superseded. The failed first attempt, `…-234433Z`, is kept as found: Windows PowerShell 5.1 treated the probe's stderr PASS line as an error, and the probe has been fixed.

**Fail-closed coverage (hosted, section B).** Each of these is rejected:

- an uninstalled toolset;
- a toolset directory without `cl.exe`/`link.exe`;
- no Visual Studio;
- a wrong schema;
- an inexact version;
- a non-x64 lock;
- a compiler or linker major.minor mismatch;
- an environment whose `cl.exe` or `link.exe` is not the pinned one;
- a `vcvars64` rejection;
- paths with batch metacharacters.

Also:

- a preset `VCToolsVersion=14.52.37025` does not override the pin;
- nested `cmd` and `pwsh` children inherit linker 14.51 and compiler 19.51;
- the gate rejects the unpinned R3A3 candidate and eight build mutants (§D).

## C. Managed arena telemetry

**Definitions** (production arena only: persistent composite lifecycle, 64 KiB image-backed BSS bump arena, never collected):

| Field | Meaning |
| --- | --- |
| capacity | `GUIDEXOS_MANAGED_HEAP_BYTES`, 65,536. All of it is committed: it is image BSS |
| consumed | cursor − base, the bytes retained since initialization. It is an upper bound on live bytes |
| live | `unmeasured`: there is no collector, mark phase or object walk |
| remaining | capacity − consumed |
| highWater | the largest consumed value seen. With `reclaim=none` it equals consumed |
| arrayAllocations | `RhpNewArray` calls only. Objects use the stock `RhpNewFast` fast path and are not counted |
| outOfMemory / contractFailures | arena exhaustion count, and allocation-context mismatches |

**Implementation**

- The code is in `guidexos_nativeaot_platform.cpp` under `GUIDEXOS_NATIVEAOT_HEAP_TELEMETRY`. A compile-time `#error` rejects non-persistent, real-GC and C108 profiles.
- One line is written on `RhpReversePInvoke` entry, after `initializeRuntimeState`, and one on return, before the transition frame is restored. `guideXosFailFast` reports the arena before stopping.
- Output is bounded: 256 lines. The first 4 are always written; after that a line is written only when the values change, and suppressed lines are counted.
- The telemetry only reads the allocation context and writes to COM1. It does not allocate or enter the allocator.
- With the 5 telemetry blocks removed, the source equals R3A2 byte for byte (hosted check). The kernel, runtime and bootloader are unchanged since R3A2.

**Guest values** (`out/dotnet/c188-external-app-identity/recovery3-r3a4-guest-production-20261219T000000Z/output/serial.log`, SHA-256 `278E6EC170343CA6A990F4731995B53503DA4ACA4C9E76C7A7709368CD794B0E`)

| Point | seq | consumed | remaining | arrays | Note |
| --- | --- | --- | --- | --- | --- |
| Initialize | — | 0 | 65,536 | 0 | single `[NATIVEAOT-HEAP] action=initialize`, base `00000001001EA580` |
| After runtime init (callback 1 return) | 2 | 13,832 | 51,704 | 8 | matches the R3A3 preserve point (13,832 B) |
| After Notes launch and render (callback 2 return, `C166-ORDINARY-READY`) | 4 | **58,608** | **6,928** | 79 | Notes launch retains 44,776 B (71 arrays); 89.4 % of the arena is used |
| After first pointer callback (evaluator M5 sample) | 5 | 58,672 | 6,864 | 79 | |
| Final sample (after 12 pointer callbacks) | 16 | **59,376** | **6,160** | 79 | enters = returns = 14; suppressed 12; outOfMemory 0; contractFailures 0 |

The M5 predicate takes the last line before the first C138 report. The kernel prints C138 after the callback returns, so that sample already includes one pointer callback. The true post-launch value is seq 4.

**After stability: not measured.** The run stopped during the interaction, before the stability window (§F). The cursor moves only during managed callbacks, and no callback ran after seq 16: the serial shows only desktop redraws until shutdown. So seq 16 is also the final arena state of this run.

**Finding: input retains memory.**

- Each of the 12 pointer callbacks grew consumed by exactly 64 bytes (768 B in total). `arrayAllocations` stayed at 79, so each callback allocates one or more non-array objects totalling 64 bytes, through the uncounted `RhpNewFast` path.
- With no reclaim, about 96 further 64-byte callbacks exhaust the arena from the final state (6,160 / 64), or about 108 from the post-launch state. The kernel then stops at `guideXosFailFast(6)`.
- Key callbacks were not observed, and their cost is unknown.
- The arena was not enlarged.

## D. Hosted qualification

| Suite | Result |
| --- | --- |
| `scripts/test-dotnet-r3a4-toolchain-heap-input.ps1 -CandidateRoot <final>` | `DOTNET_R3A4_HOSTED=PASS total_checks=103 failures=0` (101 at `ce31e151`, plus 2 runner checks added after the guest finding) |
| `scripts/test-dotnet-nativeaot-launch-profile.ps1` (R3A3 suite) at `269c15c2` with the R3A3 candidate | `PASS total_checks=78 failures=0` |
| Same suite on the current tree with the final candidate | 77/78. The single FAIL is `unchanged since R3A2: tools/dotnet/runtime-pack`, which is the intended telemetry change. The R3A4 suite replaces it with the stricter "source minus telemetry blocks equals R3A2" check. The R3A3 launch-profile gate inside the production builder passes |
| `scripts/dotnet/test-c188r11-runtime-lifecycle.ps1` | `C188R11-RUNTIME-LIFECYCLE cases=7 result=PASS` |
| Hosted Notes route (`samples/host/NotesInputR3A4`) | `R3A4-NOTES-INPUT-HOSTED typed=7 … text=[gx r3a4] cases=16 failures=0 result=PASS` |

The hosted Notes route uses the real `GuideXosControlHost` and `GuideXosTextArea`:

- unfocused characters are `Ignored`, which is why the runner must click first;
- focused characters change the document exactly once each;
- no characters are allocated per keystroke.

**Sections of the R3A4 suite**

- **A. Pinned selection**
- **B. Fail-closed selection**
- **C. PE evidence**
- **D. Builder wiring and profile isolation**
- **E. Runtime-pack telemetry**
- **F. Guest predicates.** A consistent synthetic log passes, and 12 mutants are each rejected at the expected milestone: M3, M5×4, M6, M7×4 and M10×2.
- **G. Notes input evidence**
  - the hook follows the real C120 `HandleInput` call;
  - it is allocation-free and bounded to 32 events and 48 bytes;
  - it is compiled only under `HOSTLOGPROOF_R3A4_NOTES_INPUT_EVIDENCE`;
  - the production kernel keeps the C116/C138 transports;
  - the click target (100,100) lies in the document hit region x∈[20,404), y∈[72,144);
  - the runner accepts input only on guest serial evidence, and steers from the settled pointer report.
- **H. Candidate build gate,** with 8 build mutants:
  - managed build recorded as 14.52;
  - runtime pack built without the pin;
  - another toolset in the log;
  - wrong first `link.exe`;
  - PE linked by 14.52;
  - telemetry off;
  - arena set to 128 KiB;
  - ELF without the Notes evidence.

**Notes evidence line** (managed, from `ManagedNotesR3A4.cs`, 3-line hook in `ManagedNotes.cs`):

`R3A4-NOTES-INPUT seq=N kind=key-char|key-down value=N route=changed|… active=document|none|control focused=0|1 len=N caret=N text=[…]`

It is printed through `host.TryLog` (`[C102-MANAGED-OUTPUT]`). It never changes Notes state or routing.

## E. Candidate and staging

| Item | Value |
| --- | --- |
| Guest directory | `out/dotnet/c188-external-app-identity/recovery3-r3a4-guest-production-20261219T000000Z` (not committed) |
| `BOOTX64.EFI` | `D72A35DA882892BA97356A1C006562ABA2908D9DD909152B96DCBB655D6C2D9B` (fresh copy) |
| Kernel | R3A2 production `1252F46BD2DE7D4B4CF8C4A45B1CD69984E4DF3B6E461E49261D6BD3A0DC96A7` (fresh copy) |
| Ramdisk | Fresh copy of R33 `055B9FDC…`. `stage-c188-ramdisk.ps1` replaced only `/APPS/GXOSAPP.ELF` (`14C61298…` → `8F98F067…`): `C188_RAMDISK_STAGE=PASS`, 185 unrelated files preserved, `changedOtherFiles=0`, 3 clusters added. Staged ramdisk `8533AA06874E464C338CB48ADF4574FF1726C9A57AB5CAFE0068E347900EB906` |
| `NvVars` | Not copied. QEMU's writable FAT wrote a new one into this ESP during the run |
| Run manifest | label `R3A4-PRODUCTION-NOTES-INPUT`; the R3A3 required and forbidden markers; 420 s boot timeout; 45 s stability; interaction `{clientX:100, clientY:100, focusMarker:"[C102-MANAGED-OUTPUT] C120-POINTER target=document result=PASS", text:"gxos", keyTimeoutSeconds:20}` |
| Offline rehearsal | All ESP hashes match the manifest. The firmware matches `33090CC0…`. QEMU and the QAC CLI are present. The runner compiles. The predicates on the R3A3 serial fail closed at M5 (no telemetry) while M2–M4 pass |

Preserved, and re-verified after the run:

- R33 ramdisk `055B9FDC…`;
- R3A3 staged ramdisk `423B6D96…`;
- R3A3 ELF `81003AA4…`;
- the R3A3 guest evidence.

## F. QAC native qualification

### F1. Admission and cleanup

| Point | QAC state |
| --- | --- |
| Fresh read-only preflight (`status`, `list`, `queue`; saved under `preflight/`) | Coordinator online 2.0.0, PID 6984; QEMU 0 (0 foreign); limit 2; managed sessions 0; queued 0; blocked 0; reservations 0; queued reservations 0; no `qemu-system*` process |
| Runner before | same idle state |
| Paused admission | QEMU 1 (0 foreign), managed sessions 1. The QMP block inventory showed the staged ESP via vvfat |
| After | QEMU 0, managed sessions 0, reservations 0, queued 0. QAC CLI exit 0; `qacReservationReleased=true` |

There was **one boot** (23:59:40–00:00:29 UTC), with no retry and no second boot. Other workstreams were not touched. `qemu-debug.log` shows the same two power-on `CPU Reset` entries (EIP `FFF0`) as the accepted R3A3 run, and no guest-triggered reset.

The runner result was `RECOVERY3_QAC_GUEST=FAIL label=R3A4-PRODUCTION-NOTES-INPUT released=True`, with failure `bounded deadline waiting for interaction-pointer-moved`.

### F2. Milestones

| M | Requirement | Result |
| --- | --- | --- |
| M1 | Pinned toolchain proven on the staged candidate | **PASS** (§B) |
| M2 | Production kernel foundation, Notes surface, C166 ready | **PASS**: all 7 required markers and the main loop |
| M3 | Exactly one arena initialize, 65,536 bytes | **PASS** |
| M4 | Notes window created and rendered | **PASS** |
| M5 | Arena state after launch, with consistent telemetry | **PASS**: 58,608 B consumed / 6,928 B remaining at seq 4 (evaluator sample seq 5: 58,672 / 6,864) |
| M6 | Kernel delivers each typed character | **INCOMPLETE** (first incomplete milestone): no key was sent, because the click never happened |
| M7 | Notes document changes by one character per key | INCOMPLETE |
| M8 | Final high-water and remaining | **PASS** (values from the interaction window): 59,376 / 6,160 |
| M9 | 45 s stability after input | NOT REACHED |
| M10 | No fail-fast, out-of-memory or fault markers | **PASS** for the window observed |
| M11 | QAC release | **PASS** |

A QMP acknowledgment was never accepted as input evidence.

### F3. Cause of the input failure (proven)

1. **Calibration.** `rel x=+1` then `rel y=+1` produced two C138 reports, (301,156) and (301,157). The runner took the first.
2. **First approach.** The runner sent x −40×5, −1 and y −40, −16. The guest reported every step inside the client area: x 261, 221, 181, 141, 101, 100, then y 117, 101. It ended at **(100,101)**, which is on target.
   - The runner again took the first report, (261,157), and computed a second correction of (−161,−57).
3. **Overshoot.** That drove the pointer past the window's left edge: the last reports are x 60 and x 20. After that no C138 report can appear.
4. **Timeout.** The third correction (+40, −1) produced no report, and the bounded 20 s wait expired.

The guest kernel and Notes behaved correctly throughout: 12 C138 reports, all `result=PASS`, and arena telemetry consistent on every callback.

**Fix (in this closeout, hosted-qualified only).** `wait_pointer_settled` waits for the first report, then keeps reading until no new report arrives for 1 s, and steers from the last one. Replaying the recorded reports, calibration settles at (301,157) and one move settles at (100,101), within ±2 of the target. Two hosted checks cover this.

The fix has **not** been exercised in a guest.

## G. Limitations

- Notes text input in the guest is unqualified (M6, M7, M9).
- The runner fix is hosted-only.
- `live` is unmeasured by design. `consumed` is retained bytes, an upper bound on live bytes.
- Object allocations are not counted, only arrays. The 64 B-per-callback growth is identified by cursor movement, not by type.
- No after-stability heap sample exists. The final sample is the last managed callback of the run.
- The 64 KiB arena leaves 6,928 B after launch and retains memory per input callback. Sustained interaction will reach fail-fast 6. This is reported, not worked around: the arena is unchanged.
- The R3A3 launch-profile suite reports 77/78 on the current tree. Its R3A2-identity check on `tools/dotnet/runtime-pack` cannot hold once telemetry is added, and the stricter R3A4 check supersedes it.

## H. R3B readiness

**R3B can start, but only at its native end.** The R3A3 preconditions hold:

- the toolchain is now pinned and verified;
- the R3A2 kernel completes the Notes launch;
- the managed image is unchanged except for diagnostics.

What does **not** exist is an operational managed Notes baseline. Input is unqualified, and the arena budget is close to exhausted. So R3B must not depend on sustained managed interaction.

**Recommended smallest R3B entry milestone: R3B0, native protected-task fixture qualification.**

- Qualify the existing kernel-native task-memory fixture (`kernel/core/dotnet_task_memory_platform.cpp`, `[TASK-MEMORY] fixture`) behind `TASK_ADDRESS_SPACE_PORT` on the R3A2 kernel, in one QAC boot.
- It needs no managed runtime, so the arena finding does not affect it.
- Required evidence:
  - fixture cycles complete;
  - frames are returned to the S22R27 owner;
  - no `[TASK-MEMORY] fixture=failed` and no `port=disabled`;
  - `[PRIV] foundation=valid`;
  - the boot stack PASS.
- Do not implement migration in R3B0.

**Before any R3B step that runs managed code inside a protected task:**

1. **R3A5: input qualification.**
   - Restage a fresh ESP from the same verified foundations; no rebuild is needed, because the ELF `8F98F067…` is unchanged.
   - Run one boot with the fixed runner.
   - Record M6–M9 and the arena after the 45 s stability window.
2. **Arena budget.** Identify the 64-byte per-callback allocation in the input path and remove it, or make it reclaimable. Then decide the budget from measured data, not by enlarging the arena to pass.

The remaining R3B work listed in R3A3 §K (RSP0, FS/GS, CR3 switching, CPL3 entry, guard pages, independent runtime instances) is unchanged.

## I. Files

**New:**

- `tools/dotnet/msvc-toolset.lock.json`
- `scripts/dotnet/msvc-toolset-pin.ps1`
- `scripts/dotnet/r3a4-production-build-gate.ps1`
- `scripts/dotnet/r3a4-guest-predicates.ps1`
- `scripts/test-dotnet-r3a4-toolchain-heap-input.ps1`
- `samples/managed/HostLogProof/Applications/ManagedNotesR3A4.cs`
- `samples/host/NotesInputR3A4/`
- this report

**Modified:**

- `tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_platform.cpp`
- `tools/dotnet/runtime-pack/build-runtime-pack.ps1`
- `scripts/dotnet/build-managed-hostlog-proof.ps1`
- `scripts/dotnet/build-c188-production-nativeaot.ps1`
- `samples/managed/HostLogProof/Applications/ManagedNotes.cs` (3-line hook)
- `samples/managed/HostLogProof/HostLogProof.csproj`
- `scripts/dotnet/run-recovery3-qac-guest.py`

No Settings code changed. No diagnostic Notes replaced the production Notes. The arena size is unchanged.

## J. Git

- Starting HEAD: `269c15c2…`
- Implementation commit: `ce31e151…`
- The closeout commit (runner fix, two hosted checks, this report) follows. Its SHA is reported in the session result.
- **Not pushed.**
