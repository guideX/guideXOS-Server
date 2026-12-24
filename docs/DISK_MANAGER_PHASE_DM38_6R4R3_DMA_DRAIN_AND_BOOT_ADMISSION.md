# DM38-6R4R3 — Independent xHCI DMA drain and production boot admission

**Outcome B — DM38_DMA_DRAIN_BLOCKED.** Existing hosted ownership, transport,
DMA registry and VT-d checks pass. The live AMD64 boot path still has no
production xHCI session caller or platform binding. That leaves no trusted BAR
owner, no complete shared-DRHD takeover authorization, and no independent
producer for the required DMA fabric fence. No controller was started. Gates
B–E and all hardware DMA results remain NOT RUN. DM38 remains active.

## Starting repository state

| Item | Observed |
|---|---|
| Branch and starting HEAD | DISK_MANAGER_IMPROVEMENTS at 0c4fbef738367db9a8b92402a42c020271dca654 |
| Expected starting HEAD | Match |
| Phase marker | last_completed=DM37; next_expected=DM38 |
| Tracked/index/untracked state | Clean |
| Ignored state | guideXOSServer.exe, kernel/build/, out/, third_party/mbedtls/ |
| Existing worktrees | The primary checkout only |
| Pending Git operation | None |
| Local cached upstream | 0837dc4e5bf10e1c5b890c55645289633faaa516; local branch was two commits ahead and that ref was an ancestor |
| Live GitHub branch | Read-only GitHub API reported 0c4fbef738367db9a8b92402a42c020271dca654, matching local HEAD |
| Git object check | git fsck --full --no-reflogs exited 0; it reported four dangling blobs and no integrity errors |

