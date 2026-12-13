# DOTNET_RECOVERY3-R3A3: D: Migration Qualification and NativeAOT Launch Recovery

December 13, 2026. Build and hosted directories carry the stamps `20261213T010000Z` (hosted regressions), `20261213T020000Z` (corrected managed build), `20261213T030000Z` (control build), `20261213T040000Z` (MSVC 14.44 attempt), `20261213T050000Z` (MSVC 14.51 candidate) and `20261213T060000Z` (guest).

## Final outcome (after the owner reinstalled MSVC 14.51.36231)

**`DOTNET_RECOVERY3_R3A3_NATIVEAOT_LAUNCH_ACCEPTED` (Outcome A).**

- The owner reinstalled the MSVC 14.51.36231 toolset side by side.
- The corrected production candidate was built from `5fbd6e31` with `VCToolsVersion=14.51.36231`. No script was changed.
  - It passed the builder's launch-profile gate.
  - It passed the hosted suite with `-CandidateRoot`: **78 checks**, 0 failures. That adds candidate acceptance, six appended-marker ELF mutants and the qualification-manifest check to the 70 checks below.
- The one authorized QAC guest boot, on the unchanged R3A2 production kernel, **passed** (§H2).

The section below records the state before the toolset was reinstalled. It is kept as written, together with the 14.44 attempt.

## Outcome before the toolset reinstall

**`DOTNET_RECOVERY3_R3A3_BUILD_BLOCKED` (Outcome D).**

- **D: verified.** `D:\dev\guideXOSServer_DOTNET_SUPPORT` was fast-forwarded to GitHub's `409a9587` and is the development checkout. E: was not modified.
- **Cause proven.** The R3A production image ran Notes' in-image C154/C155/C156 proof suites on first launch. That happened because `build-c188-production-nativeaot.ps1` never passed `C166OrdinaryBuild`. The production arena is the intended `Primary64KiB` image-backed arena, and it is never collected. The C155 session suite alone allocates 35,544 bytes there, permanently.
- **Correction committed.** The builder now selects `C166OrdinaryBuild`, and a launch-profile gate runs after every build. The change passes 70 new hosted checks plus the four kernel suites, with the kernel and runtime unchanged.
- **No candidate could be built.** Since R3A, a Visual Studio update replaced MSVC 14.51.36231 with 14.52.37025. Every NativeAOT link now fails with `LIBCMT.lib(processor_features.obj) : error LNK2019: unresolved external symbol __imp_IsProcessorFeaturePresent`. A control build of the **unchanged R3A2 production profile** fails identically, so the failure comes from the toolchain, not from this change.
- **No guest was launched.** The guest attempt required every artifact gate to pass.

Nothing here is hardware-enforced protection. No CPL3 execution occurred.

## A. D: migration qualification

| Item | Value |
| --- | --- |
| Repository | `D:\dev\guideXOSServer_DOTNET_SUPPORT`, git dir `.git`, branch `dotnet-recovery2`, upstream `origin/dotnet-recovery2`, remote `git@github.com:guideX/guideXOS-Server.git` (SSH) |
| D: at start | `e085164e` (R3A closeout). Clean: no modified or untracked files, no stashes, no local-only commits. Ignored: `kernel/build/`, `third_party/mbedtls/`, `out/mbedtls-hosted/`, `out/dotnet/gc-feasibility-baseline/`, and R2B through R2 build outputs under `out/dotnet/c188-external-app-identity/` |
| GitHub | HTTPS `git ls-remote`: `refs/heads/dotnet-recovery2 = 409a95872897c146e02aabdf96edd85bce7c6f93` (R3A2) |
| E: (read-only) | `dotnet-recovery2` at `409a9587`, clean. It alone holds the R3A, R3A1 and R3A2 build and guest outputs, which were read from it and never written |
| Synchronization | `git fetch origin` over SSH hung (as recorded in R3A1 and R3A2) and was stopped. The branch was fetched from the same repository's HTTPS URL into `refs/remotes/origin/dotnet-recovery2`. The fetched tip equalled `409a9587` and descended from `e085164e`, so `git merge --ff-only` was used. Remote configuration was not changed. No reset, clean, rebase, stash or force was used |
| Result | D: = GitHub = E: = `409a9587` before any R3A3 change |

Build environment:

