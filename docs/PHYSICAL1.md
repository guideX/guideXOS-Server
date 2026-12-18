# PHYSICAL1 — S22R34 desktop stall investigation

**Status:** diagnostic builds prepared; physical cause not yet established.  
**Scope:** `guideXOSServer` `main` and a read-only assessment of `MODERN_INPUT`.  
**Evidence cutoff:** 2026-12-06 (America/Los_Angeles).

## Finding

The supplied physical observation proves that firmware/kernel code reached a rendered desktop, but does not prove that the kernel enabled interrupts, started the PIT, completed synchronous initialization, or entered the desktop loop. In this code, the first desktop frame is drawn *before* IDT/PIC setup and PIT programming. The clock and welcome notification therefore cannot distinguish an early initialization stall from a later loop stall.

No physical serial capture, IRQ counter, or loop counter was available during this investigation. The exact S22R34 physical failure is **not established**. The available evidence does not prove an S22R34 processor-state regression. The smallest justified change is diagnostic-only instrumentation; no processor-state, interrupt, or input-driver behavior was changed.

USB keyboard delivery is a separate, known gap on current `main`: `kernel_main` initializes the input manager, but does not invoke USB host/xHCI initialization. That can explain unavailable USB input, but it does not explain a frozen clock or welcome notification. Keep the desktop-progress diagnosis and USB integration as separate qualification items.

## Provenance and qualification boundaries

| Checkout/artifact | Verified state |
|---|---|
| Main repository | `D:\dev\guideXOSServer`, branch `main`, starting commit `0ad340eb6e003c589d4de3efc93d2a9bb1f0de88`; the checkout was clean before PHYSICAL1 edits. It is two commits ahead of the supplied GitHub baseline `36b396fcc834a5dd976439c19a4c1f2e9d360776`. Current uncommitted changes are limited to `kernel/core/main.cpp` and `kernel/core/pit.cpp`, plus this report. |
| PHYSICAL1 source/build | Isolated worktree `D:\CodexArtifacts\PHYSICAL1\source`, branch `codex/physical1-diagnostics`, commit `b909599cef0c007a3a10a55cfbabdeec68f4c4d5`, clean. Its `main.cpp` and `pit.cpp` match the PHYSICAL1 diagnostic sources in the main worktree. No branch was pushed. |
| Accepted S22R34 image | `D:\CodexArtifacts\S22R34\candidate-diagnostic-s22r34-state-handoff-init-window-20261205-qac\artifacts\guideXOS-S22R34-PROCESSOR-STATE-DIAGNOSTIC-INIT-WINDOW-TRACE-QAC-CANDIDATE-NOT-PUBLIC-RELEASE.iso`, SHA-256 `4cea913328ead8388fd616bd7f5673810d7f5d1e87c9d97718ac8398a9d07ef8`. It remains unchanged. |
| Accepted S22R33 image | `D:\CodexArtifacts\S22R33\candidate-diagnostic-s22r33-20261201\artifacts\guideXOS-S22R33-MULTITASK-ISOLATION-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso`, SHA-256 `d7bd1e6845b321c84c0a2d96ae99474340daffb76ccc13fada9d6cae3bf2358c`. It remains unchanged. |
| Public Preview | Not rebuilt or replaced. Diagnostic ISO manifests retain the candidate-only flag and the `S22R18-PacMan-ReadOnly-Boot-Image-v1` security policy. |

S22R34 is QAC-only qualified for the one-vCPU `qemu64,+xsave,+avx` guest configuration. Historical attempts 16–18 showed desktop/PIT progress after the S22R34 task sequence; Start/F12/Escape were accepted. Mouse and Settings were not verified, and no known-content persistence or guest-originated shutdown was demonstrated. This is not physical-hardware qualification.

## Boot path from first frame

