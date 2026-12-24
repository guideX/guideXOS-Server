# CPU Improvements — CPU7D5 Native ELF Runtime Admission

- Date: 2026-12-24 (Pacific)
- Branch: `CPU_IMPROVEMENTS`, workspace `D:\dev\guideXOSServer_CPU_IMPROVEMENTS`
- Implementation commit: `07b34577` (CPU7D5: bind Native ELF runtime admission to the inspected bytes)
- Evidence: `E:\CodexArtifacts\CPU7D5-20261224`
- Result: **Outcome B — `NATIVE_ELF_RUNTIME_ADMISSION_PARTIAL`** (see Outcome)

**What changed.** CPU7D4 inspected Native ELF packages at build time, but two release profiles would still launch any package found under `/Apps`. Now the build writes its inspection results into the kernel image, and the kernel launches an ELF only if the exact bytes it is about to run match a passing record. Anything else is refused with a logged reason, and the desktop keeps running.

**Not claimed:**

- The inspector does not prove arbitrary x86-64 code safe. Its assumptions A1–A4 (CPU7D4 §4.4) still apply. It does not bound total stack use or recursion, and it does not detect hangs or privileged memory writes.
- Admitted apps still run in ring 0. Admission is not isolation.
- The admission table is not a signature. It is as trustworthy as the kernel image that contains it (§3).

## 1. Starting state

- **D: checkout (canonical):** `CPU_IMPROVEMENTS` at `b33097c4`, clean index and worktree, empty stash, no local-only commits. GitHub reported `b33097c4` for the branch (HTTPS `ls-remote`) and `798ba6aa` for `main`.
- **CPU7D4 checkpoints:** `6e04829b` (implementation) is an ancestor of `b33097c4` (report). Both match what the CPU7D4 report describes.
- **E: checkout (frozen backup):** `0db53f2c`, clean. Not modified.
- **Protected evidence:** 86 files hashed before any guest ran: the CPU7D4 protected list (69/69 match its record), plus the CPU7D4 lane ISOs, kernels and `identities.json`.
- **QAC:** online, 0 QEMU processes, 0 managed sessions. Other workstreams were compiling on the same machine throughout.

## 2. Runtime admission before this change

Every route from disk to execution in the kernel goes through one function chain:

`discover` → `parse_package` (reads `app.json`) → `launch` → `run_package` → `load_image` (reads the ELF, copies and rebases segments) → `acquire_runtime_stack` → `gxos_native_call_on_stack`.

The callers of `launch` are the desktop/Start-menu dispatcher, the F12 PacMan shortcut (same dispatcher), and the opt-in audio proof build.

| Requirement | Development | ServerV03PacManOnly | ServerV03PublicPreviewPacManOnly |
|---|---|---|---|
| Valid manifest | parsed only | parsed only | exact pinned SHA-256 |
| Authenticated source | none | none | hashes pinned in the kernel, read-only boot ramdisk |
| Recorded inspection result | none | none | none (pin was inspected at build time) |
| Hash of the loaded ELF | none | none | yes, from a retained buffer |
| Active runtime stack guard | yes | yes | yes |

Two facts made the first two profiles unsafe:

- **Edits after the build.** Changing `/Apps/<App>/…` on the ESP or in the ISO's ramdisk was enough to run an uninspected ELF. DeveloperStudio, which fails the gate, ran with no check at all.
- **Many separate reads.** Outside the preview profile, `load_image` reopened the file by path for the ELF header, for each program header (twice) and for each segment chunk. A hash check added beside those reads would not have covered the bytes that ran.

**Other Native ELF code, not on this path:**

- **CPU7D3/CPU7D4 stack diagnostics** (opt-in lanes) use the same trampoline, but only with entry points linked into the kernel. They load no ELF. A wiring test checks this.
- **The Windows-hosted executor** (`native_elf_executor.cpp`) is compiled only by `build-native-experimental.bat`. It runs in a Windows process, not on the guarded kernel stack, and makes no CPU7D4 claim. It is unchanged.

## 3. Trust root and binding

**The trust root is the kernel image.** The build inspects each package it is about to ship and compiles the results into `kernel.elf` as an admission table. This extends the mechanism the public-preview profile already used (S22R18: hashes pinned in the kernel). There is no new signing system and no public ABI change.

