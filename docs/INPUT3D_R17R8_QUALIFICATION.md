# INPUT3D-R17R8 qualification

**R17R8_MMIO_RESOURCE_PARTIAL**. PHYSICAL_BOOT_HOLD remains active.
Gate E remains blocked. No live handoff, IOMMU programming or DMA authorization
was introduced.

The checkout began on MODERN_INPUT at
370e424d3de737958b9eb3cee6634278efb9f56a. SSH ls-remote failed with
public-key authentication denied. Synchronization is unverified. The phase
marker and ESP identity were left unchanged. ESP identity SHA-256 is
97ce22c77e0fc1b3e5c20f9764f9e26ce3597365e5a5defb62ea82f767072218.

The R17R6 ISO authenticated at 91,293,696 bytes and SHA-256
9970893bf3fce84f166d64d9199a6c5af86eee60fb1acc4e140ce7ae67011694.
Its manifest records source f65723f77593ae2266ff68e763d01e83114697a9,
loader 192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2,
kernel db24c63c0fb05140f030076cb7fd3a4f5bc3daed9a701fac229f1edcf0afeebc
and ramdisk 9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9.
The manifest records a modified packaging identity.

QAC 2.0 initially reported zero sessions, queued requests and QEMU processes.
Two independent QAC-managed R17R6 boots reached the kernel main loop with
DMA blocked and QMP quit and release verified. Evidence is under
out/input3d-r17r8/runs. The profile used Q35, Intel IOMMU and QEMU xHCI.
These boots establish main-loop and refusal behavior. Detailed buffer ownership,
complete route revalidation and desktop input provider gates remain unproven.
No native xHCI input is claimed.

The new hosted resource contract passed 33 checks. PCI BAR decoding now
checks the AHCI BAR5 position and memory encoding before recording identity.
The service has no trusted resource publisher and does not map or read AHCI.
See the [resource contract](INPUT3D_PCI_MMIO_RESOURCE_CONTRACT.md).
The existing AHCI observer remains informational. Idle samples cannot establish
transaction drain. The R14 policy continues to deny hardware DMA.

## Requester accounting

Historical R17R7 inventory is the evidence below. Candidate RIDs assume direct
BDF encoding. Segment 0 INCLUDE_ALL DRHD FED90000 was historically reported.
Current BME, alias verification and route completeness remain unverified.
Historical BME was set for all seven functions. Firmware owner, kernel owner,
outstanding DMA, quiescence, relevant memory and isolation are unknown for
each row. No trusted owner or quiescence is established.

| BDF / identity | Candidate RID | Capability, lifecycle and first blocker |
|---|---|---|
| 00:00.0 8086:29c0 | 0000 | Host bridge, independent DMA unverified. Require model contract. |
| 00:01.0 1234:1111 | 0008 | VGA, display in use. Require retained mappings or qualified stop. |
| 00:02.0 8086:10d3 | 0010 | Ethernet DMA capable, owner and ring drain unknown. |
| 00:03.0 1b36:000d | 0018 | xHCI DMA capable, startup refused by R14, ring settlement unknown. |
| 00:1f.0 8086:2918 | 00f8 | ISA bridge, independent DMA unverified. Require model contract. |
| 00:1f.2 8086:2922 | 00fa | AHCI firmware boot path, no native owner or drain. |
| 00:1f.3 8086:2930 | 00fb | SMBus memory DMA capability unverified. Require model contract. |

SATA is the first historically identified device-specific blocker. VGA,
Ethernet and xHCI also require owner-led settlement or preserved mappings.
No bridge or SMBus exemption is established. Complete alias accounting and
actual guest routing evidence remain necessary. Gate E requires coordinated
ownership of every affected requester and the unit, device-specific settlement,
preserved mappings for continuing devices, qualified translation and invalidation,
and independent isolation verification.

## References

UEFI 2.10 section 14, PCI I/O GetBarAttributes, and the Intel AHCI 1.3.1
and pinned QEMU ICH9 sources in [the AHCI contract](INPUT3D_AHCI_HANDOFF_CONTRACT.md).
VT-d routing and historical evidence are described in
[the ownership architecture](INPUT3D_IOMMU_OWNERSHIP_ARCHITECTURE.md).
Hosted validation does not establish firmware or physical behavior.

R17R8 runtime acceptance is pending. No R17R8 ISO was produced because
authoritative resource handoff and runtime mapping remain unavailable.
R17R9 should qualify the bounded firmware handoff and mapping lifetime before
attempting read-only observation under QAC.

## Build and regression results

The isolated AMD64 build passed using MinGW GCC 15.2.0, C++14 freestanding, no exceptions or RTTI, with GXOS_INPUT3D_DIAGNOSTICS=1 and GXOS_INPUT3D_SKIP_PCI_AUDIO=1. Command: mingw32-make -C kernel ARCH=amd64 BUILD_DIR=../out/input3d-r17r8/kernel 'SHELL=cmd.exe' 'EXTRA_CFLAGS=-DGXOS_INPUT3D_DIAGNOSTICS=1 -DGXOS_INPUT3D_SKIP_PCI_AUDIO=1' -j4. Kernel size 2,958,392 bytes, SHA-256 087dc3dd5949bb2286178a98284a18a47955b7db063431e49fd78e272a35c10d. The build embeds the starting revision and includes uncommitted changes. An initial compile failed due to include placement, corrected before the successful retry.

Fresh tests passed 977 manager, 27 service, 71 trusted ownership and 443 AHCI checks. VT-d qualification, Intel DMAR, xHCI, USB HID, keyboard, input manager, diagnostics and USB controller scripts passed. Logs are in out/input3d-r17r8. The historical 70-check ownership baseline has been superseded by 71 checks.

QAC reservation IDs f1d002ae96154e8885267ab99ec0f121 and e87f72616f2b480380d66a66ab67716b were released. Final census was zero QEMU processes, sessions, queued and blocked requests. No physical testing occurred.

Both R17R6 boots also captured QMP query-pci inventories. The first confirms the seven BDFs and vendor/device IDs in the matrix above. QMP region sizes are host-side model evidence and are unavailable as trusted kernel BAR descriptors. QMP inventory does not verify BME, aliases, ownership or drain. The PCI census Python suite passed two tests.
