# DM38-6R1 — DMA mapping and revocation

**Outcome B — `DM38_DMA_MAPPING_PARTIAL`.** The kernel now reserves a bounded
image-backed page pool and records allocation ownership. The ownership adapter
and bounded stop sequencer are available to a future hardware backend. No
hardware backend is registered, and the physical xHCI gate remains closed.
DM38 remains active with `last_completed=DM37` and `next_expected=DM38`.

## Baseline and provenance

The starting branch was `DISK_MANAGER_IMPROVEMENTS` at
`c55a46147b6ae963de8e77816054028c5a4e6ced`. The tracked and untracked tree
was clean. The cached upstream comparison was 0 ahead and 0 behind. A fresh
`git ls-remote` failed with SSH public-key authentication, so the current
remote revision and ancestry are unknown. Credentials were left unchanged.
Ignored material included `guideXOSServer.exe`, `kernel/build/`, `out/` and
`third_party/mbedtls/`. Existing boot packages and evidence were preserved.

The read-only Server Modern Input checkout at
`D:/dev/guideXOSServer_MODERN_INPUT` was clean on `MODERN_INPUT` at
`4dd4e09de034f5c7253c42e1a2ee70604c07023a`. The UEFI checkout at
`D:/dev/guideXOSUEFI_MODERN_INPUT` was clean on `MODERN_INPUT` at
`f41a59f3ee3f84d361cd25910398579ab91463d7`. Both matched their cached
tracking refs. The historical E: Server checkout was absent.

The Server tree supplies DMAR and IVRS parsers, route validation, the
software IOMMU manager and service, a reserved image pool, and xHCI ownership
and halt logic. Its `vtd_image.h` and corresponding offline image test were
copied with only trailing whitespace normalized in the test. They construct
and inspect legacy VT-d table images and
cannot install a hardware root or invalidate hardware caches. The Server
pool and service depend on its boot handoff and ownership model. This change
adapts the bounded pool approach to the existing DM38 authority. The UEFI
resource checks cover BAR agreement and firmware descriptors, with no
post-handoff DMA enforcement producer.

## Architecture

```text
UEFI kernel image base → dedicated BSS span → ownership records
                                                |
PCI identity + generation → DM38-6 Registry → ownership adapter
                                                |
                                  hardware backend [absent]
                                                |
                           effective mappings and invalidation

close submissions → inhibit interrupts → request halt → bounded poll
       → settle transfers → disable BME → platform DMA fence
       → remove and invalidate → unpin → release
       → any failure → retain affected backing
```

The AMD64 UEFI loader loads PT_LOAD segments relative to the minimum linked
address. The pool uses the existing 0x100000 linked-base convention and checks
that the aligned 64 KiB span lies within the linked BSS. The boot-provided
physical base supplies its physical offset. The pool is unavailable on other
boot paths. Allocation clears the CPU-visible bytes and records owner,
endpoint, direction, page range and generation. It does not grant DMA access.
The guest boot log confirms reservation, not device access.

The ownership adapter checks the exact allocation before delegating install.
Clean failure unpins it. Partial installation quarantines it. Removal must
report completed hardware invalidation before unpinning. Registry identity,
class, width, generation, collision and direction checks remain authoritative.
The adapter is available for integration and is not registered with the
production singleton. All operations require external kernel serialization.

The stop sequencer bounds halt polling. After a failed halt request, interrupt
inhibition, timeout or transfer settlement it attempts BME inhibition for
containment and still returns failure. Successful stop also requires an
independent platform DMA fence. The adapter connects this result to the
registry drain callback. The controller-specific register operations,
transfer accounting, PCI arbiter and hardware fence are unimplemented.
No physical controller was stopped, reset or started.

The reference xHCI implementation clears USBCMD Run/Stop and polls USBSTS
HCHalted, then checks Run/Stop and PCI BME readback. Its event ring uses
ERST and ERDP, and timed-out transfer rings are poisoned. Those checks
inform the stop interface. They do not establish a platform DMA fence.
Reset must retire the requester generation before any new admission.

