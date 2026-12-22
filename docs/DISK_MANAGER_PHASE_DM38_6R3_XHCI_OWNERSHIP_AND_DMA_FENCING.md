# DM38-6R3 — xHCI ownership and DMA fencing

**Outcome B — `DM38_XHCI_OWNERSHIP_PARTIAL`.** A bounded register protocol
and MMIO adapter are available to a future serialized PCI owner. The kernel
VT-d entry point now requires the corresponding controller binding and a
fresh hardware readiness check. No live PCI owner, inherited-ring settlement
proof, unit-wide fencing producer or xHCI transport is registered. Hardware
quiescence and virtual DMA enforcement remain unqualified. DM38 stays active.

## Baseline and blocker

Started on `DISK_MANAGER_IMPROVEMENTS` at
`9f647d323477bf4f50ef2af407eb43b92d040dc5`. Tracked and untracked state was
clean, four ignored status entries were present, and Git object checking
passed. No outstanding Git operation was found. The cached upstream was three
commits behind. A fresh SSH query failed with public-key authentication, so
current remote ancestry is unknown and no push was attempted.

The read-only Server Modern Input checkout at
`D:/dev/guideXOSServer_MODERN_INPUT` was clean on `MODERN_INPUT` at
`4dd4e09de034f5c7253c42e1a2ee70604c07023a`. The historical E: checkout was
absent. Its xHCI legacy semaphore, SMI mask and bounded halt approach informed
the register protocol. Its full transport and software IOMMU service were
not imported.

R2 observed PCI `0000:00:03.0`, command `0007`, and DRHD
`0xfed90000` in the virtual guest. BME was already set. PCI enumeration and
DMAR routing supplied no exclusive claim, controller ring ownership, generation
authority or proof that every requester affected by the unit was fenced.
The VT-d platform callbacks had no production dispatcher. Consequently the
unit was never started. R2 did not capture xHCI operational or legacy registers,
so the firmware semaphore and halt state are unknown.

## Firmware boundary

The UEFI loader loads the kernel and optional ramdisk into allocated pages
before its final memory-map acquisition and successful ExitBootServices.
It then invokes the kernel trampoline. The loader no longer calls firmware
boot services after that point. This establishes the end of boot-service use
on that path, including firmware USB file reads. It does not establish that
firmware relinquished a particular controller, that SMI activity stopped, or
that an inherited ring has drained. The virtual recon guest boots from
private IDE-backed media with a separate virtual xHCI device. No physical
controller is touched. A future owner must verify the boot path and exclusive
PCI claim before requesting the legacy semaphore. Other boot paths need
their own handoff evidence.

## Ownership and stop contract

`xhci_ownership.h` validates the identity through the owner callback, checks
capability length and bounded extended-capability offsets, rejects malformed
or duplicate legacy capabilities, requests OS ownership and polls for BIOS
release. An absent legacy capability is accepted only with the same platform
claim. Legacy control writes preserve the reserved-preserve mask and avoid
acknowledging status bits. Register snapshots include PCI command, operational
command/status and the low command-ring register. The MMIO adapter accepts
an already validated uncached kernel mapping and never discovers or maps a BAR.
The register definitions follow the [Intel xHCI specification](https://www.intel.com/content/www/us/en/content-details/868295/extensible-host-controller-interface-for-universal-serial-bus-xhci-requirements-specification-r1-2c.html).

The call path is PCI owner claim and handoff, then
`XhciOwnership::acquire`, `quiesce`, and
`initialize_vtd_backend`. The existing registry controls mapping, admission,
activation and revocation. VT-d rechecks the controller binding and hardware
readiness through `ready_for`; its drain path invokes `drain_for`.
No production dispatcher supplies the platform hooks yet. The caller must
serialize all operations with PCI configuration and submission changes.

Quiescence closes submissions, clears Run/Stop and interrupt enables, polls
for HCHalted with CNR clear, checks the command-ring running bit, requires
independent accounting for pending commands, endpoints, events and inherited
rings, clears BME with readback, and requires a platform DMA fence. A halt
observation or BME clear alone never establishes drain. Failure leaves the
registry unable to admit or release affected resources. No reset or ring
replacement is performed by this protocol. The platform settlement and fence
callbacks have no production implementation. A controller reset and recovery
path also remain unqualified.

## Mapping and hardware qualification

The accepted DMAR parser, requester routing, owned-page ledger, VT-d table
builder and invalidation engine remain authoritative. The kernel entry point
requires a controller binding with matching identity and observed quiescence
before attempting unit initialization. The platform must still prove
unit-wide ownership and exclusion of other requesters. The existing backend
checks route, reserved ranges, table acceptance and invalidation. No identity
fallback or physical BME enable path was added.

Hosted register fixtures cover handoff, missing capabilities, stale identity,
unreadable registers, CNR, halt timeout, outstanding command state, failed BME
write, failed settlement and fence, and revoked registry authority. These
fixtures do not establish real DMA drain. The actual production driver has no
mapped command, event, transfer or scratchpad rings. There was no authorized
DMA transaction, denied hardware transaction, hardware fault, or hardware
revocation test. Virtual DMA enforcement is **NOT QUALIFIED**.

## Regression and QAC evidence

Fresh hosted results include xHCI ownership 91/91, VT-d production 55/55
with captured DMAR, DMA contract 101/101, lifecycle 138/138, offline VT-d
52/52, PCI diagnostics 12/12, ACPI handoff 6/6, DMA memory 10/10 and storage
1,538/1,538. Modern Input read-only source tests passed xHCI 330, HID 27,
keyboard 56, input manager 25, diagnostics 163, IOMMU 977 and trusted ownership
70. AMD64, UEFI x64 Release normal and reconnaissance, and the desktop
build were run. The desktop build uses an isolated archive of the starting
commit because desktop sources were unchanged.

QAC 2.0.0 ran recon and normal storage regressions with private ESPs and a
private read-only normal USB fixture on the earlier candidate. The recon guest
exposed a virtual IOMMU and xHCI without enabling translation. Both guests
reached the desktop smoke marker and exited through QMP quit. The final
candidate changed the ownership-loss check. Its queued rerun was blocked
after admission by an incomplete QEMU process census. No guest started on that
attempt. The coordinator subsequently reported zero processes and reservations.
No foreign process was terminated. The earlier candidate's hashes and
reservation releases are recorded in the artifact reports. Final-candidate
guest regression remains blocked pending a healthy admission.

Recon continues to deny VirtIO block, ATA/IDE, AHCI, NVMe, USB BOT/UAS,
SCSI storage, automatic mounts and repair. Normal virtual storage remains
available. Both NVMe proof flags remain zero. No physical xHCI, DMA, storage,
firmware change or USB write was authorized or performed.

## Remaining gates

Implement a serialized PCI owner with generation and boot provenance,
unit-wide requester containment and a platform fence with demonstrated
settlement. Bind real production xHCI rings and scratchpads to the existing
DMA registry, implement bounded endpoint and command cancellation, and
qualify recovery and invalidation. Only then run isolated virtual authorized,
denied and stale DMA transactions. Concurrent keyboard and mouse require
separate endpoint ownership, strict HID class admission and teardown.
Physical testing and Stage B remain unauthorized.

The next continuation should establish the PCI owner and platform fence
under QAC before attempting VT-d activation. Keep `.phase` at
`last_completed=DM37` and `next_expected=DM38`.

## Evidence

Artifacts are under
`E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm38/dm38-6r3-xhci-ownership/`.
The package contains source inventory, logs, guest commands and reports,
build outputs and a SHA-256 manifest. Historical packages remain unchanged.
