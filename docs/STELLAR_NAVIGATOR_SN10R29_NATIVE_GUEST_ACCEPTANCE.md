# Stellar Navigator SN10R29 Native Guest Acceptance

**Outcome:** `SN10_NATIVE_GUEST_ACCEPTED`

**Date:** 2026-11-21 (PDT)

**Repository:** `D:\dev\guideXOSServer_STELLAR_NAVIGATOR`

**Acceptance source:** branch `STELLAR_NAVIGATOR`, commit `8251ff98103c780b48f724743fee936a137d3f4a`

**Phase:** `SN10` at run start; advanced to `SN11` after acceptance

## Result

The SN10R28 stack correction passed in an authentic QAC-managed QEMU guest. The root VFS mount kept the same identity, generation, backing device, and active registration before and after the Navigator typography smoke test. The normal desktop input and presentation pass completed, deferred App Model launch opened the native ELF, Stellar Navigator authenticated and evaluated DE440s, and the focused application window rendered. All interactive gates A�D passed.

No production source changes were needed for this run. The acceptance used the existing immutable SN10R28 candidate. This report and the `.phase` advancement record the closeout.

No new guest, VFS, or application-lifecycle defect was demonstrated.

## Repository and candidate

The checkout was clean on `STELLAR_NAVIGATOR` at the requested starting commit `8251ff98103c780b48f724743fee936a137d3f4a`; `.phase` contained `SN10`. The candidate was preserved at `E:\bkup\artifacts\SN10R28_20261121\candidate`.

All 20 entries in `candidate\SHA256SUMS.txt` matched. Its `build/kernel.elf` entry was resolved to the recorded source artifact `kernel\build\sn10r28-amd64\bin\kernel.elf`; the staged `esp\kernel.elf` has the same hash. The candidate verification record confirms all 15 staged disk payloads, and the disk verification record reports a valid MBR/FAT32 image.

| Artifact | SHA-256 | Result |
| --- | --- | --- |
| Proof kernel | `759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf` | Match |
| Native Stellar Navigator ELF | `dad4c22ac323f82865c3fb205dd2c9a78899c106ee2096d71ac7c850cc43ea63` | Match |
| App manifest | `08b43a2e0ddb05550d8ee02733b0ebbcc109556a29f685d6cfe54280b6a8df7c` | Match |
| DE440s payload | `d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a` | Match |
| Raw candidate disk, 270,532,608 bytes | `035b088d25299ce9b295843457b790945087d823f3f0093b923739ba1995c373` | Match |

The runner used a separate `qac-disposable-disk.raw`. The source candidate disk hash matched before and after the attempt, so the prepared candidate remained unchanged.

## Focused stack-safety review

`NavigatorApp` is `0x51048` bytes. The seven smoke fixtures that had automatic `NavigatorApp` locals now use the local `NavigatorAppHeapLease`: typography, scrollbar input, controlled HTTPS navigation, Forms Lite POST, interactive Forms Lite POST and GET, and unsupported HTTPS documents. Every call site checks the allocation result before dereferencing it. The kernel's non-throwing `operator new` returns `kernel_alloc`; the lease destructor calls `delete`, so normal returns and error returns release the object. The lease is scoped to each smoke call and does not create persistent ownership.

The typography smoke assertions and reporting logic are unchanged. In the guest, `typography.phase7a.result=PASS`; font availability, measurement/paint agreement, distinct monospace metrics, and link geometry all passed. Existing VFS root-mount generation protections were not altered.

The SN10R28 compiler object is present. Its prologues show `printNavigatorRuntimeSmokeReport` reserving `0x20` bytes after saved registers, and `NavigatorApp::smokeTypographyPhase7A` reserving `0x1078` bytes plus `0x40` bytes of saved registers (`0x10b8`, about 4.2 KiB total). This is below the 16 KiB kernel startup stack. No additional directly related oversized automatic Navigator fixture was found in the reviewed smoke call sites; this was a focused review, not a broad stack audit.

## QAC execution and cleanup

The prepared `continue-qac-acceptance.ps1` invoked the established runner with a fresh census. QAC was online with zero QEMU processes, reservations, managed sessions, or queued reservations. It granted exclusive acceptance reservation `2c529a0f2c5841bba2a810a08aebafc2` to the task-owned direct QEMU child (PID `28392`). No foreign session was changed.

