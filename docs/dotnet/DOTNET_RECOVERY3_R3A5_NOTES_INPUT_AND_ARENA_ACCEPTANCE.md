# DOTNET RECOVERY3-R3A5 — Notes Input, Per-Event Allocation Repair, and Native Acceptance

## Outcome

**`R3A5_NOTES_INPUT_AND_ARENA_ACCEPTED`** (Outcome A)

- **The 64-byte per-event allocation is found and removed.**
  - It came from `GuideXosHost.TryGetSurface`, which built a new `GuideXosSurface` on every managed input callback. That covered pointer moves, presses and releases, and key characters.
  - The host now keeps a small per-window cache of surfaces.
  - The arena was not enlarged.
- **Real Notes typing works in the guest.** The run went as follows:
  1. The host settled the pointer on the Notes document at (100,100) and clicked.
  2. The editor took focus.
  3. The host typed `R3A5 Notes Input` through the kernel keyboard path.
  4. Ordinary `ManagedNotes` reported 16 document changes, one per character, with the caret advancing each time. The final text before the caret ends in `R3A5 Notes Input`.
- **Arena consumption stayed flat after launch.** It held at **58,880 bytes** through 56 managed callbacks (navigation, focus click, 16 characters, a 24-move pointer exercise). In R3A4 the same arena grew by 64 B per callback.
- **The 45-second stability window passed**, with no fail-fast, out-of-memory or fault marker. There was exactly one QAC-owned boot, and the reservation was released.

**Carried-forward limit (not a regression).** About 6.6 KB of the arena is left after the first Notes launch, and none of it is reclaimed. Closing and relaunching Notes needs about 41 KB (hosted measurement), which would fail fast. See §H.

## A. Baseline

| Item | Value |
| --- | --- |
| Repository | `D:\dev\guideXOSServer_DOTNET_SUPPORT`, branch `dotnet-recovery2` |
| Starting HEAD | `eb6c94a425da901ff0cc472dc5a4c0a466582e8e` (R3A4 closeout), clean worktree, verified |
| Implementation commit | `2703777c8fca095c0a89ef81a04066efa4141ccf` |
| R3A4 evidence (preserved, rechecked) | R3A4 ELF `8F98F067…`, R3A4 staged ramdisk `8533AA06…`, R3A4 guest serial/summary unchanged |
| R3A3 evidence (preserved, rechecked) | R3A3 ELF `81003AA4…`, R3A3 staged ramdisk `423B6D96…` |
| R33 source ramdisk (preserved, rechecked) | `055B9FDC…` |
| Kernel used | R3A2 kernel `1252F46B…` (unchanged) |
| Bootloader used | R33 `BOOTX64.EFI` `D72A35DA…` (unchanged) |

## B. Source of the 64 bytes (proven)

Call path for every managed input callback:

kernel → `Program.ManagedMain` → `DispatchC107Composite` → `GuideXosApplicationRegistry.Dispatch` → `ManagedNotes.HandleInput` → `host.TryGetSurface(window, out surface)` → `HandleC120Input`.

`TryGetSurface` ran `surface = new GuideXosSurface(this, window)` on every call.

- **Disassembly of the R3A4 ELF.** `TryGetSurface` at `0x10001B4A0` calls `RhpNewFast` (`0x100100DB0`) unconditionally, with the `GuideXosSurface` method table `0x10021BF68`.
- **Object size.** 8 header + 8 method table + 8 `_host` + 8 `Handle` + 6 × 4 clip/translation ints + flags = 58 bytes, which rounds to **64**. `RhpNewFast` is the object path, so the arena's array counter does not move. That matches R3A4: consumed grew by 64 per callback while the array count stayed fixed.
- **Hosted A/B.** A harness runs the real production-configured `HostLogProof` assembly in a no-GC region, using `GC.GetAllocatedBytesForCurrentThread`:

  | Source | Pointer move | Pointer down | Pointer up | Key char |
  | --- | ---: | ---: | ---: | ---: |
  | R3A4 (`eb6c94a4`) | 64 B | 64 B | 64 B | 64 B |
  | R3A5 (`2703777c`) | 0 B | 0 B | 0 B | 0 B |

  The click render and key render after the repair also allocate 0 B. Each new window costs one 64 B surface the first time it is seen.

### Repair and ownership rationale