| Link | How it is bound |
|---|---|
| Inspected ELF → record | The gate hashes the same byte array it analyzes; that hash goes into the record. |
| Record → trusted source | The record is part of `kernel.elf`. Nothing on the package volume can add, replace or relax one. |
| Record → this kernel | `build.ps1` checks that the linked kernel contains exactly the table it generated, once. |
| Record → staged files | `build.ps1` checks the staged ELF and manifest against the record. |
| Record → loaded bytes | The kernel reads the ELF once into a buffer, hashes the buffer, and loads only from it. |
| Record → parsed metadata | The manifest hash is taken over the buffer that `parse_package` parses, so permissions and paths are bound too. |

**What protects the trust root, by profile:**

| Profile | Protection of `kernel.elf` |
|---|---|
| Development | Whoever controls the boot media. The table is a trusted build-time record of locally built packages, not a signature. |
| ServerV03PacManOnly | Same. |
| ServerV03PublicPreviewPacManOnly | Same, plus the existing hash pins and read-only-ramdisk checks, which still apply in full. |

The bootloader does not verify the kernel, and the release-signing scripts in the repository are test fixtures with synthetic keys. So someone who can replace `kernel.elf` can replace the table, and also the code that checks it. **The table has exactly the integrity of the code that enforces it**; no record checked by this kernel could be stronger than that. Closing this needs a verified boot chain (§11).

**Reading once.** `read_executable_snapshot` opens the file once, requires the recorded size (at most 16 MiB), and fills a heap buffer. `load_image` has no file access left; a wiring test enforces that. The buffer is freed as soon as the image is built, except in the preview profile, which re-hashes it just before entry as before.

## 4. Inspection record

The layout is in `kernel/core/include/kernel/native_elf_admission.h`; the writer is `scripts/native-elf-admission.psm1`. It is a 64-byte header and up to 16 fixed 512-byte records, and it is internal to the kernel build.

| Field | Use at launch |
|---|---|
| Format, header, record and policy versions (all 1) | must match exactly |
| Inspector version (`Inspector.Version` = 1) | must equal the kernel's `kInspectorVersion` |
| Release profile | a preview kernel accepts only a preview table, and the reverse |
| Guard bytes, max-gap limit, exception-frame allowance (16,384 / 15,360 / 192) | must equal the running kernel's own constants |
| Result, finding count, observed max gap | must agree with each other; only "compatible" is admitted |
| ELF size and SHA-256 | must match the retained buffer |
| Manifest size and SHA-256 | must match the parsed manifest |
| Package id, directory, executable path | must all match the discovered package |
| Inspector source SHA-256, disassembler identity SHA-256 | recorded for audit; not checked at launch |

**Parsing is strict.** Fixed offsets leave no room for duplicate or ambiguous fields. Reserved bytes and string padding must be zero, strings must be printable ASCII, and sizes must add up. One malformed record, or two records claiming the same id or directory, rejects the whole table.

**A kernel built without a table** (plain `make`) links an empty one and refuses every Native ELF. `scripts/new-native-elf-admission-table.ps1` inspects local packages and generates a table for that case. It has no option to admit a package that fails.

## 5. Refusals

Every refusal logs the package, directory and reason, and nothing runs:

```
[CPU7D5] admission decision=REFUSE package=<id> directory=<dir> reason=<reason> fallback=none
[NATIVE-ELF] … launch FAIL=admission-refused policy=fail-closed fallback=none
```

**Reasons:** `admission-table-malformed`, `admission-table-profile-mismatch`, `inspection-record-missing`, `package-identity-mismatch`, `record-version-unsupported`, `inspector-version-unsupported`, `stack-policy-mismatch`, `stack-guard-incompatible`, `manifest-hash-mismatch`, `elf-size-mismatch`, `elf-read-failed-or-size-changed`, `elf-hash-mismatch`, `preview-policy-rejected`.

**DeveloperStudio.** Its record says *incompatible* (max gap 86,912 against 15,360; 23 findings), so the kernel refuses it before opening the ELF. There is no exception and no unguarded mode. The Development package contract still stages it. Running it again needs a compatible build that passes the inspector. See §8 for how this was tested, because the Development profile cannot currently be built.

**Guard planning or activation failure.** Unchanged from CPU7D4: after admission, `acquire_runtime_stack` accepts only a guarded lease, otherwise the launch is refused with `runtime-stack-guard-unavailable`.

## 6. Hosted tests

All runners ran against `07b34577`: **20 of 20 exit 0** (`hosted\commit-07b34577`).

`scripts/test-native-elf-admission.ps1` compiles the production parser, and the production loader text extracted verbatim from `native_elf_baremetal.cpp`, against a file system that can change between reads.

