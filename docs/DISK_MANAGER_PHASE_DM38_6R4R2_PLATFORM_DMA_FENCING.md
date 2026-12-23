# DM38-6R4R2 — Platform DMA fencing

**Outcome B — `DM38_PLATFORM_FENCING_PARTIAL`.** DM38 remains active.
The boot census and VT-d admission checks now reject untrusted membership.
Independent platform drain and a production virtual admission provider remain
unavailable. No virtual DMA or physical controller qualification is claimed.

## Provenance

The checkout began on `DISK_MANAGER_IMPROVEMENTS` at
`0837dc4e5bf10e1c5b890c55645289633faaa516`. The tracked worktree and index were
clean, with no untracked files or pending Git operations. Four ignored status
entries covered existing generated/dependency directories and files. The cached
upstream matched HEAD, with zero commits ahead or behind. Connectivity checking
passed and reported four dangling blobs. A fresh SSH `ls-remote` failed with
public-key authentication, so the actual remote tip remains unverified. No
credentials or history were changed and no push was attempted.

## Admission dependencies

| Production location | Authority and rejection | Evidence needed | QAC |
|---|---|---|---|
| `usb_hci.cpp:783`, `publish_boot_xhci` | Unique boot PCI identity, no claim or MMIO | Complete census, current owner and generation | Read-only census possible |
| `xhci_controller_session.cpp`, `initialize` | Platform admission and BAR binding absent; returns false | Trusted virtual boundary, exclusive PCI claim, firmware handoff and mapped BAR | Blocked |
| `xhci_ownership.h`, `quiesce` | Stop requires settlement, BME readback and independent fence; returns `FenceFailed` or earlier result | Controller and fabric completion evidence | Register fixture only |
| `dma_authority.cpp`, `initialize_vtd_backend` | Unit operation denied when membership or platform authorization fails | Matching PCI census, DRHD resource and ownership of every affected requester | Census testable |
| `vtd_backend.h`, `isolated` / `drain` | Denies mapping or revocation without current identity, membership, platform authorization and drain | Healthy translation, current ownership, independently completed drain | Hosted negative tests only |
| `vtd_unit.h`, `synchronize` | Global invalidation must complete and retain healthy status | Hardware completion and fault readback | Register fixture only |

The production call chain remains boot census → PCI publication → a future
`XhciControllerSession::initialize` → PCI claim and controller protocol →
`initialize_vtd_backend` → registry discovery, workspace mapping and transport
start. No production boot call starts the session. The platform binding has no
registered implementation. A test setting cannot establish virtual isolation.
The current boot path never calls `initialize`, so there is no fresh runtime
requester BDF, DRHD address or failure code to report. The table describes
the source-level rejection points. Most return `false`; the ownership protocol
also records its `XhciResult`. A new guest must capture the actual BDF, unit,
register state and transition once admission is independently available.

## Membership and serialization

`vtd_membership.h` captures segment-zero PCI functions, bridge bus numbers,
identity, command and class. It reconstructs paths from observed bridges,
resolves explicit and include-all DRHD routes, checks declared PCI scopes,
rejects ambiguous coverage, overlapping register windows, missing topology,
unsupported segments and capacity exhaustion. The boot generation is fixed
until a lifecycle-aware enumerator can replace it safely. Fresh snapshots must
match the boot snapshot. Only the owned target may change BME. The existing
PCI owner rechecks the target identity and claim. Other functions on the unit
with BME set block takeover. BME is a potential activity indicator and cannot
prove that earlier transactions have drained. Inactive unowned functions still
require independent platform fencing. RMRR restrictions remain in force.

The existing DMA service lock serializes registry map, revoke and VT-d
operations. PCI MSI configuration transactions and the AMD64 USB census now
share an interrupt-aware configuration lock. Other legacy direct CF8/CFC
accesses remain outside that lock. Runtime device removal/reset notifications
and shared active-domain preservation remain unimplemented. The single-domain
VT-d image cannot safely replace another active requester's mappings. The
platform authorization callback remains mandatory, and membership alone never
authorizes a unit-wide transition. Repeated full censuses under the service lock
also need a bounded lifecycle-aware replacement before runtime use.

## Drain and resource ordering

The existing session blocks submissions and completes Disable Slot while the
controller can respond. The ownership protocol requests halt, checks halted
and command-ring state, checks transport settlement and pending event ownership,
then clears BME with readback. The platform fence must establish independent
completion before the VT-d engine performs context-cache and IOTLB invalidation
with both supported drain flags. Synchronization now checks health again after
invalidation. The backend rechecks membership and authorization. Each mapping
is removed and invalidated before its pages are unpinned. Failed revocation
quarantines authority and retains potentially reachable allocations.

The command/event rings, ERST, DCBAA, input/output contexts, scratchpads, EP0
and HID rings and buffers retain their registry-backed IOVAs and ownership.
The platform fence producer is still absent. Halt, BME clear, software
settlement and VT-d invalidation cannot independently establish completion of
transactions still in the PCI fabric. No allocation is released on that basis.

## Qualification

Hosted xHCI integration 315/315, ownership 91/91, DMA authority 101/101,
lifecycle 138/138, offline VT-d 52/52, production VT-d 66/66, new membership
22/22, PCI diagnostics 12/12, ACPI handoff 6/6 and DMA memory 10/10 passed.
Storage passed 1,538/1,538, including 249 USB Mass Storage checks. Modern Input
xHCI, HID, keyboard, input manager, diagnostics, IOMMU manager, service and
trusted ownership regressions passed. These are hosted results.

AMD64, both UEFI x64 Release profiles and `build.bat` completed successfully
in an isolated source copy. Build warnings remain.
The original interrupted `build.bat` log contains warnings and ends before
completion, without a recorded exit status or definitive interruption cause.
The fresh `build.bat` returned 0. Its successful completion does not establish
the cause of the earlier interruption.

QAC was online with one managed session and one managed QEMU process during
preflight. Its owner and reservation were left untouched. No exclusive grant
was requested because platform prerequisites remain unqualified. An intermediate
census was clear. The final census showed a new managed session and one QEMU
process belonging to another owner. That session was left untouched.
Scenarios A–E
are **NOT RUN**. Authorized, denied and revoked DMA remain **NOT PROVEN**.

Evidence is under
`E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm38/dm38-6r4r2-platform-fencing/`.
The directory contains build and test logs, QAC census, final Git provenance
and a SHA-256 manifest.

## Safety boundary and next work

Physical reconnaissance continues to quarantine VirtIO block, ATA/IDE, AHCI,
NVMe, USB BOT/UAS, SCSI block operations, automatic mounting, repair,
initialization, formatting and storage proofs. `NVME_WRITE_PROVEN=0` and
`NVME_FLUSH_PROVEN=0` remain in force. Physical xHCI, DMA, disk access, USB
flashing and firmware changes remain unauthorized. The prior SPARE-CAR-PC
desktop observation provides no HID qualification.

DM38-7 is ineligible. The next engineering work is a lifecycle-aware PCI
owner covering all configuration access, a shared-domain preservation and
fencing contract, independently verified fabric completion, and a narrowly
authorized virtual diagnostic/HID boot provider. Only then obtain a new
exclusive QAC grant and qualify actual authorized, denied and revoked DMA and
normal storage on disposable guests. Keep `.phase` at DM37 → DM38.