The acceptance completed with classification `PASS` and runner exit code 0 using the GTK display backend. The reservation reached terminal state `Released`; the post-run QAC list reported zero reservations and zero managed sessions.

Run evidence directory: `E:\bkup\artifacts\SN10R28_20261121\qac-resume\qemu\20261121T152309310`

## Root-mount survival and deferred launch

Proof snapshots taken immediately before and after `printNavigatorRuntimeSmokeReport()` were identical:

- Lookup: `MOUNT_FOUND`; selected mount index `0x00`.
- Registered mount count: `0x01`; active slots: `0x01`.
- Active root mount: path `/`, filesystem type `0x01`, device index `0x00`.
- Backing device: `ata0m`, driver index `0x00`, `0x81000` sectors.
- Recorded and current device generation: `0x0000000000000001`.

The serial log also records App Model discovery of `com.guidexos.stellarnavigator`, completion of PS/2 keyboard setup and IRQ1 registration, input-manager initialization, and the desktop main loop. A normal loop pass reached input dispatch, desktop tick, render, and presentation before the one-shot deferred launch marker. The deferred VFS open then logged `MOUNT_FOUND` and opened `/Apps/StellarNavigator/bin/amd64/stellarnavigator.elf`; the native loader reported an AMD64 ELF64 image with four load segments and completed startup successfully.

The actual guest therefore demonstrates mount survival and delayed ELF open; success is not inferred from boot continuation alone.

## Native application runtime

The app authenticated the bundled DE440s data (SHA-256 `d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a`) and reported Earth, NAIF 399, at ET/TDB `0.000000` in `J2000_SSB`, units `km`:

```text
(-27566740.483, 132361381.154, 57418653.286)
```

Each coordinate matched the trusted reference with `0.000 km` observed difference against a `0.0005 km` tolerance. The native window title was `Stellar Navigator SN10`, dimensions `560x340`; initial content drew successfully and the app event loop reported `focus=focused` before any injected input.

## Interactive gates

| Gate | Result | Evidence |
| --- | --- | --- |
| A � Input responsiveness | **Pass** | QMP acknowledged `a` press/release; PS/2 IRQ markers and Native ELF dequeue markers were observed for down/up; the focused app loop was ready. Escape handling is independently confirmed by Gate B. |
| B � Normal close | **Pass** | QMP Escape reached PS/2 and the Native ELF dispatcher; Stellar Navigator handled it, emitted the lifecycle shutdown and resource-cleanup markers, exited normally, and returned to an active desktop loop. |
| C � Reopen | **Pass** | The existing backtick shell shortcut and `desktop.launch com.guidexos.stellarnavigator` reopened the production App Model path. A second native window rendered, loaded resources, authenticated/evaluated DE440s, and matched the same coordinates. |
| D � Post-close stability | **Pass** | Escape closed the reopened instance with cleanup. Desktop shell shortcut and Escape input remained responsive; shell and desktop screenshots were captured, and QAC verified the guest alive with serial connected for 3.2 seconds after close. |

## Evidence and known limitation

- Structured result: `acceptance-result.json` (`PASS`, runner exit code 0).
- Guest serial: `guest-serial.log` (133,827 bytes), including mount snapshots, smoke output, deferred launch, ELF open, app runtime, input, and lifecycle markers.
- Input evidence: `qmp-commands.jsonl` and `guest-input-events.jsonl`.
- QAC admission and release: `qac-status-before.log`, `qac-list-before.log`, `qac-queue-before.log`, `qac-reservation-snapshots.jsonl`, `qac-reservation-inspect.after-run.json`, and `qac-list-after-run.log`.
- Screenshots: `stellar-navigator-open.ppm`, `desktop-after-close.ppm`, `shell-before-reopen.ppm`, `stellar-navigator-second-instance-open.ppm`, `shell-after-second-close.ppm`, and `desktop-after-second-close.ppm`. Each captured QEMU screenshot is 1280x800. `stellar-navigator-open.png` is a lossless display copy of the first PPM screenshot.

The serial capture pump recorded a transport disconnect when QEMU exited; it completed with the full 133,827-byte log, and all acceptance markers and gates passed before teardown. The broad native filesystem contract build limitation from SN10R28 remains explicit: the build could not find `mbedtls/private/crypto_adjust_config_enable_builtins.h`. This run did not claim or require that broad contract build.

**Final decision:** `SN10_NATIVE_GUEST_ACCEPTED`. `.phase` advanced to `SN11` following the established full-acceptance convention. No push or merge was performed.
