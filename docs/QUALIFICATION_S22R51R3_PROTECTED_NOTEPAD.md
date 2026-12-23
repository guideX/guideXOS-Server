# S22R51R3 protected Notepad qualification

**Outcome** `S22R51R3_PROTECTED_NOTEPAD_PARTIAL`

The authenticated runtime, both processor profiles, document authorization and clean-shutdown persistence passed. QAC granted acceptance reservations and verified the direct child, but its process census also classified that same PID as unmanaged and marked each reservation degraded. The coordinator did not independently attest exclusive managed execution. Qualification remains partial on that basis.

## Preflight and build

The R2 branch was verified at `ff4c6e5d7`. Its recovery bundle matched SHA-256 `598c5cf9efef09bd46b92c2e3cdd91b7811bdd712924048b2008d285f0227796`. The R2 default build stopped at the public-preview clean-checkout guard because the source worktree contained changes. Clean detached worktrees preserved the existing work. The ignored Mbed TLS dependency was copied into each isolated checkout and verified against the pinned profile.

The production and diagnostic builds used clean source commit `232dbc562ef795f141513e5506dcecb2ce6f5ad3`. Both kernel and loader builds passed. The production receipt contains only the public-preview security profile flag and its ramdisk has no diagnostic Notepad image. The diagnostic ramdisk image matched the independently rebuilt ELF byte for byte. Build receipts and hashes are summarized in [build inventory](qualification/s22r51r3/build-inventory.json).

The focused editor, dispatch, authorization, replacement and retirement tests passed alongside the relevant hosted regression scripts. The hosted inventory records 20 passing checks. Additional short-write, storage-full, stale-token and pointer-bound tests were rerun after the initial hosted pass.

## Guest evidence

The [guest inventory](qualification/s22r51r3/guest-evidence.json) records the gates, screenshot hashes, offline checks and QAC results. The same directory contains compressed serial logs, screenshots and [file checksums](qualification/s22r51r3/SHA256SUMS).

| Gate | FXSAVE | XSAVE | Evidence |
| --- | --- | --- | --- |
| A–B | Pass | Pass | F9 desktop admission, authenticated image and CPL3 syscall probes |
| C–E | Pass | Pass | Multiline glyph checks, keyboard and mouse selection, scrolling and redraw screenshots |
| F | Pass | Pass | Second instance contains `z`; the surviving instance retains `alpha` and `beta` |
| G–H | Pass | Pass | Open, staged save, readback, SAVED indicator and successful flush traces |
| I | Pass | Pass | Runtime denial probes for paths, aliases, handles, grants and user buffers |
| J–K | Pass | Pass | Window cancellation, diagnostic guard-page fault, survivor, close and relaunch |
| L | Pass | Pass | Restored process, window, handle, mapping, frame, stack and heap baselines |
| M | Pass | Pass | Legacy Explorer opened and PIT heartbeat advanced |

The fault was requested through diagnostic-only F8 and observed as a CPL3 page fault at the unmapped guard. The selective-retirement check was corrected after an earlier guest run exposed the additional private pages. The final runs restored the baseline.

Representative screenshots include [FXSAVE selection](qualification/s22r51r3/fxsave-A/mouse-selection.png), [XSAVE survivor](qualification/s22r51r3/xsave-A/after-fault.png) and [XSAVE reopened document](qualification/s22r51r3/xsave-B/reopened.png).

## Two-boot persistence

Each profile used its own newly provisioned disposable FAT32 image. Boot B reused the same image. Both boots issued a guest shutdown, and QMP recorded `guest=true` with reason `guest-shutdown` before the host closed the stopped QEMU process. No host-forced exit was used to establish persistence.

| Boot | Exact bytes | SHA-256 |
| --- | --- | --- |
| A | `alpha\nbeta` | `bbfb79e82216bd2db1ad2c507d44ddf80aeb12f64f9562056afe93aad43154d9` |
| B | `alpha\nbeta\ngamma` | `f3220283d05d1ff2ae350cfe9e0e367cb5aef46e10efb203c8a53c678e2218c8` |

Both profiles produced these hashes. Read-only inspection confirmed equal FAT copies, valid non-cross-linked cluster chains, no unreferenced allocated clusters and no leftover staging or backup file. The logical document maps to the root `NOTE.TXT` on the user-data image.

This establishes clean-shutdown persistence. Crash durability and power-loss recovery remain untested. FAT replacement and rollback are non-atomic. See the [document ABI](DOCUMENT_ABI_S22R51R3.md).

## QAC reservation evidence

Every final guest was launched by `qac run --mode acceptance`. The coordinator returned a Running reservation with a verified owner and the registered direct QEMU child. The runner matched the executable, start time, QMP name and sole census PID. All four reservations reached Released and all QAC clients exited successfully.

During execution the coordinator's list reported the same registered PID as unmanaged/foreign and marked the reservation degraded. No additional QEMU PID appeared in the admission census. The cause of the coordinator's inconsistent classification was not established. Resolve that classification and repeat the managed qualification to close the remaining attestation gap.

The final census reports zero QEMU processes, zero managed sessions, zero queued reservations and zero blocked reservations. See [final QAC census](qualification/s22r51r3/qac-final-census.txt).


## Reproduction

Build the pinned ELF outside the source checkout with `python tests/fixtures/s22r51/build.py <output-directory>`. Use clean isolated worktrees for the kernel builds. Verify the pinned Mbed TLS profile in each worktree before building.

The production build uses `build.ps1 -Arch amd64 -ReleaseProfile ServerV03PublicPreviewPacManOnly` with diagnostic environment variables unset. The diagnostic build uses the same command with `S22R37_PROTECTED_ELF_DIAGNOSTIC=1`, `GXOS_S22R37_DIAGNOSTIC_ELF` pointing to the generated ELF, and these extra flags in `EXTRA_CFLAGS`.

```text
-DGXOS_S22R36_DIAGNOSTIC_BUILD
-DGXOS_S22R38_DIAGNOSTIC_BUILD
-DGXOS_S22R40_MANIFEST_VIEWER
-DGXOS_ENABLE_S22R42_PROTECTED_WINDOWS
-DGXOS_S22R51_NOTEPAD
-DGXOS_S22R51_NOTEPAD_QUALIFICATION
```

Use `scripts/package-s22r51r3.py` with both ESP directories, the clean build commit and a new output directory. The replay verified the same 16 ESP file hashes. FAT directory timestamps changed the replay ISO hash. Use the recorded ISO hash for the qualified artifact.

The Windows qualification runner is `scripts/qualify-s22r51r3.py`. Supply the QAC, QEMU and firmware paths, the ISO and its SHA-256, and a freshly provisioned disposable `qualified-*.img` under CodexArtifacts. Run phase A, inspect the image read-only with `scripts/check-s22r51r3-image.py`, then run phase B against that same image. The runner requires an idle QAC coordinator and verifies the registered child before resuming it. A degraded census remains a qualification exception.
