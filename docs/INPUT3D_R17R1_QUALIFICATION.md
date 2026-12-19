# INPUT3D-R17R1

Outcome **R17R1_REQUESTER_CONTROL_PARTIAL**. PHYSICAL_BOOT_HOLD remains in force.
The controlled guest boots and the read-only inventory resolves the observed
functions to one unit. Gate E remains open. No VT-d registers were programmed.

## Evidence and scope

The R16 ISO baseline was reproduced first with reservation
c23035fcd705454cb103a0b1d5092227. The new ISO was then tested with QEMU
11.0.0 (v11.0.0-12122-ga4bb4b10c9). All guest launches used QAC 2.0 acceptance
admission. The final runs under out/input3d-r17r1/runs are listed below.
Reservation IDs come from the coordinator log and match the launch times.

| Run | Reservation | Result |
| --- | --- | --- |
| Baseline-31e7f5bb0e834635a15c4462dc5caf0f | a1d5dc1924284e6cae5b7c062e0f310c | Seven BME observations, xHCI refused DMA |
| ControlledEdu-d0aef37934674b7298ccc8f2d675b5b3 | 04b26153a02c405aa7d818948342dde4 | Boot, QMP quit |
| ControlledEdu-92c8e4fd8c9a4fb6a6fc16b07fe8b48a | e3f702187e13434a9e70c22b33b052e3 | Boot, QMP quit |

The controlled profile uses q35,usb=off, -nodefaults, standard VGA with
display none, Intel IOMMU defaults, EDU at 00:04.0, read-only ISO CD boot,
UEFI flash with private variables, 1024M RAM, serial file and loopback QMP.
The serial-only attempt failed in the loader because GOP was unavailable.
VGA was retained for boot. SATA remains for the boot CD. Full arguments,
serial logs, QMP logs, marker times, results and parsed census are in each
run directory. The baseline retains the R16 network and xHCI devices.

QMP query-pci ran before boot and after the guest reached its main loop.
Guest passes 00 and 01 ran between those boundaries. The host marker times
are polling observation times, not guest execution timestamps. Both QMP
inventories matched guest identities. These observations are non-atomic.
Serial interrupt output can interleave with a record. The parser retains
damaged records and changes, and each controlled run had one damaged record.
Use the intact second pass for the device fields. No traffic counters or
outstanding transaction measurements were available.

## Requesters and ownership

The baseline has the following functions. All had command 0007 in the
observed passes, and the resolved unit was FED90000. The RID is the PCI
bus and devfn value. Actual alias behavior and firmware handoff remain
unverified for every function.

| BDF | ID | RID | Assessment |
| --- | --- | --- | --- |
| 00:00.0 | 8086:29c0 | 0000 | Host bridge. BME alone gives no evidence of independent DMA. Retain in accounting. |
| 00:01.0 | 1234:1111 | 0008 | VGA. Used for GOP. No verified stop or traffic evidence. |
| 00:02.0 | 8086:10d3 | 0010 | Ethernet. DMA capable. No verified driver stop or traffic evidence. |
| 00:03.0 | 1b36:000d | 0018 | xHCI. DMA capable. R14 denies startup in baseline. |
| 00:1f.0 | 8086:2918 | 00f8 | ISA bridge. BME meaning for independent memory DMA is unverified. |
| 00:1f.2 | 8086:2922 | 00fa | SATA. Boot media depends on it. No verified firmware handoff or drain. |
| 00:1f.3 | 8086:2930 | 00fb | SMBus. Model-specific memory DMA and ownership remain unknown. |

The controlled profile removes Ethernet and xHCI and adds EDU at RID 0020.
EDU is DMA capable and no transfer was started. All six functions remain
accounted for. BME is permission to initiate transactions. It does not
establish traffic or quiescence. No function is declared quiesced.