- 511 production-logic checks and 32 script and wiring checks, 0 failures.
- **32 of 32 mutations rejected**, each by a failing check. None failed to compile.
- Covered: valid admission; changed ELF; changed manifest; both changed; missing, malformed, truncated and unsupported records; unknown inspector; stricter policy; wrong package id, directory or path; duplicate records; profile mismatch; hash provider failure; short reads; a file that changes after the hash; the PacMan hash preserved from staging to load; DeveloperStudio refused; no entry without admission.
- Missing tooling fails the build in the CPU7D4 gate, which its own runner still covers.
- Not covered by this runner: signature checks. No profile has a package signature to require.

**Regressions:** CPU7D4 stack gate 98 checks and 19/19 mutations; page editor 34/34; guard pages 25/25; rebase 11/11; security policy PASS; release build integrity 37 assertions; all CPU1–CPU7D3 runners PASS.

## 7. TCG guests

Every guest had a unique `gxos-cpu7d5-…` name, a hard-deadline watchdog, and read-only media. Every guest ended with no owned process left, no forced kill, and an unchanged ISO.

| Run | Media | Result |
|---|---|---|
| `tcg1-stock-pacman` | stock | `decision=ADMIT`, logged hash `eeb544bb…`; launch, input, clean exit, guarded stack released |
| `tcg2-elf-changed` | one ELF byte changed | refused twice: `elf-hash-mismatch` |
| `tcg3-elf-manifest-changed` | ELF and manifest changed | refused twice: `manifest-hash-mismatch` |
| `tcg4-record-missing` | record renamed in the kernel's table | refused twice: `inspection-record-missing` |
| `tcg5-inspector-version` | inspector version set to 2 | refused twice: `inspector-version-unsupported` |
| `tcg6-record-hash` | recorded hash changed | refused twice: `elf-hash-mismatch` |
| `tcg7-planfail` | `RUNTIME_STACK_DIAGNOSTIC=5` | admitted, then refused twice: `runtime-stack-guard-unavailable … fallback=none` |
| `tcg8-developerstudio` | DeveloperStudio test image | refused twice: `stack-guard-incompatible`; PacMan then launched and exited cleanly in the same boot |

In every refusal the heartbeat continued, the desktop accepted a second launch attempt, and nothing was run. The tampered ISOs are byte patches of the stock ISO (`tampered\*.iso.json` lists each edit), applied to every copy of the file on the media.

Guard *activation* failure is covered by hosted tests only. The guest run covers *planning* failure.

## 8. DeveloperStudio and the Development profile

**The Development profile cannot currently be built with any DeveloperStudio package in the repository.** None of the causes come from CPU7D5:

| Package | What stops the build |
|---|---|
| Committed (ELF `f07270ea…`, 1,104,652 bytes) | Phase 25 sign-off check: not the signed-off pair (lane `development`) |
| Signed-off pair, from history at `ab9cb7df` (ELF `5343f5df…`, 1,015,064 bytes) | Its manifest requires Server 0.5.0 or later; the release target is 0.3.0 (lane `development-signed`) |

The signed-off ELF would also fail later. The inspector gives it a max gap of 319,712 bytes and 31 findings (`survey\signed-studio-gate`). Four of those concern loader rebasing, and CPU7D4's Development exception accepts only frame-size findings. CPU7D4's report described the committed ELF as the pinned one; that was wrong, and its 86,912-byte figure is for the committed file.

These checks were left alone: which DeveloperStudio to accept is the owner's decision. To test the refusal in a real kernel, `tools\build-studio-image.ps1` composes a **test image**, not a release build. It combines a kernel built with `make` and `scripts/new-native-elf-admission-table.ps1`, the stock lane's bootloader and PacMan, and the committed DeveloperStudio. It exercises the Development admission table and the real kernel, but not the Development path through `build.ps1`.

The refusal reason appears in the serial log only. The desktop shows no message to the user.

## 9. WHPX guests and regressions

| Run | Lane | Result |
|---|---|---|
| `whpx1-stock-relaunch` | stock | Two launches, both `ADMIT` at `eeb544bb…`; 13 and 8 input events, 148 and 46 frames; both exited with `fault=none` and `lifecycle PASS`; stack slot reused |
| `whpx2-cpl3` | CPL3 | `[CPL3] status=passed cycles=3`; PacMan then admitted and exited cleanly |
| `whpx3-preview` | public preview | existing hash and read-only-ramdisk checks pass, then `ADMIT`; launch, input, clean exit |
| `tcg9-rs-lifecycle` | `RUNTIME_STACK_DIAGNOSTIC=1` | CPU7D3 lifecycle passed: 4 cycles, 1 recovered fault |
| `tcg10-rs-overflow` | `=2` | runtime-stack guard hit through `#DF`, halted as designed, canaries intact |
| `tcg11-rs-ifmatrix` | `=4` | all 6 IF/DF recovery cases passed |
| `tcg12-guard-overflow` | `GUARD_PAGE_DIAGNOSTIC=1` | CPU7D2 lifecycle-stack guard hit, halted as designed |