| Tool | Found |
| --- | --- |
| PowerShell | 7.7.1 |
| .NET SDK | 11.0.101 default (also 10.0.302, 10.0.400, 10.0.401). R3A used 10.0.404, which is no longer installed. The builders record but do not pin the SDK |
| ILCompiler / runtime pack | `Microsoft.DotNet.ILCompiler` and `runtime.win-x64.microsoft.dotnet.ilcompiler` 9.0.0 present (lock file `runtime-pack.lock.json`) |
| MSVC | **14.52.37025** (v145) and 14.44.35207 (v143). **14.51.36231, used by R33, R1, R2 and R3A, is gone** (§G) |
| Kernel tools | mingw64 g++, `mingw32-make`, nasm, readelf (`C:\mingw64\bin`); Mbed TLS at `third_party/mbedtls` |
| QAC / QEMU | `D:\dev\QAC\...\GuideXOS.QAC.Cli.exe` (rebuilt 2026-12-11, after R3A2); QEMU `C:\Program Files\qemu`; edk2 `33090CC0…` matches. Nothing was launched or reserved |

Retained inputs (hashes verified):

- R33 candidate `E:\CodexArtifacts\…\c188r33-settings-handoff\candidate-20261117T050157105Z-0fcf…`: ramdisk `055B9FDC…`, `BOOTX64.EFI` `D72A35DA…`, managed ELF `14C61298…`.
- R3A NativeAOT `recovery3-r3a-nativeaot-20261205T061012Z`: ELF `8E857254…`.
- R3A2 kernels: production `1252F46B…`, port `6D99879F…`, exception port `D290C28F…`.

## B. Historical candidate comparison (R33 vs R3A)

The runtime-pack manifests differ as follows (paths and hashes omitted):

| Field | R33 candidate (passes Notes) | R3A production (fails) |
| --- | --- | --- |
| Builder | R23-R30 diagnostic candidate chain on `v1.1_DOTNET_SUPPORT` | `build-c188-production-nativeaot.ps1` |
| `identity` | `…-c188r30-thread-attachment-trace-v1` | `…-persistent-composite-lifecycle-v1` |
| `c188r12r4r5GcOwnershipProof` | **true**, which defines `GUIDEXOS_NATIVEAOT_REAL_GC_ALLOCATION` | **false** |
| `allocationStrategy` | `experimental-nativeaot-workstation-gc-object-and-array-allocation-no-c188-arena` | `bounded-static-image-backed-no-collection` |
| `managedHeapConfiguration` / bytes | None / 0 | `Primary64KiB` / 65,536 |
| Diagnostic profiles | R21, R22, R23, R25 fail-fast origin, R28, R29, R30 thread-attachment trace | none |
| Managed `C155ManagedNotesSession` | **absent** (the R36 contract defect) | present |
| Managed `C166OrdinaryBuild` | present (`C166-ORDINARY-READY` in the ELF) | **absent** |
| Shared | persistent composite lifecycle, C160Composite, production selectors 4-8, ILCompiler 9.0.0, same stock `Runtime.WorkstationGC.lib` | same |

Serial evidence on the same kernel (`DECBDC02`, R3A1):

- **R33 control boot 6:** no `[NATIVEAOT-HEAP]` line. That is the real-GC path, which prints nothing.
- **R3A boot 5:** `[NATIVEAOT-HEAP] action=initialize … base=00000001002015E0 bytes=0000000000010000`. The pre-Notes preserve reported `allocation=0000000100204BF0`, so 13,840 bytes were already used when Notes started.

ELF markers (counts):

| Marker | R3A | R33 |
| --- | --- | --- |
| `C166-ORDINARY-READY` | 0 | 1 |
| `C155-SESSION-CORE`, `C155-REGRESSIONS`, `C156-REGRESSIONS` | 1 each | 0 |
| `C155-RESTORE-TEST`, `C156-MODIFIER-DECODE`, `C154-CLIPBOARD-CORE` | 2 each | 0 |

The two images differ in three independent ways: allocator, C155, and ordinary versus proof build. R33 is therefore not a drop-in production profile. Its real GC is a diagnostic proof profile that the production builder explicitly rejects (`'Proof-disabled production NativeAOT contains the isolated R5/R1 diagnostic profile.'`), and it lacks the C155 feature that the production kernel requires.

## C. Proven root cause

