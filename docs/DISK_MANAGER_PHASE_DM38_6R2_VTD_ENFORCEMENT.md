# DM38-6R2 — Intel VT-d translation and DMA fencing

**Outcome B — `DM38_VTD_MAPPING_PARTIAL`.** The kernel contains a bounded
legacy-mode register engine and a requester-bound mapping adapter. The firmware
DMAR handoff and the boot-time route are exercised in QEMU. No production PCI
owner or xHCI dispatcher can establish the required unit-wide ownership and
controller drain proof. Translation was never enabled in a guest. Authorized,
unauthorized and revoked device DMA remain unqualified.

DM38 remains active with `last_completed=DM37` and `next_expected=DM38`.
Physical xHCI, DMA, storage, USB flashing and firmware security changes remain
unauthorized.

## Baseline and provenance

The starting branch was `DISK_MANAGER_IMPROVEMENTS` at
`48454cee3720a24799f03db4835b7e317a6aa6ef`. The tracked and untracked
worktree was clean. Ignored material included `guideXOSServer.exe`,
`kernel/build/`, `out/` and `third_party/mbedtls/`. No Git operation was
in progress. The cached upstream was one commit behind. A fresh SSH remote
query failed with public-key authentication. Remote ancestry is unverified
and no push was attempted.

The read-only Server Modern Input checkout was clean on `MODERN_INPUT` at
`4dd4e09de034f5c7253c42e1a2ee70604c07023a`. The UEFI checkout was clean
on the same branch at `f41a59f3ee3f84d361cd25910398579ab91463d7`.
The historical E: checkout was absent. The Server DMAR parser and memory-map
ownership checks were reused. Its software IOMMU service and xHCI code
provide design references for ownership and stop sequencing. Its direct DMA
and register inspection paths do not provide a hardware translation producer.
The full xHCI and HID implementation was not imported.

## QAC census investigation

The R1 observation's `stdout.log` records reservation
`c2da60c99d1246e28aea2592b57f6d8f`, a transient incomplete census warning,
child PID 21240 and start time 2026-12-21 00:32:57.9398191 UTC. The coordinator
log recorded a verified direct child, client PID 21280. Its event history
records degraded, restored and completed states. The child exited 0 and the
reservation was released. The preflight also showed a different, verified
guideXOSServer acceptance owner holding the lane before this request was
granted. The warning is historical evidence. It is not a current recovery
condition. The live coordinator reported zero entries, sessions, queued work,
blocked work and QEMU processes before testing. No coordinator state was
edited and no process was terminated by PID.

## Firmware and routing

BootInfo v4 appends a page-backed DMAR copy and length. The loader bounds
ACPI reads to firmware ACPI reclaim/NVS descriptors, checks root and DMAR
checksums, rejects duplicate DMAR tables and maps the private copy. Missing
or unsupported data leaves the handoff absent. The kernel checks the
BootInfo checksum and loader-data ownership before parsing. BootInfo v2 and
v3 remain recognized, including v3 storage provenance.

The kernel boot census resolves only direct root-bus xHCI endpoints. It
checks PCI identity and class and uses the parsed DMAR device scope.
The routing helper also checks bridge bus registers for supplied paths.
Ambiguous routes, unsupported topology, stale identities and relevant RMRRs
are denied. All mapping and table spans must exclude reserved regions.

The Q35 guest used TCG, `default-bus-bypass-iommu=off`,
`intel-iommu,caching-mode=on,intremap=off` and `qemu-xhci,id=xhci`
with OVMF. The captured 128-byte DMAR reports 48 host address bits and one
segment-zero DRHD at `0xfed90000`, with include-all clear. The guest boot
snapshot resolved `0000:00:03.0` to that unit. The BDF is observed, never
hardcoded in routing. The controller reported command `0007`, including
BME on. Ownership remained unassigned. The boot snapshot supplies no DMA
authority or hotplug generation proof.

## Translation and ownership

`vtd_unit.h` implements bounded legacy register access through the kernel
UC MMIO mapper. It requires coherent table walks, four-level address
translation, a bounded IOTLB register offset, and an initially inactive
unit. It refuses an existing configuration. The caller must establish
exclusive unit ownership and fence every affected requester before takeover.
The engine installs the root, checks status, serially invalidates context
and IOTLB caches, requests supported drain flags, and checks completion.
Timeout or unexpected state retains the tables and leaves the unit uncertain.
It never falls back to physical DMA.

The owned image span contains a root, context, four-level second-stage
tables and bounded 2 MiB IOVA slots. Each mapping records exact backing,
direction, owner and endpoint. Slots are never reused during an image
lifetime. The existing ownership ledger pins pages before installation.
Removal clears entries and requires successful invalidation before unpinning.
An uncertain installation or removal quarantines backing. Address values
remain separate CPU virtual, physical and device-visible addresses.