Intentional faults ran on TCG only.

**QAC classifier:** `Get-QacS22R10GuestResult` returned:

- `whpx1-stock-relaunch`: `INCOMPLETE`, "No existing PacMan gameplay PASS/FAIL marker was observed."
- `whpx3-preview`: `PASS`, "Existing PacMan guest PASS marker observed live." The marker comes from existing preview-profile code that CPU7D5 does not touch.
- `whpx2-cpl3`: `INCOMPLETE`, same reason as the stock run.
 The classifier was not changed and no marker was added. The gameplay and lifecycle results above rest on the kernel's own log lines and the screenshots.

**QAC incidents:**

- After `tcg3`, the coordinator reported "Reservation recovery is required; journal state is not authoritative" and stopped admitting guests. Two of my runs were turned away without starting (`guest-not-admitted\`). From its source, the likely cause is one failed save of its journal; that was not confirmed. The owner restarted QAC and the runs were repeated.
- Several times another workstream's QEMU was running when a guest was due to start. The runner declined to start and waited.

## 10. Artifacts

Lanes were built from `07b34577` in clean clones. All but `studio-test-image` used `create-release-iso.ps1 -RequireCleanWorktree`.

| Lane | Variant | kernel.elf SHA-256 | ISO SHA-256 | Admission table SHA-256 |
|---|---|---|---|---|
| stock | PacManOnly | `3afd9966b8f5a92bdd0b9bbaa8a2559a12edf32b0772408831c91da4e0c325ad` | `b546ceb09c5f2ab1e4ad6c5bf3aba06698770a1044364d7bd73c6fb5b81c839e` | `92b4b0a1994390ffe8c264ff15b5eff6167fd580f12ce9caa13cb1c3ae800d21` |
| preview | PublicPreview | `8694789174729637655101754e401ff9addaa09625c82594a4c7cd8a6ee29792` | `fd7e8939b7194c43a8003e14c45da70ecb895dac7f75e5b61bc0621105f299a7` | `6507833265d6cfdc5bd1cb6cc481f6053f7482d0c0088c221483c50f60c164fd` |
| rs-planfail | RUNTIME_STACK=5 | `c3ce0e2564adaa612e0a5bb177a4a8e823481dd9933cfd0eb3a2b78d067e7c6b` | `0ad077b8a475299ea6360320c44c3a4cd6a5874ea23116e1dacd2f8e237a43d7` | `92b4b0a1994390ffe8c264ff15b5eff6167fd580f12ce9caa13cb1c3ae800d21` |
| rs-lifecycle | RUNTIME_STACK=1 | `71184905e1911ca78deb577ee28d03fbbe802784d55df4e065f6c73229133a62` | `72f7970acd7c22ddbba01a2079455c5971d51f068d468a3e83f30242123cebfd` | `92b4b0a1994390ffe8c264ff15b5eff6167fd580f12ce9caa13cb1c3ae800d21` |
| rs-overflow | RUNTIME_STACK=2 | `8cbc219d7aafa711cb6d6b96e565dc5d89b8d882459cebbc31df19780c883e0f` | `8693626a0030ef89cc3cb8a28ad6cb69e5074301044bf9787071243398e938fb` | `92b4b0a1994390ffe8c264ff15b5eff6167fd580f12ce9caa13cb1c3ae800d21` |
| rs-ifmatrix | RUNTIME_STACK=4 | `8636686221a9bb541a2d309904e48322b4e0c89ee10a9d7740ee6e86a280c1bb` | `737cc4ffa5a8d7dd98220b482f67a071511284c44e5de0969802e9565e0ce945` | `92b4b0a1994390ffe8c264ff15b5eff6167fd580f12ce9caa13cb1c3ae800d21` |
| guard-overflow | GUARD_PAGE=1 | `4afbe657f2ca31466a9c7ab6fd360524c6e301167a37ae9a90ead7dcdd7d0ab4` | `034ab8499a9ceef3df3edb701a19019a0894fa4b22580fbdab8b1a9792150e4b` | `92b4b0a1994390ffe8c264ff15b5eff6167fd580f12ce9caa13cb1c3ae800d21` |
| cpl3 | probe+inventory+CPL3 | `c39f0ce97502d24bd8bed77bd2d26775fc315670896a5b3e5aab3c9bff519678` | `9453548f7d625fb849ba7cefdcb4257c91b125ab71dd9480090e7850c4242d54` | `92b4b0a1994390ffe8c264ff15b5eff6167fd580f12ce9caa13cb1c3ae800d21` |
| studio-test-image | Development table, test image | `d22ff27f6aa8c4b7e26309379175b2e6e9a6978ff5608b33b2c011513f48fe80` | `fd07b66ac480dcceeff7f08ded2965341bb58f1cdd0aedc2e553a013b3a0884f` | `f0be7a2202671fb8a8314c78652426ba61371c6b92e35c78a43886a1efae1303` |

| Tampered media | SHA-256 |
|---|---|
| `elf.iso` | `68753f29a9bf9187d46da091f10521fa3019a0300cfcdaba73f3e450705ad3b6` |
| `elf-manifest.iso` | `bc068455e19439293665325573d9cf3b2ffd632caa29ea8dd1de18172a839349` |
| `record-missing.iso` | `34d3de3d19e7a042db52ef76a74d7c2aaf8f2ebe755a44f08bc1bae99c6b15a2` |
| `inspector-version.iso` | `7e935cb310f5a8820d4dc6231653f70ae5fdcb133fba028336144d58940ddb82` |
| `record-hash.iso` | `100b10217e32bda6b935428f05da001c54573db048daca61b8391ecaaafb6540` |

| Package file | SHA-256 |
|---|---|
| PacMan ELF (63,640 bytes) | `eeb544bbb2e2574eeaed7bb7f0bad61ea24f6945231b7757223a225b30b8e1cc` |
| PacMan `app.json` | `3f3592e6c76053e323f16d48073e98c67d7f5702b8e47f0b507d6bfb3d126449` |
| DeveloperStudio ELF, committed | `f07270eacbd62f9ab67f1f38856a326981280e43d0a4d44f8ed1d17c777f01a6` |

**Preservation:** the 86 protected files hashed before the guests are identical afterwards, and 69 of 69 match the CPU7D4 record. `E:\dev\guideXOSServer_CPU_IMPROVEMENTS` is still clean at `0db53f2c`. No QEMU process was left running.

## 11. Remaining bypasses and limits

1. **Replacing `kernel.elf`.** Nothing verifies the kernel before it runs, so replacing it defeats admission in every profile.
2. **Package resources are not bound** outside the preview profile. A changed image or sound file is still loaded by an admitted app. A bug in the app's own parsing could be reached that way.
3. **The inspector's assumptions A1–A4** are trusted, not proved. An ELF that violates them could pass and be admitted.
4. **Admitted code runs in ring 0** and could modify the kernel, including the admission table.
5. **Some developer scripts now build a kernel that refuses their apps.** A plain `make` has an empty table. `tools/validate_baremetal_pacman.ps1` now generates one (syntax-checked, not run end to end). `scripts/run-qemu-mc7-gameplay-proof.ps1` stages AudioBeep and MissileCommand after its kernel build and was not changed; it needs `new-native-elf-admission-table.ps1` first.
6. **The Development profile cannot be built** until a DeveloperStudio decision is made (§8).

## 12. Recommended next milestone

**CPU7D6: verified kernel image.** Have the bootloader check `kernel.elf` against a value it trusts before jumping to it. That closes item 1, which every other guarantee here rests on. Binding resource files into the record (item 2) is a small addition that fits the same milestone.

Separately, the owner needs to decide on DeveloperStudio: supply a build that passes the inspector and targets this Server version, or drop it from the Development profile.

## Outcome

**Outcome B — `NATIVE_ELF_RUNTIME_ADMISSION_PARTIAL`.**

**Qualified:** in the kernel path shared by every profile, only bytes that match a passing build-time record run, and only with an active guard. The real kernel showed this for valid, changed, unrecorded, unsupported and incompatible packages, and for a missing guard. Both PacMan-only release profiles were built and tested through their real release path.

**Why not A:**

- **Profile:** the Development profile cannot be built with any available DeveloperStudio package, so its real build path is untested (§8).
- **Trust:** nothing verifies the kernel image that holds the admission table (§11, item 1).
- **Package:** resource files are not bound outside the preview profile (§11, item 2).
