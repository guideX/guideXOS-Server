# INPUT3D R17R11 — Production xHCI DMA fence review

**Outcome: `R17R11_DMA_DRAIN_BLOCKED`.** Modern Input has a real boot caller
for its existing xHCI controller, firmware-handoff code, and USB HID path. It
does not have a production provider for generation-safe PCI ownership,
requester-specific hardware DMA mappings, complete shared-DRHD takeover, or an
independent outstanding-transaction drain. The current controller cannot be
admitted or safely revoked on that evidence. No xHCI provider was fabricated,
no physical controller was run, and no QAC guest was launched for this work.

This is the xHCI result for R17R11. It supplements
[the R17R11 restricted NIC qualification](INPUT3D_R17R11_NIC_DMA_ADMISSION.md)
and does not change that report's NIC-specific outcome.

## Repository baseline

The checkout is `D:\dev\guideXOSServer_MODERN_INPUT`, branch `MODERN_INPUT`.
The first inspection observed HEAD
`afcbce719b0eb3730a5b49f7fd05605832bcd37f`. While the task was in progress,
the branch advanced with eight legitimate local commits. I reconciled and
reviewed that work before qualification; all xHCI findings, tests, and builds
below use source HEAD `6ca754a6a32b7b33b06805579e1bf040bf3e57a1`.

At that baseline, `origin/MODERN_INPUT` was
`b893571403d8fc8a6e5d114a37b9024f9972e3ad`, an ancestor; the local branch was
nine commits ahead and had no tracked or untracked work. The newer commits
include the R17R11 NIC admission policy, its build and QAC runners, and its
qualification evidence. Existing ignored R17 outputs and detached candidate
worktrees were preserved. The marker remains
`.phase-modern-input: last_completed=INPUT2; next_expected=INPUT3`; it was not
changed because the xHCI gates did not pass.

R17R10's final safety follow-up is `R17R10_QUALIFICATION_BLOCKED`. It records
degraded QAC evidence, no accepted exclusive boot, disabled/unavailable xHCI
translation, and unknown xHCI firmware handoff and drain. R17R10 is the latest
prior xHCI qualification document; the newer R17R11 NIC report is a distinct
scope and supplies no xHCI DMA qualification.

## Disk Manager dependency-contract assessment

The three requested Disk Manager reports and their related source were read
without modification. Their core contract agrees with this checkout: software
controller state, BME readback, a zero software in-flight count, and VT-d
invalidation do not independently prove that already-issued PCIe writes have
settled. On failure, mappings and allocations must stay quarantined.

| Boundary | Disk Manager reference | Modern Input at the reviewed HEAD | Compatibility decision |
|---|---|---|---|
| xHCI lifecycle | `XhciControllerSession` orders claim, stop, mapping, transport, and close, but has no boot caller | `kernel/core/xhci.cpp` is reached from the actual boot path and owns the older controller, enumeration, and HID implementation | Keep Modern Input as the eventual owner. Do not add a second controller or transport. The session is a useful contract reference, not a drop-in provider. |
| PCI requester ownership | `PciXhciOwner` gives a generation-bound claim and quarantine model | xHCI scans PCI configuration directly and has no lifecycle-wide claim token or reset/removal generation | A central serialized PCI service must supply identity, topology, BAR lease, generation, and exclusive claim before MMIO. Diagnostic selection is not an ownership claim. |
| DMA allocation and mappings | `XhciDmaWorkspace` registers pinned allocations and IOVAs with directions and retains failed revocations | The xHCI workspace is static kernel storage translated to physical addresses. `iommu_service` and `iommu_manager` record software domains and prepared mappings; they do not make device-visible mappings or turn on translation | Reuse the Modern Input allocation/IOMMU service only after it owns a real mapper. Do not copy the Disk Manager workspace as a parallel registry. |
| VT-d routing and shared units | DMAR routing, membership checks, and a backend exist, with whole-unit authorization required for global replacement/invalidation | DMAR/IVRS parsing and diagnostics exist; no production xHCI backend, effective alias census, complete active-requester inventory, or shared-unit authorization is connected | Consolidate behind one kernel remapping-unit owner. Ownership of xHCI alone cannot authorize replacement or invalidation affecting other requesters. |
| Firmware handoff | `XhciOwnership` implements a callback-driven handoff and stop protocol | `acquire_ownership()` walks extended capabilities, requests OS ownership, waits with a bound, disables legacy SMI enables, and reads control state back | Keep the existing protocol logic, but bind it to a trusted current PCI claim and generation. Missing USBLEGSUP is not evidence of released firmware or drained transactions. |
| Stop and independent drain | Session asks for controller settlement, BME readback, and a separate platform fence; failure retains resources | Existing stop checks controller registers and BME. No production settlement/fence producer or PCIe fabric completion observation is connected | Do not adapt a success callback around HCHalted/BME. A real platform operation and evidence source are prerequisites. |
| Revocation and lifetime | Registered IOVAs are invalidated before pages are unpinned; uncertain state is quarantined | Software IOMMU records can be retired, but no active device mappings exist to invalidate and there is no proven xHCI fabric drain | Keep allocations and authority unavailable until a production fence and hardware invalidation completion can be observed. |