`samples/managed/HostLogProof/GuideXos/GuideXosHost.cs`:
- `TryGetSurface` now looks the window handle up in an 8-slot cache owned by the host (`ulong[8]` handles, `GuideXosSurface[8]` surfaces, round-robin replacement).
- On a hit it returns the cached surface after `ResetRenderState()`.
- On a miss it builds and caches one surface.

Why this is safe:

- **Ownership.** `GuideXosHost` is the process-wide private-constructor singleton, and a surface is only a `(host, window)` view with transient render state. Caching by window handle keeps the old meaning: each call gets a surface for that window in its initial render state.
- **`ResetRenderState()` (new, internal, in `GuideXosSurface.cs`)** restores clip (off, 0,0,0,0), translation (0,0) and the proof-only trace flag. Those are the only fields that a fresh object would have had different.
- **Callers.** All 21 `TryGetSurface` callers use the surface only during the callback; none stores it. `TryCreateSurface` is unchanged.
- **Threading.** The guest dispatch is single-threaded, so ordering is unchanged.
- **Unchanged behaviour.** Coordinates, buttons, hit-testing, focus and routing do not change: `ManagedNotes.cs` is byte-identical to R3A4.
- **Arena size.** The arena stays at `Primary64KiB` (65,536 bytes).

### Other R3A5 changes

- **Document evidence** (`Applications/ManagedNotesR3A5.cs`, under `HOSTLOGPROOF_R3A4_NOTES_INPUT_EVIDENCE` only). It emits `R3A5-NOTES-DOC n= k= v= r= a= f= len= caret= pre=[…]` per input:
  - The line is at most 127 bytes and uses stackalloc only.
  - `pre` holds the ≤32 UTF-8 bytes before the caret.
  - It is called from the existing R3A4 evidence hook; ordinary Notes code is untouched.
- **Fix to the R3A4 evidence line.** The R3A4 line could exceed the 127-byte `TryLog` bound on the fixture document, so it was never emitted. The R3A4 runner would therefore have timed out on the first key even after a good click.
- **Telemetry heartbeat** (`guidexos_nativeaot_platform.cpp`, telemetry block only). Unchanged consumption used to suppress every line, so a zero-growth run would have produced no readings. A `[NATIVEAOT-HEAP-STAT]` line is now also emitted every 16 enter+return points.

## C. Notes startup budget audit (hosted, no change made)

| Item | Bytes |
| --- | ---: |
| `ManagedNotes` construction (whole field graph) | 40,216 |
| — `GuideXosOpenFileDialog` | 12,208 |
| — `GuideXosTextArea(256,32,4,32)` | 9,520 |
| — `GuideXosFilePicker` | 9,264 |
| — `GuideXosControlHost(10)` | 344 |
| Guest first-launch arena cost (R3A4 measurement) | 44,776 |
| Warm close + relaunch (hosted) | 41,136 |

**Low-risk reduction (recommended, not implemented):** construct the open-file dialog and file picker on first use. This defers about 21 KB from launch; it does not eliminate it, because using the dialog still pays the cost.

**Capacity policy:** 64 KiB is enough for one Notes launch plus unlimited input, now that input does not allocate. It is not enough for a relaunch or for a second large application. Before R3B moves managed execution, choose one of:
- reclaim on application close (a per-launch arena or reset), or
- a larger, explicitly budgeted arena for each protected task.

## D. Pointer runner validation

`scripts/dotnet/recovery3_pointer.py` and `run-recovery3-qac-guest.py` (`wait_pointer_settled`) meet all ten requirements:

1. Reports are ordered.
2. Only the final settled coordinate is used, after a quiet period.
3. Earlier history is excluded.
4. A missing final report fails safely.
5. There is no blind click on timeout.
6. No moves are repeated after the target.
7. Movement is bounded (≤1024 per plan, ≤3 corrections, steps of 40).
8. Guest coordinates decide.
9. Input commands are never confused with acknowledgements.
10. The runner ships in the R3A5 package.

`scripts/dotnet/test-recovery3-pointer.py` has **34/34** cases passing. They include:
- several intermediate C138 reports in sequence;
- a lagging guest;
- a missing final report;
- no report at all;
- the runner's real `wait_pointer_settled`, run against a simulated serial stream.

The guest pointer implementation was not changed.

## E. Hosted qualification