## Qualification boundaries

Correct addressing requires a real device-visible translation of owned
physical pages. Hardware isolation additionally requires an active,
requester-specific domain, validated routing and reserved-region handling.
The DM38-6 policy requires verified hardware isolation. Neither the image pool
nor the offline table walk supplies that evidence. Identity DMA is never a
fallback.

The production singleton still has no backend. There is no root/context
installation, firmware handoff, RMRR validation, hardware permission
enforcement, IOTLB invalidation, fault containment or hardware drain proof.
The offline table builder uses bounded non-reused slots within one image
lifetime. Discarding an image is safe only while it has never been installed.
No controller may consume it as an active domain.

## Tests and builds

The retained authority suite passes 101/101 and PCI diagnostics pass 12/12.
The new production-header lifecycle suite passes 138/138, including clean
and partial installation failure, ownership mismatch, bounded halt timeout,
fence failure, stale access and release denial. The reused offline VT-d image
suite passes 52/52. These tests use injected controller and hardware callbacks.
They establish software behavior only.

The full hosted storage suite passes 1,536/1,536. Modern Input reference
tests pass xHCI 330, HID transport 27, keyboard 56, input manager 25,
diagnostics 163, IOMMU manager 977 and trusted ownership 70. The AMD64 build,
both UEFI x64 Release profiles and the isolated `build.bat` build pass.
The first desktop build lacked source dependencies in its isolated copy.
Adding read-only links to those dependencies resolved the failure.
The static MMIO smoke script fails
on its obsolete `GXOS_QEMU_VIRTIO_GPU_PROBE_ACTIVE` source expectation.
The expected text is absent from the starting revision as well. No MMIO
implementation changed.

## QAC and storage

QAC 2.0.0 acceptance reservations were used with private ESP copies.
The recon Q35 guest used emulated Intel IOMMU and xHCI. It reached the
desktop and Navigator smoke PASS, logged reserved image backing, and reported
xHCI DMA blocked and initialization not attempted. Storage discovery and
automatic mounts remained quarantined. The normal guest registered the
private read-only USB BOT fixture and reached Navigator smoke PASS.
Both guests exited through QMP quit, with matching immutable hashes and
zero postflight reservations and QEMU processes. No guest executed the
production mapping, unauthorized DMA, hardware invalidation or drain path.

A separate QAC observation captured the guest RSDP, RSDT and checksum-valid
DMAR through QMP reads of the owned virtual guest. The 128-byte DMAR reports
48 host address bits and a segment-zero DRHD at `0xfed90000`. Its explicit
endpoint scope matches the QMP xHCI function `00:03.0`. The unit does not
set include-all. This is external table and topology evidence. Translation
enablement and production routing were not verified. QAC reported an
incomplete process census during this observation and marked the reservation
degraded. The guest exited 0 through QMP quit and the reservation was
released. The postflight census was clear. Treat this run as diagnostic only.

VirtIO block, ATA, AHCI, NVMe and USB Mass Storage startup remain gated in
recon. USB HID admission remains separate from storage. No BOT, UAS, SCSI,
filesystem or physical storage path was added. Both NVMe proof flags remain 0.

## Remaining gates

Before DM38-7, establish a trusted PCI owner and generation source, validated
DMAR routing and reserved regions, firmware ownership handoff, actual
requester-specific table installation, address allocation, permission and
cache invalidation completion, and bounded controller shutdown with a
platform DMA fence. Connect these to the same registry under serialization.
Qualify authorized and denied transfers plus stale authority on a virtual
IOMMU with identity bypass excluded. Prove reset and failure containment.
Then integrate concurrent keyboard and mouse endpoints with separate HID
class admission and teardown.

Physical IOMMU state and physical xHCI readiness remain unqualified. No
physical DMA, xHCI execution, storage access or USB writing was performed.
Any physical test requires separate authorization. Evidence and SHA-256
manifests are under
`E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm38/dm38-6r1-dma-mapping/`.