1. **The 64 KiB heap is the intended production policy, not a fallback.**
   - `build-runtime-pack.ps1` defaults `HeapConfiguration` to `Primary64KiB`. A `ValidateSet` limits it to six named sizes, so an unknown value cannot fall back silently.
   - The production builder deliberately passes no heap override and forbids the GC-ownership proof.
   - The same 64 KiB persistent arena carried the C188R12 series. In C188R12R3 the ordinary composite ran Notes plus a Settings attempt in a guest and left **5,752 bytes** free (base `0x1001F4600`, cursor `0x100202F88`).
   - C188R12R4R3 explicitly declined to enlarge the arena without a measured budget.
2. **The production builder omitted `C166OrdinaryBuild`.**
   - `build-c188-nativeaot-candidate.ps1` (the C188 guest-UI profile) sets it, with the comment: run guest UI without executing proof routines on first launch.
   - The C188 report says the same: Notes launches "without running the C155 proof suites on first launch".
   - The production builder, added in `5b023b39`, never had the switch.
3. **Without it, `ManagedNotes.cs` runs these on first launch:**
   - `RunC155SessionTests` → `GuideXosNotesReturnSessionC155Tests.Run` (31 cases);
   - `RunC155RestorationTests`;
   - `GuideXosInputTransportC156Tests` and `GuideXosNotesShortcutC156Tests`;
   - `GuideXosClipboardC154Tests`;
   - the C176/C177 `RunStress` suites.

   All are gated by `!HOSTLOGPROOF_C166_ORDINARY_BUILD`. They build `GuideXosTextArea(256, 32, 4, 32)` instances, maximum-length paths and decoded strings.
4. **Measured demand.** New hosted program `samples/host/NotesStartupBudgetR3A3` runs the real C155 suite in the production C160 feature set:
   - **35,544 bytes** on the first run and 35,448 on each repeat;
   - every run allocates again, and on a non-collecting arena all of it stays.

   That alone exceeds half of the 51,696 bytes left at Notes entry in the R3A guest, and it is about six times the ordinary profile's measured headroom.
5. **The observed fault.**
   - The R3A1 attempt-5 stack shows `RhpNewArray` → `guideXosFailFast(6)`, which is the runtime contract for arena exhaustion: the allocation context cannot satisfy the request and there is no collection.
   - It was called from `Encoding.GetString` in `GuideXosNotesReturnSessionC155Tests.RunCaptureCases`, the second of the suite's three case groups.
   - So the arena was exhausted inside a development-only proof suite that the production image should not have contained.
   - The boot-stack overflow fixed in R3A2 is not needed to explain it. The managed image's own arena accounting is sufficient. Its absence was not re-tested in a guest (§H).

## D. Implementation (commit `a157047f`)