The two pre-existing local commits were retained: 7ab35a99661ae2b3fe4a1fcf72efb3080021c204 and 0c4fbef738367db9a8b92402a42c020271dca654. The live branch check used [GitHub](https://github.com/guideX/guideXOS-Server/tree/DISK_MANAGER_IMPROVEMENTS); no SSH retry or push was made. Validation ran in detached checkouts at the exact Server HEAD and at the current Modern Input HEAD b893571403d8fc8a6e5d114a37b9024f9972e3ad. The primary checkout was not used for builds.

## Production call graph and admission blockers

The actual boot path does not call the candidate transport. In kernel/core/main.cpp, UEFI boot reserves software DMA-pool records and parses the firmware DMAR table, then logs that translation is inactive. In physical-reconnaissance mode, main calls the read-only PCI census. That census publishes a unique xHCI identity but explicitly grants no DMA authority and performs no BAR MMIO or PCI command write. The storage boot policy skips its controller callback in reconnaissance mode. The normal-profile callback still reaches the existing AMD64 UHCI USB Mass Storage path; it does not start the xHCI transport.

The only call to XhciControllerSession::initialize is its definition. There is
no production caller or registered XhciPlatformBinding. The code behind that
unconnected entry point has a clear prospective chain: PCI claim, validated
BAR binding, xHCI ownership protocol, controller quiesce, PCI-owner completion,
VT-d backend initialization, requester discovery, registered workspace IOVAs,
then transport start. Because the first binding is absent, none of these
transitions is observed at boot.

| Production entry point | Existing behavior | Missing condition and result |
|---|---|---|
| kernel/core/main.cpp:801–813, DMA pool and DMAR setup | Reserves the pool and parses DMAR metadata | Does not establish a PCI owner, install mappings, or enable VT-d; boot log says translation inactive |
| kernel/arch/amd64/usb_hci.cpp:772–828, PCI census and publish_boot_xhci | Captures a unique requester identity in the reconnaissance census; makes no MMIO or BME change | No claim, BAR lifetime, runtime re-enumeration, or session dispatch |
| kernel/core/xhci_controller_session.cpp:54–84, initialize | Requires admitted and bind callbacks, then claims, quiesces, initializes VT-d, prepares workspace, and starts transport | No production binding or boot caller; returns before hardware admission |
| kernel/core/xhci_ownership.h:163–195, quiesce | Closes submissions, requests halt, checks RS/HCHalted/CNR and CRCR, asks settlement, clears BME with readback, then asks an independent fence | Settlement and fence have no production producer; HCHalted/BME alone are explicitly insufficient |
| kernel/core/vtd_backend.h:79–120, isolated and drain | Revalidates identity, route, membership, authorization, controller drain, platform drain, and unit invalidation | Platform authorization/drain callbacks and safe unit-wide ownership are not provided |
| kernel/core/dma_authority.cpp:142–179, initialize_vtd_backend | Requires current membership, a matching DRHD resource and platform authorization before mapping the VT-d unit | No platform authorization provider; translation never becomes active in the guest |
| kernel/core/xhci_live_transport.cpp:127–148, close_submissions and settled | Disables the one managed slot with a completed command and checks the halted controller and next event slot | Covers only the connected bounded transport; does not establish absence of later fabric DMA without the independent fence |

The earlier R4R2 gaps therefore remain exact: no independent platform drain,
no trusted production boot admission provider, no safe unit-wide takeover of
all requesters, no live VT-d enablement, and no QAC evidence of authorized,
denied or revoked DMA. R4R2's 22/22 membership checks and 66/66 production
VT-d fixture checks validate software decisions only.

## Ownership and drain assessment

The xHCI protocol defines a conservative sequence. It first closes submissions.
For the connected transport, close_submissions refuses a busy transfer and
requires a successful Disable Slot command while the controller can still
respond. The software tracks one slot and endpoint. The later settle check
requires the command ring not running, HCHalted set, CNR clear, no busy or
allocated slot, and no event at the current dequeue position. Before transport
startup, however, the platform settle callback must account for inherited
firmware command, endpoint, event and ring activity; this callback is absent.

The ownership protocol then observes Run/Stop clear, HCHalted set, CNR clear,
and CRCR.CRR clear. It clears PCI Bus Master Enable and reads the command word
back. Only after these observations does it require the independent platform
fence. BME clear prevents future bus mastering by the function; the xHCI
register state and software counters do not prove that previously issued
transactions have left the fabric. No PCIe transaction-pending observation or
other fabric-completion producer is connected. Bounded polls limit waiting;
they do not convert a timeout into proof of quiescence.

The PCI owner lock serializes its own claim and state operations, but does not
cover every existing direct CF8/CFC transaction. R4R2 records a shared lock for
the MSI and USB census paths while other legacy PCI accesses remain outside
it. A BME update cannot be treated as a lifecycle-wide serialized transition
until all requester configuration access and removal/reset notifications use
the same owner path.

The protocol fails closed: halt, settlement, BME write/readback, fence,
ownership-generation, and VT-d synchronization failures do not grant the
quiescent state. The session abort invalidates the PCI claim while retaining
its lifetime object. Workspace revocation retains/quarantines mappings when
the backend cannot finish the controller and unit drain. No identity-DMA
fallback exists in this path. Hosted failure fixtures cover halt timeout,
unsettled/pending command state, BME failure, fence failure, stale generation,
wrong ownership, completion timeout/unexpected completion, unreadable status,
and invalidation timeout. Those fixture cases passed in the listed hosted
totals. There is no dedicated post-halt late-event or unexpected-reset
qualification, and no fixture result demonstrates hardware drain.

## Shared DRHD and registered ring ownership

DM38-6R4R2's vtd_membership production helper remains in place. It captures
the segment-zero PCI/bridge census, resolves explicit and include-all DRHD
routes, checks requester identity and topology against the boot generation,
and rejects ambiguous or incomplete membership. The backend also rechecks
membership and authorization before installation and revocation.

The VT-d unit engine issues global context/IOTLB invalidations. Therefore a
single xHCI requester match does not authorize replacing the unit tables or
invalidating another requester's mappings. The current code requires the
platform authorization and drain callbacks to establish ownership and safety
for every affected requester. Those callbacks have no production provider.
Inactive BME readback is not proof that a different requester has no earlier
outstanding transaction. The virtual address of any target was not hardcoded.

The existing workspace maps command and event rings, ERST, DCBAA, input/output
contexts, scratchpad array/buffers, EP0 and HID rings, and transfer buffers
through the requester registry. The live transport publishes those registered
IOVAs and hosted integration covers 315 checks. The session is not called at
boot, so no ring/context IOVA, mapping permission, generation, or lifetime was
observed by an xHCI device.

## Staged qualification result

| Gate | Result | Evidence |
|---|---|---|
| A — Production ownership and independent fence | BLOCKED | No production session caller or binding; no independent fabric drain producer |
| B — VT-d admission | NOT RUN | Gate A prerequisite failed; no translation enable attempt |
| C — Authorized DMA | NOT RUN | Gate B prerequisite failed; no device transaction |
| D — Unauthorized DMA | NOT RUN | Gate B prerequisite failed; no out-of-range DMA attempt |
| E — Revocation | NOT RUN | Gate A prerequisite failed; no live controller to revoke |
| Separate normal-profile storage regression | Hosted PASS; QAC NOT RUN | Storage suite 1,538/1,538, including 249 USB Mass Storage checks; no guest was launched |

No QAC reservation was requested. QAC health and a launch preflight/postflight
process census were not taken because Gate A failed and no QEMU launch was
eligible. No QEMU process, QAC reservation, ownership record or boot medium was
changed. No DMAR table is described as active enforcement. Authorized DMA,
IOMMU-denied DMA faults, hardware invalidation, stale hardware authority
rejection and final revocation remain NOT PROVEN.

## Hosted regressions and builds

All entries below were executed against the stated checked-out source. These
results are software regressions and do not qualify hardware DMA.

| Suite | Result |
|---|---:|
| xHCI transport integration | 315/315 PASS |
| xHCI ownership | 91/91 PASS |
| DMA authority | 101/101 PASS |
| DMA mapping lifecycle | 138/138 PASS |
| Offline VT-d image | 52/52 PASS |
| Production VT-d | 66/66 PASS |
| PCI requester membership | 22/22 PASS |
| PCI diagnostics | 12/12 PASS |
| ACPI DMAR handoff | 6/6 PASS |
| DMA memory ownership | 10/10 PASS |
| Storage manager | 1,538/1,538 PASS; 249 USB checks included |
| Modern Input xHCI | 330 assertions PASS |
| Modern Input HID | 27/27 PASS |
| Modern Input keyboard | 56/56 PASS |
| Modern Input input manager | 25/25 PASS |
| Modern Input diagnostics | 163 assertions PASS |
| Modern Input IOMMU manager | 977 checks PASS |
| Modern Input IOMMU service | 27 checks PASS |
| Modern Input trusted ownership | 71 checks PASS |

AMD64 freestanding kernel build: PASS, with NVME_WRITE_PROVEN=0 and
NVME_FLUSH_PROVEN=0. Both UEFI x64 Release loader profiles passed:
RequirePhysicalStorageReconProfile=false and true. build.bat passed. Build
warnings are preserved in the logs; they did not fail the builds. git diff
--check passed after the report was added.

## Physical and storage boundary

Physical xHCI activation, physical DMA, USB writes, attached test disks,
firmware changes, AHCI/NVMe execution and Stage B storage work remain
unauthorized. The physical-reconnaissance storage quarantine remains intact
for VirtIO block, ATA/IDE, AHCI, NVMe, USB BOT/UAS, SCSI, mounting, repair and
storage proofs. NVME_WRITE_PROVEN=0 and NVME_FLUSH_PROVEN=0 remain in force.
The normal-profile QAC storage regression was not run because the production
xHCI admission prerequisite failed.

## Artifacts, Git and next step

Evidence logs and isolated build outputs are under
E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm38/dm38-6r4r3-dma-drain/.
The directory includes the two detached validation checkouts, hosted-test and
build logs, AMD64 kernel ELF, hosted executable, both UEFI Release loader
candidates, and SHA256SUMS.txt. The manifest lists artifact paths, sizes and
SHA-256 digests. Prior DM38 artifacts and boot media were left untouched.

The report is a documentation-only follow-up. The two prior local commits and
the DM37→DM38 phase marker are retained. The new documentation commit is on
DISK_MANAGER_IMPROVEMENTS. The live remote matched the starting HEAD before
this report; no push was attempted after the previously recorded SSH
authentication failure. DM38 is not marked accepted, and DM38-7 is not
technically eligible.

The smallest justified next engineering step is a narrowly scoped virtual
qualification binding for the existing session interface. Before Gate A can
run, it must provide serialized current PCI identity/BAR ownership, a complete
shared-DRHD requester inventory and mapping-preserving takeover authorization,
and an independently justified controller/fabric drain result. Wire that
provider into the kernel boot path behind an explicit virtual qualification
profile while keeping physical xHCI disabled. Attempt Gate A only; if that
profile cannot establish those facts, keep admission denied and record the
specific unsupported hardware guarantee. Do not start Gates B–E or DM38-7
until Gate A passes.

The phase marker remains last_completed=DM37 and next_expected=DM38.