The smallest reusable design is one Modern Input controller/PCI/IOMMU owner
that binds the existing xHCI lifecycle. Copying Disk Manager's driver,
workspace, or VT-d owner would duplicate authority without supplying the
missing hardware evidence.

## Production boot path and lifecycle trace

The current AMD64 boot path has a reachable production caller:

1. `kernel/core/main.cpp` initializes boot resource and DMAR observations and
   calls `kernel::usb::xhci::controller::init()`.
2. `kernel/core/xhci.cpp::find_xhci_controller()` scans PCI configuration and
   selects an xHCI BDF. It does not claim the function through a shared PCI
   owner or bind a generation-safe BAR lease.
3. `validate_bar()` enables memory decoding when needed, maps the BAR through
   the kernel MMIO mapper, validates its extent, and captures register access.
4. `acquire_ownership()` performs the legacy capability/semaphore path when
   present. It does not record a provider-owned ownership generation. If the
   extended-capability pointer is zero, the current code records
   `NoCapability/NotRequired`; that is not an independent firmware-release or
   DMA-drain observation.
5. `halt_controller()` requests Run/Stop clear and checks halt state. The
   path then clears PCI BME and reads it back.
6. `reset_controller()` writes HCRST and waits for reset completion and CNR
   clear. Only after this reset does `validate_dma_prerequisites()` evaluate
   addressability and ownership. It marks isolation unknown and has no
   hardware mapping verifier, so it denies DMA before BME is re-enabled.
7. If admission were to pass, the current code would set up static DCBAA,
   command/event rings and other structures, enable BME, publish ERST, start
   the controller, and read root-port state. The current DMA policy does not
   pass this gate.
8. `main.cpp` later attempts enumeration. The input manager initializes USB
   HID and the boot path calls `start_hid_keyboard_reports()`. R17R10 records
   native USB HID and pointer interaction as unqualified.
9. There is no production shutdown path that closes every endpoint, accounts
   for inherited and delayed events, proves fabric completion, invalidates
   real requester mappings, and only then releases rings.

The Disk Manager `XhciControllerSession::initialize()` and
`XhciPlatformBinding` have no counterparts or caller in Modern Input. A
repository source search found no Modern Input session provider, PCI xHCI
owner, or independent drain/fence implementation. Hosted tests do not change
that boot reachability result.

## Ownership, DMA, and shared-DRHD result

The existing legacy handoff helper has bounded xHCI extended-capability
traversal, BIOS/OS semaphore handling, timeout reporting, SMI-enable
considerations, and register readback. These are useful controller-protocol
pieces. They do not prove safe inheritance settlement, generation-safe
ownership, or completion of transactions already in flight.

The controller can report Run/Stop clear, HCHalted, CNR clear, CRCR.CRR clear,
and PCI BME clear by readback. Those facts can stop further controller work
and prevent new bus mastering after the transition. No current provider
observes that previously issued requests have completed at the PCIe fabric.
No late-event or reset-race producer establishes an independent fence. A
software counter, halt, reset, or BME readback cannot substitute for that
missing guarantee.

The current IOMMU service explicitly describes its operations as software
reservations. Its allocate/map/unmap bookkeeping does not install requester
context/page tables or provide hardware invalidation completion. R17R10's
recorded xHCI status was `VTD_TRANSLATION_DISABLED_MAPPING_UNAVAILABLE`; no
translation root, requester mapping, or xHCI device-visible IOVA was
established.

The R17R10 Q35 observation reported xHCI at `00:03.0` (`1b36:000d`) and a
candidate DRHD at `FED90000`. The central service route was unsupported while
a separate diagnostic resolved a candidate route. Effective requester aliases
and complete affected-unit ownership remain unverified. The observed xHCI
route and candidate DRHD do not authorize changing translation state for
other requesters. This checkout has no live shared-unit preservation or
serialized hardware invalidation provider for this path.

Therefore Gates A through E are:

| Gate | Result | Reason |
|---|---|---|
| A — trusted ownership and independent fence | **BLOCKED** | No production provider claim, inherited-state settlement, shared-unit authority, or independent fabric drain |
| B — active requester translation | **NOT RUN** | Gate A failed; no hardware mapping or VT-d enable attempt |
| C — authorized xHCI DMA | **NOT RUN** | Gate B failed; no xHCI transaction was submitted |
| D — IOMMU-denied DMA | **NOT RUN** | Gate B failed; no unauthorized transaction or hardware fault evidence |
| E — revocation | **NOT RUN** | No active xHCI mapping/session existed to revoke |