- **`scripts/dotnet/build-c188-production-nativeaot.ps1`: `C166OrdinaryBuild = $true`.** This one switch is the correction. Unchanged:
  - the heap (`Primary64KiB`), persistent lifecycle and allocation mode;
  - the runtime pack and its sources;
  - the C155 session feature (it stays on, matching the kernel's `GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION`);
  - production selectors 4-8, dispatch, the TLS/GS bridge and the kernel.

  The ordinary define is confined to `ManagedNotes.cs`. It removes only the proof-suite calls and adds the `C166-ORDINARY-READY` marker.
- **`scripts/dotnet/c188-production-profile-gate.ps1`**, enforced by the builder after every build. It:
  - requires `C166-ORDINARY-READY` and `C155-SESSION-ARMED` (the kernel's C155 contract) in the ELF;
  - rejects six proof-suite markers;
  - requires a persistent-lifecycle, allocating, `Primary64KiB` / 65,536-byte, `bounded-static-image-backed-no-collection` runtime pack with the production identity and no GC-ownership proof.

  The qualification manifest now records these fields.
- **Rejected alternatives.**
  - *Enlarge the arena.* Not demonstrated. It would only hide proof code in production.
  - *Promote real GC.* Forbidden by the production builder and an architectural decision of its own (§I).
  - *Reuse the R33 image.* It is a diagnostic profile and lacks C155.

## E. Hosted tests

| Suite | Result |
| --- | --- |
| New `scripts/test-dotnet-nativeaot-launch-profile.ps1` | `DOTNET_NATIVEAOT_LAUNCH_PROFILE_HOSTED=PASS total_checks=70 failures=0` |
| `scripts/dotnet/test-c188r11-runtime-lifecycle.ps1` (pattern-tests the production builder) | `cases=7 result=PASS` |
| `test-amd64-privilege-foundation.ps1` (R1) | `PASS total_checks=475`: logic 388, script 87. R3A2 reported 466; the extra 9 script checks come from also supplying the R1 diagnostic build |
| `test-amd64-exception-entry.ps1` (R2) | `PASS total_checks=4412`, identical to R3A2 |
| `test-dotnet-task-memory.ps1` | `PASS total_checks=2834`, identical to R3A2 |
| `test-dotnet-vm-commit-stack.ps1` | `PASS total_checks=84`, identical to R3A2 |

What the new suite covers:

- **A. Builder.** The new builder selects the ordinary C160 profile with C155 and the enforced gate. The `409a9587` builder is rejected. Six builder mutants are killed: drop C166, disable C155, 8 MiB heap, GC proof, non-persistent lifecycle, gate bypass. The production and C188 candidate builders agree on all 13 production switches.
- **B. Contract.** Kernel `GXOS_NATIVEAOT_C155…C163` features equal the managed C155-C163 switches, and the kernel has no proof-control dependency.
- **C. Source gating.** A preprocessor evaluator over `ManagedNotes.cs` and `ManagedNotesC155.cs`, with every other symbol on (conservative), shows:
  - all 7 proof-suite call sites are compiled out under the ordinary build and compiled in without it;
  - the `C155-SESSION-ARMED` path stays compiled in;
  - the define maps through the csproj and the shared builder.
- **D. Gate.**
  - The R3A ELF (`8E857254`) is rejected for the missing ordinary marker and all six proof markers. Its runtime pack passes, which confirms the arena profile was right.
  - The R33 ELF (`14C61298`) is rejected for GC-ownership proof, no `Primary64KiB` and no C155 arming.
  - Six manifest mutants are rejected: 4 KiB, byte drift, non-persistent, collecting, non-allocating, foreign identity.
  - With `-CandidateRoot`, the suite also accepts a new build and kills appended-marker ELF mutants. **Not exercised: no candidate exists.**
- **E. Budget.** The measured 35,544 B with the arithmetic in §C.
- **F. Provenance.**
  - `tools/dotnet/runtime-pack`, `kernel`, `runtime` and `guideXOSBootLoader` are unchanged since `409a9587`.
  - The reason-6 fail-fast sites (7) are unchanged.
  - The persistent `[NATIVEAOT-HEAP]` initialize-once logic is intact.

Regression suite inputs and differences from R3A2:

- **Inputs.** The suites ran against the R3A2 build outputs on E:, whose hashes are verified in §A. The kernel sources are byte-identical, so these outputs are the kernel under test.
- **Paths that had to match R3A2.**
  - The R2 and task-memory suites compare against the sibling `guideXOSServer_CPU_IMPROVEMENTS` checkout. The D: sibling has moved to `da9cad3d`, and there `arch/interrupt_stacks.h` no longer matches, so the first R2 run reported 1 script failure. The re-run used R3A2's comparison basis, `E:\dev\guideXOSServer_CPU_IMPROVEMENTS` (`0db53f2c`) and `E:\dev\guideXOSServer`, read-only.
  - The first task-memory run passed `-ExpectedChangedObjects` through `pwsh -File`, which delivers it as one joined string. The re-run passed an array.
- **Exit codes.**
  - The task-memory wrapper exited 1 although the suite printed PASS with 0 script failures. `$LASTEXITCODE` was left over from its last (killed) mutant; the script exits 1 only on failure.
  - The R2 mutant `asm:pf-without-error-word` prints `crashed or did not build`, exactly as in R3A2, and counts as killed.

No regression test was weakened.

## F. Production compatibility

- **Kernel.** No kernel, runtime, runtime-pack or bootloader file changed (suite F). R1 GDT/TSS, R2 exception entry, R3A frame ownership, the R3A1 window, the R3A2 VM scratch fix, the 1 MiB boot stack and the boot-stack report are all untouched. The R3A2 kernels `1252F46B`, `6D99879F` and `D290C28F` remain the current kernel identities. None was rebuilt.
- **Managed source.** No managed source changed. Only the production build selection changed, to the profile that C188 already used for guest UI.

## G. Fresh managed build (blocked)

| Build | Root (`out/dotnet/c188-external-app-identity/`, not committed) | Result |
| --- | --- | --- |
| Corrected production, from `a157047f` | `recovery3-r3a3-nativeaot-20261213T020000Z` | **FAIL at link**, no ELF. Log `nativeaot/artifacts/build-native-hostlog.log` SHA-256 prefix `C60ED5E1` |
| Control: R3A2 builder (`409a9587`, no C166) run with today's toolchain from a temporary untracked copy, deleted afterwards | `recovery3-r3a3-control-r3a2profile-20261213T030000Z` | **FAIL, identical error**, no ELF. Log prefix `56C43515` |

Both fail with: `LIBCMT.lib(processor_features.obj) : error LNK2019: unresolved external symbol __imp_IsProcessorFeaturePresent referenced in function __processor_features_init`, followed by `LNK1120`.

What the logs and archives show:

- **Toolchain change.**
  - Both builds used MSVC **14.52.37025** and SDK 11.0.101.
  - R3A (Dec 5) used **14.51.36231** and SDK 10.0.404, as did the R33, R1 and R2 images.
  - Visual Studio was updated (installation source 18.11 → 18.12), and 14.51.36231 is no longer installed.
- **How LIBCMT gets pulled in.**
  - The freestanding link uses `/NODEFAULTLIB:kernel32.lib` (and other Win32 libraries) with `/SUBSYSTEM:NATIVE`.
  - `Runtime.WorkstationGC.lib`, `Runtime.VxsortEnabled.lib` and `System.IO.Compression.Native.Aot.lib` reference `__isa_available`.
  - In 14.52, LIBCMT satisfies that through `processor_features.obj` (`__processor_features_init`), which imports kernel32's `IsProcessorFeaturePresent`.
  - No project object references `__processor_features_*` directly.

The fix is a toolchain decision for the owner, so it was not made here. Options:

1. Reinstall the MSVC 14.51.36231 toolset side by side and build with it. This restores the qualified toolchain exactly.
2. Build with the installed 14.44.35207 (v143). **Tried at the owner's request; it fails worse** (below).
3. Supply the CPU-feature symbols in the guideXOS runtime support. That is a runtime change that needs its own review.

**MSVC 14.44.35207 attempt** (`recovery3-r3a3-nativeaot-msvc1444-20261213T040000Z`, from `56efca6b`):

- **Method.** `VCToolsVersion=14.44.35207` was set in the environment, which `vcvars.bat` honors. No script was changed. The log confirms `MSVC\14.44.35207` for `cl.exe` and `link.exe`.
- **Result.** It fails at link with `LNK1120: 6 unresolved externals`. All six come from `LIBCMT.lib(gs_report.obj)` (`__report_gsfailure`, `capture_current_context`, `__raise_securityfailure`): `__imp_IsProcessorFeaturePresent`, `__imp_RtlCaptureContext`, `__imp_RtlLookupFunctionEntry`, `__imp_SetUnhandledExceptionFilter`, `__imp_TerminateProcess` and `__imp_UnhandledExceptionFilter`.
- **Conclusion.** The older CRT's `/GS` failure handler needs Win32 imports that the freestanding link excludes, so 14.44 is further from the qualified toolchain than 14.52. Only 14.51.36231 is known to link this image without source changes.

Because no ELF exists, there is no map, ELF SHA-256 or selector inventory, and no ramdisk was staged. The R33 and R3A candidates are unchanged.

## H. Guest result

**Not run.** The single authorized attempt required all offline and artifact gates to pass, and the build gate failed. QAC was not contacted: no reservation, no QEMU, nothing to release.

These questions remain open:

- whether 64 KiB holds the ordinary Notes startup on the current source;
- whether the boot-stack fix changes the R3A image's behavior.

The planned run is ready: R3A2 production kernel `1252F46B`, `BOOTX64.EFI` `D72A35DA`, and the R33 ramdisk with only `/APPS/GXOSAPP.ELF` replaced, without the firmware-written `NvVars`. It requires `[PRIV] foundation=valid`, `[NATIVEAOT-HEAP] action=initialize`, the Notes `[C150-SURFACE]`, `C166-ORDINARY-READY app=ManagedNotes render=PASS`, `[BOOT-STACK] result=PASS` and the main loop, with 45 s of stability. An allocator failure would show as a deadline timeout whose captured RIP lies in `guideXosFailFast`; a kernel fault would show as a `[CPU-FATAL]`, `[PageFault]` or `[GPF]` marker.

## G2. Fresh managed build (MSVC 14.51.36231)

| Item | Value |
| --- | --- |
| Build root | `out/dotnet/c188-external-app-identity/recovery3-r3a3-nativeaot-msvc1451-20261213T050000Z` (not committed) |
| Revision | `5fbd6e31` (fix `a157047f` plus report commits), clean tree |
| Command | `VCToolsVersion=14.51.36231 pwsh -NoProfile -File scripts/dotnet/build-c188-production-nativeaot.ps1 -BuildRoot <root>` |
| Toolchain | MSVC 14.51.36231 for `cl.exe` and `link.exe` (confirmed in the log); SDK 11.0.101; ILCompiler and runtime pack 9.0.0 |
| Builder result | `C188_PRODUCTION_NATIVEAOT=PASS`, with the launch-profile gate enforced |
| NativeAOT ELF SHA-256 | `81003AA41362AC3A51330E785E1CB7BC8C5AC1BB33C113601A9FB3CD21528E79` |
| ELF | ELF64 x86-64, entry `0x1000FC2B0`, 7 LOAD segments; RW segment at `0x1001E6000`, memsz `0x4B768` |
| Runtime pack | `persistent-composite-lifecycle-v1`, `Primary64KiB` / 65,536, `bounded-static-image-backed-no-collection`, persistent lifecycle, no GC-ownership proof |
| Selectors | production 4-8; no CounterApp descriptor; no C188 selector route |
| ELF markers | `C166-ORDINARY-READY` 1, `C155-SESSION-ARMED` 2, all six proof-suite markers 0, `C188R7`/`C188R11`/`CounterApp` 0 |
| Versus R3A (`8E857254`) | Same runtime pack profile. Differs only by the ordinary build (proof suites gone, readiness marker present) and the toolchain/revision |
| Versus R33 (`14C61298`) | No real-GC diagnostic runtime, no R2x/R30 instrumentation, C155 arming present |

**Ramdisk staging** (`recovery3-r3a3-guest-production-20261213T060000Z`):

- Fresh copies were made of the R33 `BOOTX64.EFI` (`D72A35DA…`), the R3A2 production kernel (`1252F46B…`) and the R33 ramdisk (`055B9FDC…`), all hash-verified. No `NvVars` was copied.
- `stage-c188-ramdisk.ps1` replaced only `/APPS/GXOSAPP.ELF`: `C188_RAMDISK_STAGE=PASS`, 185 other files preserved, `changedOtherFiles=0`.
- The staged ramdisk is `423B6D96A2EE6CF0D1530C81556C49DBCB4AB8B08368181DBD70CF0313CF744D`.
- The retained R33 ramdisk still hashes `055B9FDC…`.

## H2. Guest result

| Item | Value |
| --- | --- |
| Directory | `out/dotnet/c188-external-app-identity/recovery3-r3a3-guest-production-20261213T060000Z` (not committed) |
| Pre-launch QAC | Coordinator online (2.0.0, PID 24008); QEMU 0 (0 foreign); reservations 0; managed sessions 0; queued 0 |
| Runner | `run-recovery3-qac-guest.py`, label `R3A3-PRODUCTION-ORDINARY-NATIVEAOT`; TCG `pc`, 1 vCPU, 1 GiB; edk2 `33090CC0…`; paused start with QMP/QAC admission; 420 s deadline; 45 s stability |
| Result | **`RECOVERY3_QAC_GUEST=PASS … released=True`**, `failure=null`, 23:42:07–23:43:14 UTC |
| Serial SHA-256 prefix | `CA36BFD6` |

Serial evidence:

- `[PRIV] foundation=valid cpu=0 gdt=7 tr=0x0028 …`
- `[NATIVEAOT-HEAP] action=initialize count=…01 base=00000001001E9580 bytes=…10000`. The arena is used once; the pre-Notes preserve shows `allocation=00000001001ECB88`, which is 13,832 bytes.
- `C150-APP-INSTANCE id=4 generation=1`
- `[C150-SURFACE] action=create appId=com.guidexos.apps.managed.notes … window=000003E8 result=PASS`
- `C166-ORDINARY-READY app=ManagedNotes render=PASS`
- `[C102-LAUNCH-RETURN] status=00000000`, `[APPMODEL-MANAGED-RESULT] … status=success result=PASS`
- `[C151-NOTES-LAUNCH]` and `[C152-NOTES-LAUNCH] … result=PASS`
- `[BOOT-STACK] result=PASS size=0x100000 peak-used=0x32F0 headroom=0xFCD10 exhausted=no`
- `[KERNEL] Entering main loop (waiting for input)...`, then 45 s stable

What did not appear:

- no `[CPU-FATAL]`, `[PageFault]`, `[GPF]` or `[PRIV]` failure;
- no fail-fast (the runner would have timed out);
- no CPU reset after `[KERNEL]`;
- no proof-suite output (`C155-SESSION-CORE`, `C155-REGRESSIONS`, `C156-REGRESSIONS` were forbidden markers);
- no `[TASK-MEMORY]` or `[EXC]`.

Final QAC state: QEMU 0, reservations 0, managed sessions 0. No other project's guest was involved. No R33 control boot was needed, and there was no retry.

What this does and does not show:

- **Shown.** The corrected production image completes Notes startup and render on the R3A2 kernel, and the kernel reaches its main loop.
- **Not shown.** Notes' C155 return-session path ran only as far as startup; no Settings round trip was driven. Nothing here qualifies input handling, other applications or the Settings factory.
- **Arena usage.** The arena cursor after Notes is not printed, because no later `preserve` marker occurred in this boot, so the remaining headroom is not measured.

## I. Residual risks

1. **The 64 KiB arena is tight.**
   - The C188R12R3 evidence left 5,752 bytes after Notes plus a Settings attempt, and that was on an older source.
   - The ordinary build fixes the proof-suite leak. Whether the current Notes ordinary startup fits is unverified until a guest runs.
   - The arena never collects, so long sessions or Settings can still exhaust it. That needs either a measured `Primary*` budget or a production real-GC design, both outside R3A3.
2. **Real GC is still a diagnostic profile.** R33's collecting allocator carries R25/R28/R29/R30 instrumentation and is rejected by the production builder. Promoting it is an architectural decision.
3. **Toolchain drift.**
   - The runtime-pack lock pins SDK 10.0.301 and ILCompiler 9.0.0, but neither the MSVC toolset nor the SDK is pinned or enforced.
   - A Visual Studio update broke every NativeAOT build silently. The builders should record and require the MSVC toolset version.
4. **Inherited from R3A2.**
   - 29 kernel frames exceed 4 KiB, up to about 268 KiB in the Navigator smoke and probe paths.
   - There is no boot-stack guard page.
   - Thread stacks were not audited against those frames.
5. **No managed application was guest-qualified in R3A3.** Nothing here qualifies Notes, other applications or the Settings factory.

## J. Git synchronization

- Implementation commit: `a157047f3ef874b851b2e20fd4c6328b7dc913ed`, parent `409a9587`. This report follows it in its own commit.
- `git diff --check` was clean. No `out/` artifacts, kernels, images or secrets were committed. Generated `bin/` and `obj/` directories from the hosted program were removed, and the suite now builds it under `out/`.
- No reset, clean, rebase, stash, force or branch switch was used. E: was not modified. `v1.1_DOTNET_SUPPORT`, Main and CPU Improvements were not touched.
- Push: see the task closeout. SSH from Claude's terminal has hung in R3A, R3A1, R3A2 and again here.

## K. R3B readiness

Items 2 and 3 below were met after the toolset reinstall (§G2, §H2). Item 1 is met once the closeout commit is pushed. The builders still do not pin the MSVC toolset (§I.3); pinning it is recommended before R3B builds.

R3B (protected-task lifecycle) should not start until:

1. these commits are on GitHub;
2. a managed candidate builds on a qualified toolchain (§G);
3. the one authorized guest run shows the R3A2 kernel completing Notes with the corrected image (§H).

R3B itself still needs:

- one execution configuration that integrates the memory-owner and exception-entry ports;
- RSP0 transition-stack ownership;
- task lifecycle and exit;
- FS/GS restoration;
- Windows x64 register preservation across switches;
- live CR3 switching and teardown;
- real CPL3 entry with fault containment;
- kernel and thread-stack guard pages;
- independent NativeAOT runtime instances.
