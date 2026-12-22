# DM38-6R4 — Serialized xHCI ownership and DMA fencing

**Outcome B — `DM38_XHCI_FENCING_PARTIAL`.** DM38 remains active.
The hosted ownership and allocation work is available. No live xHCI transport
is connected to it, and no virtual DMA enforcement has been demonstrated.
Physical testing remains unauthorized.

## Baseline and custody

The checkout started at `a0dd557a17de68946af012de405c561b9404e7f5` on
`DISK_MANAGER_IMPROVEMENTS`. Tracked files and index were clean, with no
untracked files. Git reported 6,446 ignored files and five local commits ahead
of the cached upstream. No Git operation was in progress. Object checking
passed. The remote SSH query failed with public-key authentication. Current
remote ancestry could not be established, so no push was attempted.

The final commit and artifact hashes are recorded in the evidence directory
`E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm38/dm38-6r4-xhci-dma-fencing/`.
Historical evidence was left unchanged. The Modern Input checkout was read
at `4dd4e09de034f5c7253c42e1a2ee70604c07023a` on `MODERN_INPUT` and
was not edited.

## QAC census

The retained R3 queued attempt named reservation
`1816cf3bb4704f0084cc1fd1b63330dd`. Its coordinator events show an
exclusive grant, an incomplete census, restoration, and owner exit before
launch. No child identity was recorded for that reservation. Other retained
status snapshots show managed guideXOSServer children, including PID 21124
and PID 15764, with their executable and start times. Those snapshots do not
identify the process responsible for the incomplete census.

The coordinator uses process enumeration and `MainModule` to identify
QEMU. An inaccessible or racing process can produce an incomplete census.
The retained event does not preserve the underlying PID or exception, so
the specific historical cause cannot be established. The reported PIDs were
absent in the current CIM query. QAC 2.0.0 reported zero reservations,
zero managed sessions and zero queued reservations. The CLI listed no QEMU
processes and the independent CIM query found none. No process was terminated,
no coordinator files were changed, and no recovery was required by the
current coordinator state. The historical identity gap remains documented.
No new guest was launched because production prerequisites remain missing.

## PCI ownership

The boot PCI census publishes a unique xHCI function to the kernel owner
only when the census is complete. Publication performs no MMIO or BME writes.
The owner serializes claim, completion, observation, invalidation and release
using an interrupt-aware kernel lock. It checks BDF, vendor, device, class,
enumeration and owner identity against live configuration reads. A claim is
reserved before controller access. Completion requires a fresh quiescent
controller protocol observation and derives address width from HCCPARAMS1.
Failed hardware validation or explicit invalidation quarantines the claim. PCI release requires
the matching revoked DMA registry handle under the DMA service lock.

Hosted tests exercise simultaneous claims, wrong BDF and generation, wrong
owner, incomplete acquisition, identity changes, invalidation and double
release. The single-function boot publication does not yet provide runtime
PCI re-enumeration or reset notifications. PCI configuration mechanism 1
access by other legacy paths is not yet covered by a common configuration
lock. No live driver dispatch or BME activation is registered.

## DMA structures and lifetime

The workspace adapter follows the read-only Modern Input layout. It allocates
command and event rings, ERST, DCBAA, input and output contexts, EP0 and HID
transfer rings, control and HID buffers, and optional scratchpad array and
storage through the existing owned-page ledger and requester registry. Each
allocation records CPU address, physical backing, IOVA, direction, owner,
region identifier and length. The registry checks mapping generation,
alignment, width and overlap. Scratchpad entries contain IOVAs. Descriptor
permission checks use the active registry. Partial allocation and mapping
failures retain resources until revocation succeeds. The bounded pool can
reject larger scratchpad requirements.

The adapter is compiled with the kernel and exercised with the production
registry and page ledger in hosted tests. There is no running xHCI transport
consuming the views or programming hardware. No actual ring DMA, endpoint
settlement or controller activation is established. A kernel dispatcher must
serialize the workspace lifetime and connect the existing transport before
these structures can be used.

## Stop, fencing and VT-d

Registry operations are serialized by the DMA service lock. The xHCI protocol
checks firmware semaphore and register readback and requires independent
settlement and fencing callbacks. Revocation stops the controller before the
platform fence, checks unit authorization again, and requires VT-d drain
capabilities and completed invalidations. Failed operations retain the
quarantined resources. The register invalidation engine uses global
invalidation, so its authorization must cover every affected requester.
Hosted tests reject missing drain capabilities and loss of shared-unit
authorization.

The production platform still lacks a verified DRHD-wide requester inventory,
safe takeover authorization, independent fabric drain evidence, and a
controller-specific command/endpoint/event settlement producer. Global
invalidation can affect other devices. No unit-wide transition is authorized
without proof that all affected requesters are controlled. No production
platform hooks currently establish those conditions. Firmware handoff,
halt, translation enablement, hardware fault reporting and invalidation
completion have only hosted register-fixture coverage in this continuation.

## Qualification