DMAR reports one DRHD, INCLUDE_ALL in segment zero, and no RMRR.
The resolver records the route and reconstructed bridge path per function.
Segment-zero configuration access cannot rule out hidden requesters,
aliases, other segments or firmware activity. Root state was observed
unconfigured with translation disabled in the baseline. This does not
establish ownership or drain. A private EDU domain cannot authorize a
global root change. The boot SATA controller and other shared requesters
need a coordinated handoff or a central IOMMU manager that preserves
their mappings. No BME clearing or device reset was used.

## Device and register review

EDU is the preferred candidate for a future bounded test. The installed
binary exposes dma_mask and the source for the upstream 11.0.0 tag defaults
to 28 bits. The R15 IOVA window starts at 10000000 hex, just beyond that
mask. A future test must explicitly select a compatible mask or change the
test IOVA allocation and verify the effective configuration. EDU uses a
4096-byte internal buffer and PCI DMA read/write calls. Its run bit clears
after the timer fires, even if the transaction fails. It does not provide
an independent transaction success status. Bound every internal buffer
offset and length before issuing a command.

The upstream PCI implementation associates bus mastering with the device's
IOMMU address space when the bus supplies one. Intel VT-d supplies a
translation path in QEMU. The installed binary's actual translated path
and requester association remain unverified because translation was never
enabled. iommu-testdev uses an IOMMU address space and reports transaction
errors, with a separate physical readback. Its attributes include ARM
specific fields. Intel behavior was not demonstrated, so it was not selected.
The upstream tag is close to, but distinct from, the installed build.

Sources are [EDU](https://github.com/qemu/qemu/blob/v11.0.0/hw/misc/edu.c),
[PCI address spaces](https://github.com/qemu/qemu/blob/v11.0.0/hw/pci/pci.c),
[Intel IOMMU](https://github.com/qemu/qemu/blob/v11.0.0/hw/i386/intel_iommu.c)
and [iommu-testdev](https://github.com/qemu/qemu/blob/v11.0.0/hw/misc/iommu-testdev.c).

R15 models legacy root/context entries and four-level second-stage tables
with 4 KiB leaves. R16 models legacy root installation, completion polling,
context and IOTLB invalidation, then translation enablement. The observed
48-bit capability and disabled queued invalidation are consistent with
reviewing that legacy path. The hosted transport does not establish live
backing ownership, cache publication, invalidation completion or teardown.
No root installation, invalidation, translation enablement, mapped DMA,
fault, permission or revocation test was executed. R14 authorization and
AMD IVRS refusal remain unchanged. xHCI stays blocked in the baseline.

## Build and checks

The freestanding AMD64 build passed with GXOS_INPUT3D_DIAGNOSTICS=1 and
GXOS_INPUT3D_SKIP_PCI_AUDIO=1. The canonical packager verified FAT32 and
UEFI El Torito structure in an isolated checkout. Loader and ramdisk
were reused after matching the R16 manifest hashes. PacMan and HDA
limitations remain. The package was built from
91c31d4f7de1308266b24675af54935ac1e08b95. The isolated checkout had a
generated build identity modification. The original ESP modification was
preserved.

ISO dist/guideXOS-ModernInput-INPUT3D-R17R1-VTd-Controlled-QAC.iso
is 91293696 bytes, SHA-256
9d8a03a317680028a518eccf2b9827219e77387418bc4aa1781230602ae7d865.
The adjacent manifest records embedded hashes. Kernel
3006138c7ef8786cfb7d7174dcf1db8e96865133035c789edae15a2d8a8e471d,
loader 192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2,
ramdisk 9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9.

Hosted checks passed R15 52, R16/R17 48, xHCI 330, Intel DMAR 92,
USB HID 27, keyboard 56, input manager 25, diagnostics 163 and USB
controller foundation. Diagnostics includes IVRS cases. The census parser
has two passing tests for duplicate records, changes and missing identities.
QAC postflight showed zero QEMU processes and reservations.

The next phase should establish a supported handoff for every requester,
then validate EDU traffic against VT-d fault records using owned buffers.
Keep programming gated until the ownership contract is proven. R18 has
not started. No physical hardware or media was accessed for qualification.