The exact missing capability is a kernel-owned provider operation that can
prove, for the current claimed requester and generation, that new submissions
are closed, controller command/endpoint/event activity is settled, PCI bus
master state is read back, and all previously issued DMA transactions have
completed or are blocked by a verified platform guarantee. It must work with
the complete affected DRHD requester/alias inventory, report hardware
invalidation completion, and retain all potentially reachable allocations on
any uncertain step. No such operation or trustworthy platform readback exists
in this checkout. Safe denial is preserved.

## Regression and build qualification

At source HEAD `6ca754a6a32b7b33b06805579e1bf040bf3e57a1`, the current
`scripts/run-input3d-r17r11-hosted.ps1` passed all 20 hosted executables. The
counted checks/assertions total 2,693, plus the USB controller foundation
test, which reports pass without an assertion total:

| Suite | Fresh result |
|---|---:|
| NIC admission: missing, restricted, and authorized modes | 40 each |
| Requester handoff | 31 |
| AHCI observer | 443 |
| PCI resource contract / firmware resources | 33 / 117 |
| IOMMU manager / ownership model / service / trusted ownership | 977 / 81 / 27 / 71 |
| VT-d offline image / qualification / Intel DMAR | 52 / 48 / 92 |
| xHCI / USB controller / HID / keyboard / input manager | 330 / PASS / 27 / 56 / 25 |
| Modern Input diagnostics | 163 |

The 26-check R17R11 requester-policy/source-order test and 20-check QAC
policy test also passed. These verify software admission rules and source
ordering. They do not implement or qualify xHCI ownership, ring drain, shared
unit membership, active translation, or hardware DMA enforcement. No new
xHCI provider, fencing, shared-unit, or boot-admission fixture exists.

A fresh AMD64 freestanding build passed with
`GXOS_INPUT3D_DIAGNOSTICS=1`, `GXOS_INPUT3D_SKIP_PCI_AUDIO=1`, and
`GXOS_INPUT3D_R17R11_NIC_RESTRICTED=1`. It used the repository-documented
POSIX-shell Makefile environment (`OS=Linux`, `MAKEFLAGS=LD=ld`) and wrote
under `out/input3d-r17r11-xhci/kernel-amd64/`. The first attempt with the
Windows shell mode failed in Makefile directory recipes before source
compilation; the corrected invocation passed. The build has existing compiler
warnings, including an array-bounds warning in `kernel/core/shell.cpp` and
unused-parameter warnings.

A fresh UEFI x64 Release bootloader rebuild also passed into the same new
R17R11 evidence directory. MSBuild reported existing option-override warnings
for `/sdl` versus `/GS-` and `/Oi` versus `/Oi-`. No ISO was packaged and no
guest boot followed because the xHCI prerequisite failed.

The fresh hosted binaries, suite log, AMD64 build log and kernel outputs, and
UEFI build log and output are under
`out/input3d-r17r11-xhci/`. `SHA256SUMS.txt` in that directory records the
complete file manifest for these artifacts and this report. The older
`out/input3d-r17r11/` and candidate worktrees were preserved.

No fresh normal-profile storage guest regression was run. No USB Mass Storage
operation was enabled or qualified by this work; BOT/UAS and filesystem
authorization remain separate from HID. The hosted HID/input regressions
passed, while real xHCI HID remains unqualified. The Disk Manager repository
was not modified.

## QAC and physical boundary

A fresh read-only QAC 2.0.0 census reported the coordinator online (PID
24504), zero QEMU processes, zero reservations, zero managed sessions, zero
queued requests, and zero blocked requests. `status`, `list`, and `queue` all
returned success. This census was not treated as an owner-verified exclusive
grant: the existing R17R11 NIC candidate had already been marked degraded for
an incomplete QAC process census, and an empty presentation does not resolve
that classification gap. No reservation was requested, no process was
started or stopped, and QAC state/code was untouched.

Physical xHCI DMA, experimental physical boot, USB HID qualification, USB
storage, SATA/NVMe access, USB flashing, firmware changes, and disabling IOMMU
protection remain unauthorized. The prior SPARE-CAR-PC desktop observation
is boot/graphics evidence only.

## Git and next milestone

The xHCI report is the only tracked change from this review. Existing local
R17R11 commits are retained; no reset, clean, stash, rebase, or history rewrite
was done. The branch remains `MODERN_INPUT`. The configured remote ref was
still an ancestor at the reviewed baseline; no push was attempted. Previous
SSH public-key failure leaves live remote synchronization unverified.

Disk Manager reintegration is **not ready**. Before it can consume a Modern
Input xHCI interface, the next milestone must add the central PCI requester
claim/generation service, complete shared-DRHD ownership and preservation,
registered device-visible IOVA mappings with hardware invalidation evidence,
and an independent controller/fabric drain provider. Connect those operations
to the existing boot caller behind a virtual-only admission profile, add
failure and retention tests, then qualify Gate A. Keep B–E blocked until A
passes. A QAC guest must wait for a fresh owner-verified admission census. Do
not advance the marker or recommend physical xHCI from the current evidence.