The kernel registry is connected to the adapter. The kernel-only initialization
entry point requires the parsed firmware table and a platform owner with
PCI observation, unit authorization, backing checks, readiness and drain
callbacks. No production dispatcher supplies these hooks. The unit was not
started during boot. The register path and error handling were exercised
only with hosted register emulation.

The Intel register protocol follows the
[Intel VT-d architecture specification](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf).
The implementation does not support queued invalidation, scalable mode,
device-TLB invalidation, firmware takeover or shared-unit domain management.

## Enforcement and shutdown

| Gate | Result |
|---|---|
| Authorized device DMA | NOT RUN. No controller command ring uses the new backend. |
| Unauthorized device DMA | NOT RUN. No safe virtual negative transaction was submitted. |
| Hardware fault and invalidation | NOT RUN. Hosted register completion and timeout cases pass. |
| Controller quiescence | NOT RUN on hardware. Existing bounded stop requires controller settlement, BME inhibition and an independent DMA fence. No xHCI binding supplies that proof. |
| Revocation | Hosted removal, stale access denial and quarantine pass. Hardware stale DMA reuse is unproven. |

A cleared BME bit or a halted controller alone cannot establish that outstanding
DMA has settled. Failure retains affected backing. The physical controller
remains uninitialized.

## Tests and builds

| Qualification | Result |
|---|---|
| DMA contract | 101/101 PASS |
| Lifecycle | 138/138 PASS |
| Offline VT-d image | 52/52 PASS |
| Production VT-d engine and routing | 55/55 PASS with captured DMAR |
| ACPI handoff | 6/6 PASS |
| DMA memory ownership | 10/10 PASS |
| Hosted storage | 1,538/1,538 PASS including v3/v4 compatibility |
| PCI diagnostics | 12/12 PASS |
| Modern Input | xHCI 330, HID 27, keyboard 56, input manager 25, diagnostics 163, IOMMU 977, trusted ownership 70 PASS |
| AMD64, UEFI x64 normal and recon, build.bat | PASS |
| General kernel memory-management suite | NOT RUN. No standalone suite was found. DMA ownership checks and kernel boot memory initialization were exercised. |

The legacy MMIO smoke expected a removed QEMU-only mapper gate. The separate
test-harness commit replaces that source assumption with the current AMD64
fallback, unsafe flag rejection and conflicting unmap checks. A hosted range
policy test passes 8/8. No MMIO implementation was changed for this correction.

## QAC results

QAC 2.0.0 granted fresh exclusive reservations for recon, normal storage and
DMAR observation. Recon reached the desktop and Navigator smoke PASS with
storage discovery, automatic mounts and storage proof paths quarantined.
Normal mode registered the private read-only USB BOT fixture and reached
Navigator smoke PASS. The fixture and immutable hashes matched. All guests
exited 0 through QMP quit. A genuine Shell shutdown was not tested.
The final coordinator census had zero QEMU processes, reservations, sessions,
queued and blocked work.

QAC scenarios B and C remain unqualified. The guest exposes a virtual IOMMU,
but the active translation path and safe negative test cannot be exercised
without a trusted xHCI owner and a unit-wide fencing strategy. No fault record
or successful hardware invalidation is claimed.

## Storage and remaining work

The reconnaissance profile continues to skip VirtIO block, ATA/IDE, AHCI,
NVMe, USB BOT/UAS, automatic mounts and storage proof paths. USB class
initialization remains denied. `NVME_WRITE_PROVEN=0` and
`NVME_FLUSH_PROVEN=0` remain in force. No physical test was performed.

Before DM38-7, implement the serialized PCI owner and generation lifecycle,
prove all affected requesters are fenced during unit takeover, bind the
actual xHCI rings to owned mappings, and implement controller-specific stop,
transfer settlement and a platform fence. Qualify positive DMA, a bounded
negative transaction and stale authority against the active virtual IOMMU.
Keep physical admission closed pending a separate readiness review. Concurrent
keyboard and mouse endpoints and HID class admission remain future work.

## Evidence

The retained package is
`E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm38/dm38-6r2-vtd-enforcement/`.
It contains build and test logs, QAC command lines and ownership records,
serial logs, the captured DMAR, binary hashes and `sha256-manifest.csv`.
The final guest evidence is under `final-qac/`. Earlier R2 runs before the
firmware handoff are retained separately. Historical R1 evidence is unchanged.

## DM38-6R3 follow-up

[The xHCI ownership report](DISK_MANAGER_PHASE_DM38_6R3_XHCI_OWNERSHIP_AND_DMA_FENCING.md)
records the register protocol and the remaining live ownership and DMA drain
gates. No virtual enforcement or physical execution is qualified.