The order in [`main.cpp`](../kernel/core/main.cpp#L1419) is significant:

1. `desktop::init()` and `desktop::draw()` present the first desktop frame.
2. `interrupts::init()` sets up IDT/PIC and enables interrupts; `pit::init(100)` and IRQ0 registration follow ([interrupt/PIT setup](../kernel/core/main.cpp#L1429)). The serial checkpoints read IF from RFLAGS.
3. PCI audio discovery runs, then block/filesystem setup, VirtIO block/RNG, ATA, NVMe, VFS, persistent storage, settings, and native package discovery.
4. The deferred S22R34/CPL3 sequence is gated on trusted storage, `/Apps`, disposable user-data mounts, and package discovery. The PHYSICAL1 build marks both the readiness check and whether the task sequence actually starts ([deferred gate](../kernel/core/main.cpp#L1605)).
5. NIC/network initialization and bounded DHCP run, followed by PS/2 mouse and keyboard setup, input-manager initialization, and the main desktop loop ([input setup](../kernel/core/main.cpp#L1800), [loop entry](../kernel/core/main.cpp#L1885)).
6. The loop polls input and updates the desktop; it sleeps with interrupts enabled. USB/xHCI initialization is not called from this `kernel_main` path ([input poll](../kernel/core/main.cpp#L1930), [USB marker](../kernel/core/main.cpp#L1824)).

Thus, reaching the first frame alone does not prove that PIT/IRQ0 is running. Conversely, an advancing PIT with a stationary loop counter localizes the stall to synchronous work before the loop or a loop-blocking path.

## Synchronous blocking candidates

The source audit found these unbounded waits on or below the post-frame path:

| Operation | Source | Why it can stop forward progress |
|---|---|---|
| COM1 transmit-ready polling | [`serial_debug.h`](../kernel/core/include/kernel/serial_debug.h#L42) | `putc()` spins until UART LSR bit `0x20` is set, with no timeout. Serial is also written from the IRQ0 heartbeat. A UART that never becomes ready can strand the caller, including interrupt context. Earlier serial output makes this a candidate, not a finding. |
| PS/2 mouse output-buffer drain | [`ps2mouse.cpp`](../kernel/core/ps2mouse.cpp#L150) | Initialization drains while the controller reports pending data. Its individual command waits are finite, but this drain loop is not. |
| PS/2 keyboard pending-data drain | [`ps2keyboard.cpp`](../kernel/core/ps2keyboard.cpp#L183) | Initialization drains while the controller reports pending bytes; no overall bound is present. |
| VirtIO block completion | [`virtio_block.cpp`](../kernel/core/virtio_block.cpp#L341) | A synchronous request waits until the used index changes. It is reached only if initialization/mount code submits a VirtIO block request. |

PCI/audio scans, ATA/NVMe waits, individual PS/2 command waits, and DHCP retry/poll loops inspected here have finite bounds. No evidence ties any one candidate to the S22R34 desktop observation. A stall before the `desktop-loop-enter` checkpoint can be localized by the last stage marker; the initial physical report had no such marker.

## PHYSICAL1 diagnostic build

The diagnostic macro is off by default. When enabled it adds:

- stage and enter/complete checkpoints spanning first frame, IDT/PIC, PIT, audio, storage/VFS, package discovery, deferred CPL3 readiness, network, PS/2/input, and loop entry;
- IRQ0 count, IF state, current stage/phase, and desktop-loop iteration count in the existing once-per-second serial heartbeat;
- an 8×8 framebuffer marker that changes every 64 main-loop iterations, so loop progress is visible without input; and
- a serial note that the current main boot path has no xHCI discovery call.

The marker is independent of the desktop clock and input path. Serial output itself uses the existing unbounded UART routine, so a serial-port stall remains a diagnostic limitation. The diagnostic heartbeat adds a small amount of serial work to the existing IRQ0 log; compare the diagnostic-on image against the otherwise identical diagnostic-off image.

Both final candidate ISOs were built from the clean isolated source commit above, with the same S22R34 and public-preview security flags; only `GXOS_PHYSICAL1_DIAGNOSTICS` differs:

| Candidate-only ISO | Build ID | SHA-256 | Meaning |
|---|---|---|---|
| `guideXOS-PHYSICAL1-diagnostic-on-final.iso` | `2590d76b-1254-4542-8981-7172582bcde2` | `6386ba366da6dcbc722ebb7bb7e889b027361bac11c25d72d0fb3ae462ff08ea` | Stage markers, counters, visible marker enabled |
| `guideXOS-PHYSICAL1-diagnostic-off-final.iso` | `9b35422f-4571-4cc8-94ff-7ef519873061` | `4cfd23287e04f914d28d1d9c99cbbb4050e70d071244762c6c963ab164492bb8` | PHYSICAL1 instrumentation disabled; same S22R34 feature flags |

Both are in `D:\CodexArtifacts\PHYSICAL1\artifacts`. Older first-pass builds are also retained there; they are not substitutes for the final pair.

## Hosted and managed-guest evidence

### Mainline regressions

The isolated PHYSICAL1 source passed the applicable hosted memory/protected-task regressions:

| Regression | Result | Test binary SHA-256 |
|---|---|---|
| AMD64 memory foundation | Pass | `56e3b44ac57567532fe8e13beb5543a8a9d0c2971eb32737af73f766650783` |
| Protected-task contract | Pass | `a9c8f756679d0f6437a81c74dc92725c9ccc0c09b97a2fd80db7bc667fbbc692` |
| Task termination contract | Pass | `854b3aaa738e5c79b9ebeb160578d8c3da1e2dbee4f7ed3064dfe55e00b23473` |
| Multitask scheduler contract | Pass | `1200d9f5986756d5d9de1ba370f166929f6027ef1762339252ae1bb119638799` |

Hosted tests validate their contracts; they do not prove physical interrupt or device behavior.

### PHYSICAL1 guest runs

All guest launches used managed QAC reservations, read-only ISO media, no network, and disposable user-data copies only. No unmanaged QEMU was used. The initial diagnostic-on ISO (`b52952343257df6ccc0324b1277cf02a48d0b4334d0d3b47fb61ca5d662f1aee`, before the deferred CPL3 readiness checkpoint) booted under QAC without a writable user-data disk. Its serial log reached `desktop-loop-enter` with IF=1; IRQ0 increased from `0x143` to `0x384` and loop iterations from `0x4C` to `0x23F`. Because the writable user-data prerequisite was absent, it did not execute the S22R34 task sequence. This qualifies that earlier diagnostic revision in that guest only.

The final `b909599...` on/off pair did **not** reach the kernel in the later managed runs. Both stopped at the same 954-byte bootloader serial tail as a current accepted S22R34 control ISO; the run manifests and QMP evidence are retained. A pristine-data-copy run also stopped before kernel entry, with the CPU snapshot still in the UEFI/loader handoff region. These are inconclusive harness/handoff runs, not evidence of a new kernel regression or of the physical cause. Historical accepted S22R34 QAC evidence remains distinct from these current reproductions.

The pristine source user-data image was only read and cloned. The source image SHA-256 is `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`; disposable clones and run evidence are retained under the PHYSICAL1 artifact directory. Existing QAC reservations were respected; no active session was cancelled.

## Modern Input assessment

The current GitHub `MODERN_INPUT` branch was checked through the GitHub branch API: remote head `35e71a243c1a045696e87068ead19d876b33ccc4`. Its committed build identity is R11 (`b1b0798211127d0dfdd193e85c44703f91a97dc6`). GitHub's compare API reports remote `MODERN_INPUT` diverged from remote `main` by 39 commits ahead and 164 behind, with merge base `efd65fdd180e585a85080b2506876d4000673943`. The active local checkout is `D:\dev\guideXOSServer_MODERN_INPUT`, branch `MODERN_INPUT`, at `ffca09470c8bb87df2d0ed4b0e62bcaaa1fc1ec7`, six commits ahead of that R11 remote head. The latest code commit is `4f2f2c683e828b4964d6179aa9beeaf2a9fc2d55`; the `ffca0947` commit records qualification evidence only. Its latest code commits preserve simultaneous keyboard sources and remove a PS/2 dispatch gate. At last inspection, the only uncommitted tracked edit was generated `ESP/build-identity.txt`, which identifies the R12 code build at `4f2f2c68`; I left it untouched. Hosted test binaries were written under ignored `out/validation`.

**R11 evidence:** the documented R11 ISO SHA-256 is `7e6916de372f8f843d55338f957cf4a3d596ced961aada578b33a97fc31ac161`; the ISO, sidecar, and build manifest are preserved under `D:\CodexArtifacts\PHYSICAL1\artifacts`. Managed QAC runs demonstrated USB boot-keyboard press and release reports arriving in xHCI DMA. R11 did not route those reports to the desktop, did not add USB mouse support, and had no physical-hardware qualification.

**R12 local evidence:** five local commits add USB keyboard report-state validation, input-manager source arbitration and bounded event queuing, desktop delivery through existing app callbacks, delivery counters, QAC reservation-release checks, concurrent keyboard-source handling, and PS/2 dispatch fixes. The current local R12 ISO is `D:\CodexArtifacts\PHYSICAL1\artifacts\guideXOS-ModernInput-INPUT3D-R12-QAC-4f2f2c68.iso`, SHA-256 `2b08983809d7dde0fa3a1183a0331b2d0589788dcac3241e0406f273485c6703`. Its manifest identifies source commit `4f2f2c683e828b4964d6179aa9beeaf2a9fc2d55` and kernel SHA-256 `94aa3f6918cc25c6711d74151fa96261fedb031c1538624c7046703a508e0d0c`. QAC runs for keyboard A and B observed press/release reports, consumed two USB down and two up transitions, and delivered two down and two up transitions to the focused desktop window. The matching no-USB and empty-xHCI controls produced no phantom keyboard events. These guest results do not qualify physical USB, Caps Lock hardware LEDs, lighting keys, or the S22R34 desktop-progress failure. The build skips PCI audio for isolation.

The current local R12 document now includes a committed final qualification section. Its four-row QAC matrix and the independent PHYSICAL1 runs agree on the current ISO hash and the desktop keyboard route. The local phase marker still says `last_completed=INPUT2`, `next_expected=INPUT3`, so that tracker has not been advanced.

| Current 4f2 guest run | QAC reservation | Result |
|---|---|---|
| No USB | `0296b666a6aa4dd38624dc8ccf30ed82` | Boot ready; no xHCI, reports, or USB desktop events |
| Empty xHCI | `b167b453665746b7972ca0c06aaa8090` | xHCI running; zero reports/events |
| Keyboard A | `1c5af989c1714175b1fc9845fbf4ba61` | Press/release reports observed; 2 down/2 up consumed and delivered; no first-failure marker |
| Keyboard B | `eeea600ae14247729207ed3b09ce64d0` | Same result on independent managed boot |

Each run used QAC acceptance mode with healthy postflight and successful reservation release. One earlier no-USB preflight was refused while an existing owner-verified QAC reservation was running; it launched no guest. That reservation ended normally, and the four listed runs passed afterward. The final QAC census returned zero QEMU processes, sessions, and queued reservations.

The current R12 code's hosted regressions were rerun after commit `4f2f2c68`; the later `ffca0947` commit changed documentation only. All seven scripts exited 0: keyboard transition pipeline (55 passed), USB HID transport (27 passed), xHCI (321 assertions), USB controller foundation, Modern Input diagnostics (150 assertions), Intel DMAR/VT-d (84 assertions), and production input-manager keyboard tests (25 passed). Detailed outputs are retained under `D:\CodexArtifacts\PHYSICAL1\hosted-tests`.

The R12 desktop keyboard-delivery milestone is implemented and has QAC evidence in the **local** branch. The public GitHub branch remains at R11; the local R12 commits and the two dirty files have not been pushed. The `.phase-modern-input` marker remains at `INPUT2`/`INPUT3`. Treat the current ISO, run manifests, serial logs, screenshots, hosted test logs, and the local qualification document as separate evidence; none establishes physical USB operation or resolves the S22R34 desktop stall.

**DMA/IOMMU boundary:** Modern Input documents bounded DMAR/IVRS parsing and fail-closed behavior for malformed remapping tables or present IOMMU tables without an established mapping contract. Its xHCI DMA admission checks physical translation, image bounds, alignment, AC64 limits, and supported static-buffer/scratchpad ranges. The driver does not disable or bypass an IOMMU. R12 leaves those safeguards unchanged. Actual physical IOMMU translation state and physical xHCI DMA safety remain unqualified on the S22R34 PC.

**Selective port assessment:** a selective port is technically plausible, but not yet compatibility-qualified. The R12 work is isolated enough to port the keyboard report/input-manager/desktop route in scoped patches. It also changes boot initialization, xHCI/HID code, diagnostic/build identity, and desktop/compositor interfaces. A whole-branch merge would expose the many-commit divergence and touched kernel interfaces to conflict-resolution risk. Port only against the current main APIs after reviewing memory translation, DMA ownership, IDT/IRQ registration and IF assumptions, scheduler/event-loop ordering, VFS trust gates, and application callback security. Keep current main's newer memory, interrupt, scheduler, VFS, and application-security code intact. Do not enable USB DMA on physical hardware until the platform-specific IOMMU path is proved safe.

## Controlled physical test matrix

The physical matrix is still outstanding. Use one machine and firmware configuration throughout. Boot only disposable USB media; disconnect or firmware-disable internal storage before testing. Never write to, mount read-write, or modify internal drives. Keep separate disposable user-data media/images for any S22R34 readiness gate. Capture serial independently and record a video/photo of the visible marker and desktop clock.

| Pass | Image | Evidence to collect |
|---|---|---|
| A | Accepted S22R33 ISO | Baseline first frame, clock, Caps Lock/lighting response, loop/serial behavior if available |
| B | Accepted S22R34 diagnostic ISO (existing image) | Same observations; isolate whether the stall reproduces on the accepted S22R34 build |
| C | PHYSICAL1 diagnostic-off final | Compare the same S22R34 code path without instrumentation |
| D | PHYSICAL1 diagnostic-on final | Capture last stage, IF, IRQ0 progression, loop count, visible heartbeat, and xHCI entry status |

Record exact ISO hash, board/firmware settings, display topology, keyboard/controller ports, and whether the S22R34 readiness gate ran. Repeat only after evidence has been saved. First establish desktop/timer behavior; then test wired keyboard, mouse, Caps Lock LED, and lighting controls. A modern-input candidate is a separate follow-up after PHYSICAL1 timer/loop evidence and IOMMU admission review.

Interpretation: IF clear after interrupt setup points to interrupt-state handling; IF set with IRQ0 static points to PIT/PIC delivery or a pre-IRQ stall; IRQ0 advancing while stage remains fixed points to synchronous initialization; IRQ0 advancing with loop count static means the event loop was not entered or a loop path blocked; advancing loop plus absent USB report points to USB integration/transport. Diagnose each result independently.

## Preserved evidence

`D:\CodexArtifacts\PHYSICAL1\PHYSICAL1-SHA256SUMS.txt` inventories all PHYSICAL1 artifacts, hosted-test logs, build logs, and the local R11/R12 ISO and run evidence. The current R11 and R12 ISOs and manifests are separately archived under `D:\CodexArtifacts\PHYSICAL1\artifacts`. An earlier R12 candidate hash `73b3675c176dd6c8171151a8e73d40c0651afba2730cb3ddf1f39c09933439d2` remains in its historical run manifests, but its ISO bytes were no longer present as a separate file during the final artifact sweep; the current `2b089838...` ISO is the archived and guest-tested candidate. The accepted S22R33/S22R34 images were not replaced. No functional fix or Modern Input merge was made.
