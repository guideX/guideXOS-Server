# DM38-6R4R1 — Live xHCI DMA transport

**Outcome B — `DM38_XHCI_LIVE_TRANSPORT_PARTIAL`.** The kernel now contains a
bounded controller session and a transport using the existing requester-bound
workspace. No platform provider registers the session at boot. Shared-unit
ownership and independent drain remain unproven, so no guest or physical
controller was started. DM38 remains active.

## Provenance

The starting branch was `DISK_MANAGER_IMPROVEMENTS` at
`f057b456d733db50f8c9a2cb5a248a0b720fafd0`. The tracked and untracked
worktree was clean. The cached upstream was
`e5142bb1391d5afffbc3434f3c33c9e18551661a`. The parent of that commit is
`a0dd557a17de68946af012de405c561b9404e7f5`, whose parent is
`ae97ea58c2d15ddec7ed6bec6b2f17467f148ffe`. The reported progression
is a direct ancestry chain. Ignored entries included `guideXOSServer.exe`,
`kernel/build/`, `out/` and `third_party/mbedtls/`. Existing evidence
was preserved. The phase file remains DM37→DM38.

## Production call graph

The boot PCI census in `kernel/arch/amd64/usb_hci.cpp` publishes a unique
xHCI function through `publish_boot_xhci`. It performs no controller
activation. The new kernel-only session in `xhci_controller_session.cpp`
provides the following path once a trusted platform binding exists.

1. `initialize` checks platform admission, claims through
   `PciXhciOwner::claim`, then asks the platform to bind the validated BAR.
2. `XhciOwnership::acquire` checks the legacy semaphore and register state.
   `quiesce` requires halt, settlement, BME inhibition and an independent fence.
   `PciXhciOwner::complete` verifies the current claim and address width.
3. `initialize_vtd_backend` requires the exact DMAR route and platform
   authorization. `discover_vtd_requester` and `XhciDmaWorkspace::prepare`
   allocate and map the device-visible structures.
4. `XhciLiveTransport::start` checks capabilities and workspace layout,
   resets the halted controller, admits and commits the registry handle,
   programs ring pointers, enables BME with readback, then requests Run.
   The session holds the ownership object through the entire lifetime.
5. Synchronous command and transfer submissions publish TRBs from workspace
   views, ring doorbells and consume matching events. The event dequeue is
   advanced with EHB. A timeout or unexpected completion faults the transport.
6. `close` blocks submissions and disables the allocated slot before
   `XhciDmaWorkspace::close` requests registry revocation. The ownership
   protocol halts the controller, checks settlement and requests the platform
   fence. The VT-d backend requires its independent fence and completed
   invalidation before pages can be released. Failures retain resources and
   quarantine the PCI claim.

There is no boot call to `XhciControllerSession::initialize`. The platform
binding is a required kernel integration point. It must independently prove
virtual admission, firmware handoff provenance, BAR ownership, serialized
PCI configuration and the unit fence. A callback declaration supplies none
of that evidence. The existing legacy PCI access paths lack a common
configuration lock.

## Register and allocation inventory

Every IOVA below comes from the workspace's requester-bound registry mapping.
CPU addresses are used for software access and never placed in a device
pointer. Mapping permissions refer to the device's access.

| Workspace region | Consumer | Register or descriptor | Permission |
|---|---|---|---|
| Command, 64 TRBs | command producer and xHC | CRCR, command completion pointer, doorbell 0 | read |
| Event, 64 TRBs | xHC and event consumer | ERST entry, ERDP | write |
| ERST, one entry | xHC | ERSTBA, ERSTSZ | read |
| DCBAA, 256 entries | xHC | DCBAAP, slot entry | read |
| Input context | context commands | Address Device and Configure Endpoint parameter | read |
| Output context | xHC | DCBAA slot entry | read/write |
| EP0 and HID rings, eight TRBs each | transfer producer and xHC | endpoint dequeue pointer, slot doorbell | read |
| Control buffer, 256 bytes | control data stage | Data Stage TRB | read/write |
| HID report, 64 bytes | interrupt IN | Normal TRB | write |
| Scratch array and storage | xHC | DCBAA entry 0 and array entries | read and read/write |

Register offsets use the capability length for operational registers, the
masked runtime offset plus 0x20 for interrupter zero, and the masked
doorbell offset. Operational CRCR is +0x18, DCBAAP +0x30 and CONFIG +0x38.
Interrupter ERSTSZ is +0x08, ERSTBA +0x10 and ERDP +0x18.
The bounded transport accepts one slot and one interrupt IN endpoint.
Context commands check the registered ring dequeue pointer. Control requests
are restricted to standard device reads. No USB storage class dispatcher is
enabled by this code. USB enumeration, port reset, class admission and
configuration are not connected to a production input provider.

## Fencing and qualification

The existing VT-d engine uses global register invalidation and starts only
an initially inactive unit. It has no shared-domain manager or production
provider for unit-wide requester membership and independent fabric drain.
It must not take over a shared unit with unrelated active requesters.
Preservation of their mappings and successful hardware invalidation remain
unqualified. The session cannot authorize that transition on its own.

Hosted register fixtures exercise pointer publication, command and event
wrap, control and interrupt transfers, wrong completions, timeout, admission
denial and close. These fixtures do not demonstrate hardware DMA. Controller
quiescence and revocation require actual platform evidence. Virtual scenarios
A–E are **NOT RUN** for this candidate. Authorized, denied and revoked DMA
are **NOT PROVEN**. No exclusive QAC grant was requested because the
production prerequisites remain unmet.

Fresh hosted results were xHCI integration 315/315, DMA authority 101,
DMA lifecycle 138, offline VT-d 52, production VT-d 62, xHCI ownership 91,
PCI diagnostics 12, ACPI handoff 6 and DMA memory 10, all passing.
The storage suite passed. Read-only Modern Input regressions passed for
xHCI 330, HID 27, keyboard 56, input manager 25, diagnostics 163,
IOMMU manager 977, IOMMU service 27 and trusted ownership 70.
The AMD64 build and both UEFI Release profiles passed. The first AMD64
attempt failed because the shell selected by make could not execute the
Windows directory commands. The retry used `SHELL=cmd.exe`.

Physical reconnaissance still quarantines VirtIO block, ATA/IDE, AHCI, NVMe,
USB BOT/UAS, SCSI storage, automount, repair and storage proof operations.
`NVME_WRITE_PROVEN=0` and `NVME_FLUSH_PROVEN=0` remain in force.
SPARE-CAR-PC's prior desktop boot remains preserved. Physical xHCI, DMA, HID,
storage access, firmware changes and USB writes remain unauthorized.
DM38-7 is not technically eligible.

## Evidence and next action

The new evidence package is
`E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm38/dm38-6r4r1-live-xhci/`.
It contains the build and hosted logs, QAC census, source provenance and
SHA-256 manifest. Next, establish a serialized platform ownership inventory
and a fence that preserves unrelated requesters, then qualify the same
candidate in exclusive disposable QAC guests. Do not activate a physical
controller.