Commands (from `D:\dev\guideXOSServer_DOTNET_SUPPORT`, candidate root `out\dotnet\c188-external-app-identity\recovery3-r3a5-nativeaot-20261219T055838Z`). Logs are in `out\dotnet\c188-external-app-identity\recovery3-r3a5-hosted-20261219T061000Z\`.

| Suite | Command | Result |
| --- | --- | --- |
| R3A5 | `scripts\test-dotnet-r3a5-notes-input-arena.ps1 -CandidateRoot <candidate>` | **PASS 67/67**. Includes hosted Notes arena 89/89 cases, pointer runner 34/34, the A/B against `eb6c94a4`, build integrity, ELF acceptance plus six ELF mutants, telemetry, focus, keyboard routing, document change, stale/missing C138 failure and guest-predicate mutants |
| R3A4 | `scripts\test-dotnet-r3a4-toolchain-heap-input.ps1 -CandidateRoot <candidate>` | **PASS 103/103** |
| R3A3 at its own commit `269c15c2` | a temporary detached worktree, `scripts\test-dotnet-nativeaot-launch-profile.ps1 -CandidateRoot <R3A3 candidate>`; the worktree was removed afterwards | **PASS 78/78** (R3A3 provenance preserved) |
| R3A3 on the current tree | `scripts\test-dotnet-nativeaot-launch-profile.ps1` | 77/78. The one failure is the intentionally superseded check "unchanged since R3A2: `tools/dotnet/runtime-pack`". R3A4 changed the runtime pack (telemetry), and R3A5 adds the heartbeat. No test was weakened |
| C188R11 lifecycle | `scripts\test-c188r11-runtime-lifecycle.ps1` | **PASS 7/7** |

Before the candidate build, the R3A5 suite passed 63/63; the candidate-specific checks bring it to 67.

## F. Candidate and staging

**Build.**
- Built from clean commit `2703777c` with `scripts\dotnet\build-c188-production-nativeaot.ps1`, with `VCToolsVersion` unset in the caller.
- Build root: `out\dotnet\c188-external-app-identity\recovery3-r3a5-nativeaot-20261219T055838Z`.
- Result: `C188_PRODUCTION_NATIVEAOT=PASS`; launch-profile gate PASS; R3A4 build gate PASS.

**Pinned compiler evidence.**
- Toolset path: `…\MSVC\14.51.36231\…` (lock `tools/dotnet/msvc-toolset.lock.json`).
- `cl` 19.51.36263.0 (`3C95E24A…`); `link` 14.51.36263.0 (`5E35F6D8…`).
- PE linker 14.51; Rich build IDs [33811, 35721, 36263].
- No fallback toolset was used.

**ELF.**
- `HostLogProof.elf`: 2,088,960 bytes, SHA-256 `B75EBD4BB540EDA02F0219B9B358DD505522DB82276916573C3093F7B5CD6B9D`.
- Arena: `Primary64KiB` (65,536).
- Disassembly: `TryGetSurface` at `0x10001B4E0` loops over 8 slots and calls `RhpNewFast` only on a miss.

**Staged guest ESP.**
- Location: `out\dotnet\c188-external-app-identity\recovery3-r3a5-guest-production-20261219T060000Z\esp`.
- It is a fresh copy of the R33 ESP with the R3A2 kernel; all sources were hash-checked before copying.
- `stage-c188-ramdisk.ps1` result: `C188_RAMDISK_STAGE=PASS`. The application changed `14C61298…` → `B75EBD4B…`; 185 other files were preserved; `changedOtherFiles=0`.
- Ramdisk SHA-256: **`66FDF82D8505B71BA4FBFF6E225AA131CFE67D54F8F322CE11DA7DAD533D2EC0`**.
- No R3A3/R3A4 image was overwritten.

**Offline rehearsal.**
- ESP hashes matched the manifest, and the firmware hash matched.
- The runner and pointer module compiled.
- The pointer tests passed 34/34.
- `Get-R3A5GuestEvaluation` on the R3A4 serial failed closed: M1 hash mismatch, M5 settled at (20,101), no focus, no document evidence, runner failure recorded.
- Worst-case input budget, assuming the arena were unfixed: about 60 events × 64 B ≈ 3.8 KB, which is below the 6.9 KB left after launch. The bounded exercise therefore could not exhaust the arena.

## G. QAC native qualification

### G1. Admission and release

| Point | State |
| --- | --- |
| Read-only preflight (`status`, `list`, `queue`; `preflight/qac-preflight-*.txt`) | Coordinator online 2.0.0, PID 6984; QEMU 0 (0 foreign); managed sessions 0; queued 0; blocked 0; reservations 0; queued reservations 0; no `qemu-system*` process |
| One-boot guard | `one-boot-guard.json` created with `CreateNew` at 2026-12-19T06:04:28Z, immediately before launch |
| Runner | `exclusive-qac-lane-verified`, `artifact-preflight-passed`, `paused-admission-passed` |
| After (`preflight/qac-post-*.txt`) | QEMU 0, managed sessions 0, reservations 0, queued 0; QAC CLI exit 0; `qacReservationReleased=true` |

- **One boot**, 06:04:32–06:06:40 UTC. There was no retry and no second boot, and no other workstream was touched.
- `qemu-debug.log` holds the two power-on `CPU Reset` entries and no guest-triggered reset.
- Runner result: `RECOVERY3_QAC_GUEST=PASS label=R3A5-PRODUCTION-NOTES-INPUT-ARENA released=True`.

### G2. Native input sequence

1. **Calibration.** Pointer at guest (301,157) after 2 reports.
2. **Bounded settled moves.** The pointer reached (100,100); 11 navigation C138 reports in total. Each move waited for the final settled guest report.
3. **Click.** `[C116-NATIVE-INPUT] kind=pointer-down x=00000064 y=00000064`, then `[C102-MANAGED-OUTPUT] C120-POINTER target=document result=PASS`, then `interaction-editor-focused`.
4. **Typing.** 16 key chars with `[C116-NATIVE-INPUT] kind=key-char …`. The first is `value=00000052 shift=00000001` (`R`); the rest follow in order.
5. **Pointer exercise.** 24 settled back-and-forth moves between (100,100) and (120,100), one C138 report each.
6. **End.** `interaction-complete`, then `stability-window-passed` 45 s later, then a host QMP quit.

The serial log holds 36 C138 pointer-move reports and 17 C116 reports (1 pointer-down and 16 key chars). The framebuffer changed between the before- and after-typing captures: 510 pixels in the box [408,351]–[1253,778].

### G3. Managed Notes document-change evidence

All 16 lines report `r=changed a=doc f=1`. Length and caret rise by one per character, from `len=95 caret=15` before typing:

```
R3A5-NOTES-DOC n=1  k=c v=82  r=changed a=doc f=1 len=96  caret=16 pre=[Line 00.Line 01R]
R3A5-NOTES-DOC n=2  k=c v=51  r=changed a=doc f=1 len=97  caret=17 pre=[Line 00.Line 01R3]
…
R3A5-NOTES-DOC n=16 k=c v=116 r=changed a=doc f=1 len=111 caret=31 pre=[Line 00.Line 01R3A5 Notes Input]
```

The evidence shows each stage separately:

| Stage | Evidence |
| --- | --- |
| Host input submitted | runner QMP transcript |
| Guest received | C116/C138 |
| Editor focused | C120 `target=document` |
| Managed processed | `R3A5-NOTES-DOC` line |
| Document changed | `r=changed`, `len` and `caret` +1 |

### G4. Milestones

| M | Requirement | Result |
| --- | --- | --- |
| M1 | Staged artifact hashes, PRIV foundation, main loop | PASS |
| M2 | One arena initialize (65,536), telemetry integrity | PASS (12 lines, consistent) |
| M3 | Notes surface and C166 ordinary ready | PASS |
| M4 | Reading after launch | PASS: consumed 58,880, remaining 6,656 |
| M5 | Final settled guest pointer within ±2 of target before focus | PASS: (100,100) |
| M6 | Focus marker | PASS |
| M7 | Kernel key-char delivery per character, in order | PASS (16) |
| **M8** | Managed document change per character; final text present | **PASS**: `len=111 caret=31` |
| **M9** | Zero arena growth across navigation, ≥8 exercise reports, typing | **PASS**: 0 / 0 / 0 B (11 navigation, 24 exercise reports) |
| M10 | Final reading | PASS: consumed 58,880, enters = returns = 56, arrays 81, OOM 0 |
| **M11** | Interaction complete, then a ≥45 s stability window | **PASS** |
| M12 | No fail-fast, OOM, fault or runner failure | PASS |
| M13 | QAC reservation released, CLI exit 0 | PASS |

The evaluation is saved as `r3a5-evaluation.json` in the guest directory.

### G5. Heap: before and after the repair

| Reading | R3A4 guest (before) | R3A5 guest (after) |
| --- | ---: | ---: |
| After launch | 58,672 consumed / 6,864 remaining | 58,880 / 6,656 |
| Arrays after launch | 79 | 81 |
| Final | 59,376 after 14 callbacks (+704 = 11 × 64) | 58,880 after 56 callbacks (+0) |
| Growth per input callback | 64 B | 0 B |

Launch costs 208 bytes more than in R3A4. That is the one-time surface cache: the two 8-element arrays (counted as the +2 arrays) and the first cached surface.

**How to read these numbers.** `consumed` is the position of a bump allocator that never collects. Flat consumption proves that input no longer allocates. It does not show that any memory is free to reuse. The 6,656 remaining bytes are the whole budget for anything that allocates for the rest of the guest's life.

## H. Remaining arena limitations

1. **No reclamation.** Every allocation is permanent, and the arena is never collected or reset.
2. **Relaunch.** Close and relaunch of Notes needs about 41 KB, against 6.6 KB available. It would hit fail-fast reason 6. This predates R3A5 and is unchanged.
3. **Allocating Notes paths.** Paths not exercised here may allocate: opening the file dialog, saving, and growing the document past the text area's preallocated capacity. Each such allocation draws on the 6.6 KB permanently.
4. **Arena exhaustion** still fail-fasts with reason 6 at all 7 sites. This is verified by the R3A3/R3A4/R3A5 suites.

## I. R3B readiness

| Criterion | Status |
| --- | --- |
| Reproducible toolchain | Yes: pinned 14.51.36231, verified on this candidate |
| Stable native launch | Yes: one boot, 45 s stability |
| Working keyboard and pointer input | Yes: settled pointer, focus, 16 characters routed to the document |
| Bounded managed memory usage | Yes for steady-state input (0 B per event). No for application lifecycle (no reclamation) |
| Valid managed/native application handoff | Yes: C155 handoff and C166 ordinary ready |
| Reliable runtime recovery evidence | Yes at the hosted level (C188R11 lifecycle 7/7). Not exercised in the guest |
| Clean QAC isolation | Yes: exclusive lane, paused admission, release verified |

**Recommendation.** Begin R3B with the existing native task-memory fixture, as planned, before moving managed execution into a protected task.

**Minimum work before managed protected-task migration:** give each managed task an arena that can be reclaimed or reset when the task exits. Optionally, make the file dialog and picker lazy (about 21 KB deferred). Without that, a protected Notes task cannot be restarted within 64 KiB.

R3B was not started in R3A5.

## J. Files

Implementation (commit `2703777c`):
- `samples/managed/HostLogProof/GuideXos/GuideXosHost.cs`: per-window surface cache.
- `samples/managed/HostLogProof/GuideXos/GuideXosSurface.cs`: `ResetRenderState()`.
- `samples/managed/HostLogProof/Applications/ManagedNotesR3A5.cs` (new) and `ManagedNotesR3A4.cs` (hook call): document evidence.
- `tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_platform.cpp`: telemetry heartbeat.
- `scripts/dotnet/recovery3_pointer.py` (new) and `scripts/dotnet/run-recovery3-qac-guest.py`: settled-pointer runner.
- `scripts/dotnet/test-recovery3-pointer.py` (new): 34 synthetic cases.
- `scripts/dotnet/r3a5-guest-predicates.ps1` (new): M1–M13.
- `scripts/test-dotnet-r3a5-notes-input-arena.ps1` (new): R3A5 hosted suite.
- `samples/host/NotesArenaR3A5/` (new): hosted allocation harness.

Evidence (under `out\dotnet\c188-external-app-identity\`, not committed):
- `recovery3-r3a5-nativeaot-20261219T055838Z`: candidate.
- `recovery3-r3a5-hosted-20261219T061000Z`: suite logs.
- `recovery3-r3a5-guest-production-20261219T060000Z`: ESP, staging record, manifest, guard, preflight and post-run QAC state, serial, QMP transcript, screenshots, execution summary, evaluation.

## K. Git

- Starting HEAD: `eb6c94a425da901ff0cc472dc5a4c0a466582e8e`.
- Implementation: `2703777c8fca095c0a89ef81a04066efa4141ccf`.
- This report is committed on top of the implementation commit. Nothing was pushed.
