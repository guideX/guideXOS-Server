# S22R42R2 protected window runtime qualification

Outcome `S22R42R2_PROTECTED_WINDOW_RUNTIME_BLOCKED`.

## Preflight and candidate

The clean starting checkout was `codex/s22r42r1` at `aa4ffdc3f416a38bc3bc4e48d0f34200298bf4cb`. `main` remained at `798ba6aa64aa510e293937c2088c6495864942e4`. The isolated branch is `codex/s22r42r2`. The R42R1 bundle verified as complete and all 79 entries in its SHA-256 inventory matched. The release, qualification and ABI reports were reviewed.

The diagnostic receipt identifies clean source `f86a0c53fda027461477f78baeb17bf8d120daeb`, build `8f1d4ccc-bb20-4517-9898-138eb1853870`, AMD64 and `ServerV03PublicPreviewPacManOnly`. The receipt records the public-preview security and S22R36, S22R38, S22R40 and S22R42 diagnostic flags. The ISO was copied without modification and its SHA-256 matched `6dfa1937f16568069977b6829d2457411ae340e8ab6f12afb3a8f2b155938e2f`. ISO verification confirmed a bootable UEFI no-emulation image and the expected embedded boot-image hash.

The changes from `f86a0c53f` to `aa4ffdc3f` comprise three documentation files and the hosted window runtime test. The hosted test is not referenced by the release build, kernel or pilot build. These changes do not alter the ISO inputs. No runtime changes were made in R42R2.

## Managed admission

QAC 2.0.0 was online with coordinator PID 6984. Reservation `a8fb667bd6e2476f83511e107fa0e64f` was in Recovery Required, owned by exited PID 11064. QAC reported that it lost contact during launch before recording process identity. The child PID, start time and executable were absent. The live census contained zero QEMU processes and zero foreign QEMU processes. That census cannot establish whether a child existed earlier.

Both profiles used `qac run --project guideXOSServer --mode acceptance` with the verified ISO. QAC returned exit 3 before launch with `Reservation recovery is required; admission is paused.` The FXSAVE request `dfcf2133c80f481fabd06a810a528854` and XSAVE request `7d54c12f87f54b7ba07c028e28834cce` each inspected as Cancelled with no child identity. The pre-existing reservation was left untouched. Final QAC status showed one blocked reservation, zero queued requests and zero QEMU processes.

The QAC README describes uncertain launches as quarantined. The CLI provides cancel and release operations, but the coordinator rejects release when a recovery-required launch has no recorded child identity. No supported force-recovery command was found. The QAC maintainer needs to establish a supported recovery procedure for the original owner to reconcile the unrecorded launch. A restart alone does not prove the child exited. No journal edits, coordinator restart, foreign-session termination or unmanaged launch were performed.

Per-profile stderr, summaries and authoritative reservation inspections are in [the evidence directory](evidence/s22r42r2). No screenshots, serial guest output or interaction evidence were produced because admission failed.

## Guest gates

All gates below remain pending for both FXSAVE and XSAVE on the exact ISO.

| Gate | Required guest evidence |
| --- | --- |
| A | Policy launch of the authenticated protected application |
| B | Actual CPL3 execution and authenticated identity |
| C | Window creation, visible content, movement and exposure redraw |
| D | Keyboard delivery to the focused protected window |
| E | Mouse hit-testing and focus routing |
| F | Two isolated protected instances |
| G | Denial of ungranted and cross-process operations |
| H | Fault removes the affected window and resources |
| I | Cancellation releases windows and queued events |
| J | Normal close and relaunch |
| K | Desktop, legacy applications and PIT progress |
| L | Resource accounting returns to baseline |

## Security review and hosted regressions

Source review confirmed compile-time diagnostic gating, the launch grant and capability check, owner and generation checks on token lookup, and bounded surface and transfer validation. Upload and poll use the protected user-copy paths. Pixels and compositor objects remain kernel-owned; the ABI returns opaque handles and value events. Task cleanup calls window retirement and cancellation requests the owning task's cancellation. Existing protected ELF and syscall checks passed in hosted tests. Live page permissions, actual cross-process calls, rendering and cleanup remain unverified.

The S22R37–S22R42 hosted scripts, S22R36 interrupt-stack checks, AMD64 context switch, scheduler, protected task, termination, timer, extended state, exception recovery, protected resource syscall and CPL3 fault recovery contracts passed. The window runtime state test and native ELF security policy tests passed. Logs and result codes are retained under `D:/CodexArtifacts/S22R42R2/hosted`.

The default-off public-preview build passed for the kernel and loader from clean source `aa4ffdc3f416a38bc3bc4e48d0f34200298bf4cb`, with only `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE` in the kernel flag receipt. The isolated worktree used a copied, profile-verified Mbed TLS dependency. The successful build log and identity are retained with the artifacts. The first build attempts encountered a missing dependency and then Git's Unix shell handling Windows make recipes. Copying the verified dependency and removing Git's Unix shell from the build PATH resolved them.

## Closeout

The diagnostic ISO was verified again without rebuilding it. Its source and configuration remain those of R42R1. The final inventory and verified complete recovery bundle are in the external delivery directory. No guest acceptance is claimed. After authorized QAC recovery, repeat all gates on this exact ISO under both supported profiles and verify each owned reservation releases.