Hosted xHCI ownership 91/91, VT-d production 65/65, DMA authority 101/101,
DMA lifecycle 138/138, offline VT-d 52/52, PCI diagnostics 12/12, ACPI handoff
6/6, DMA memory 10/10 and new integration 56/56 passed. Storage passed
1,538/1,538, including 249 USB Mass Storage checks. Modern Input xHCI 330,
HID 27, keyboard 56, input manager 25, diagnostics 163, IOMMU 977 and trusted
ownership 70 passed. Additional hosted input regressions passed.

AMD64 freestanding and both UEFI x64 Release profiles built. Desktop build
results and hashes are recorded in the evidence package. The desktop build
uses an isolated source archive with the working changes overlaid and the
existing TLS dependency linked. No generated guest images are committed.

All virtual enforcement scenarios A–E are **NOT RUN** for this candidate.
There is no authorized DMA completion, denied DMA fault, stale transaction,
hardware invalidation or final-candidate storage guest evidence. The prior
R3 guest results remain historical. No exclusive QAC grant was requested for
this candidate because production prerequisites were unmet.

## Storage and next continuation

Physical-reconnaissance storage policy remains unchanged. VirtIO block,
ATA/IDE, AHCI, NVMe, USB BOT/UAS, SCSI storage, automount, repair and proof
operations remain denied. `NVME_WRITE_PROVEN=0` and
`NVME_FLUSH_PROVEN=0`. No physical device, disk, firmware or USB media was
tested or modified.

DM38-7 concurrent HID is **not technically eligible**. Next, connect the
existing xHCI transport to the owner and workspace, serialize actual PCI
configuration and submission operations, implement verified unit-wide
ownership and independent drain, and prove endpoint/command/event settlement.
Then obtain a new exclusive QAC grant for each bounded disposable virtual
scenario. Capture hardware translation, authorized completion, denied faults,
revocation and normal storage regression on the same candidate. Physical
qualification requires separate authorization.

Keep `.phase` at `last_completed=DM37` and `next_expected=DM38`.

## DM38-6R4R1 follow-up

The [bounded transport report](DISK_MANAGER_PHASE_DM38_6R4R1_LIVE_XHCI_DMA_ENFORCEMENT.md)
records the controller session and hosted ring lifecycle checks. Shared-unit
fencing and virtual enforcement remain unqualified.

## Follow-up on `e5142bb1391d5afffbc3434f3c33c9e18551661a`

The checkout already contained the R4 commit when this continuation began.
The requested `a0dd557a17de68946af012de405c561b9404e7f5` is its parent.
The index and worktree were clean, with no untracked files or pending Git
operation. The cached upstream matched HEAD. A fresh SSH `ls-remote` did not
finish within the observation window and was interrupted. Remote state remains
unverified and no push was attempted. No history was rewritten.

The workspace now initializes command and transfer link TRBs and the ERST
using registry-backed IOVAs. It can bind one output context to a valid slot
only after the active registry permits the DCBAA and context accesses. This
is hosted structure initialization. The running controller transport is still
unconnected, and these structures have not been consumed by hardware.

The live QAC 2.0 coordinator reported zero reservations, managed sessions,
queued requests and QEMU processes. An independent Windows process query found
no QEMU processes. No process or coordinator state was changed. The retained
R3 reservation record does not identify the process responsible for its
incomplete census. The historical cause remains unknown. No exclusive grant
was requested because the production fencing prerequisites remain unmet.

The outcome remains `DM38_XHCI_FENCING_PARTIAL`. PCI serialization and the
register protocol have hosted coverage. Firmware handoff, halt and drain have
no new hardware evidence. The production driver still needs to consume the
workspace, serialize configuration and submissions, settle endpoints and events,
and establish independent fencing and ownership of all affected DRHD
requesters. Translation enablement, authorized DMA, denied DMA faults, hardware
invalidation and stale authority rejection remain unproven. Scenarios A–E
were not run. DM38-7 remains ineligible and physical testing remains prohibited.

Hosted results in this continuation include xHCI ownership 91/91, production
VT-d 62/62, DMA authority 101/101, DMA lifecycle 138/138, offline VT-d 52/52,
PCI diagnostics 12/12, workspace integration 70/70, ACPI handoff 6/6, DMA memory
10/10 and storage 1,538/1,538. Read-only Modern Input tests passed for xHCI
330, HID 27, keyboard 56, input manager 25, diagnostics 163, IOMMU manager
977, IOMMU service 27 and trusted ownership 70. AMD64 and both UEFI Release
profiles built in isolated output directories. Desktop build evidence and
SHA-256 hashes are recorded with the follow-up artifacts.

The desktop `build.bat` passed in an isolated source copy using the existing
TLS dependency. Build warnings remain. The follow-up logs and `sha256.json`
are in `E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm38/dm38-6r4-xhci-dma-fencing/followup-38d4eb63c99448cc9ab01341a1f65ac2/`.
The final QAC census again reported zero reservations and zero QEMU processes.
No virtual or physical guest was launched in this follow-up.
