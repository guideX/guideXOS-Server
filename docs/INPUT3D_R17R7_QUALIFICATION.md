# INPUT3D-R17R7 qualification

**R17R7_RUNTIME_HANDOFF_PARTIAL**

**PHYSICAL_BOOT_HOLD** remains in force. Gate E remains blocked. No live
handoff, translation programming, DMA authorization or physical tests occurred.

## Baseline and artifact

The starting branch was `MODERN_INPUT` at
`4dd4e09de034f5c7253c42e1a2ee70604c07023a`. The tracked tree was clean.
Git integrity checking completed with dangling objects and no integrity
errors. Ignored build, media and evidence directories were retained. The
phase marker remained INPUT2 / INPUT3. The existing ESP identity was preserved
with SHA-256 `97ce22c77e0fc1b3e5c20f9764f9e26ce3597365e5a5defb62ea82f767072218`.
Fresh SSH remote verification failed with public-key authentication denied.
Synchronization is unverified and no push was made.

Static verification authenticated
`dist/guideXOS-ModernInput-INPUT3D-R17R6-TrustedOwnership-QAC.iso`.
Its size is 91,293,696 bytes and SHA-256 is
`9970893bf3fce84f166d64d9199a6c5af86eee60fb1acc4e140ce7ae67011694`.
The adjacent manifest records source
`f65723f77593ae2266ff68e763d01e83114697a9` and diagnostic flags
`GXOS_INPUT3D_DIAGNOSTICS=1` and `GXOS_INPUT3D_SKIP_PCI_AUDIO=1`.
ISO9660, UEFI El Torito and FAT32 verification passed for 12 embedded files.
The manifest records a modified packaging identity in its isolated checkout.

| Embedded payload | SHA-256 |
|---|---|
| UEFI loader | `192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2` |
| Kernel | `db24c63c0fb05140f030076cb7fd3a4f5bc3daed9a701fac229f1edcf0afeebc` |
| Ramdisk | `9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9` |

## QAC and runtime

The initial read-only census found QAC 2.0 online, one managed foreign
acceptance session, zero queued reservations and no foreign QEMU process.
The supported profiles include concurrent development and exclusive FIFO
acceptance. The Intel profile requested Q35, Intel IOMMU and QEMU xHCI using
the installed QEMU 11.0.0. No alternate topology was substituted.

Reservation `213a4082249847bf9777ffa3108a3658` queued and was granted.
QAC rejected launch with `Exclusive conditions compromised: QEMU process
census is incomplete`. No child identity was recorded. A subsequent
reservation `ab29655cc2b3461ab352e859f179a397` waited behind StellarNavigator
and was cancelled through QAC at the bounded 180-second admission limit.
It had no child. The coordinator remained online. No foreign reservation or
process was interrupted. Logs are under `out/input3d-r17r7/boot-*`.
An interim census showed one managed StellarNavigator acceptance session.
The final census showed zero QEMU processes, reservations or queued requests.
The foreign session was left untouched.

| R17R6 gate | Result |
|---|---|
| A native initialization | Pending, no guest launch |
| B PCI inventory and QMP comparison | Pending, historical inventory below |
| C runtime revalidation | Pending |
| D kernel buffer ownership | Pending, existing ISO lacks a dedicated diagnostic harness |
| E fail-closed runtime authorization | Pending, hosted policy remains denied |
| F desktop and input | Pending |
| G two independent boots | 0 accepted boots |
| H owned-resource cleanup | No child launched, owned queued request cancelled |

Runtime service initialization, actual PCI revalidation, controller state,
input providers and buffer ownership were unobserved in this phase.
No R17R7 ISO was produced because the baseline did not qualify and the
production MMIO resource proof is unavailable.

## Storage audit

The Modern Input `kernel/core/ata.cpp` implements legacy IDE PIO and
standard-port fallback. Its AHCI support is a future-work comment.
`main.cpp` initializes ATA, NVMe, VirtIO and RAM storage paths; it does not
claim an AHCI controller. The loader reads the kernel through `LoadElf`
and the ramdisk through EFI file services in
`guideXOSBootLoader/main.cpp` and `elf.cpp`. The Q35 CD profile presents
an ICH9 AHCI controller. The controller remains enumerated after firmware
services end. The firmware's final device operation and command ledger are
unknown. RAM residency and ExitBootServices do not establish drain.
There is no native AHCI command ledger or device-specific handoff here.
PCI discovery reads configuration; the new observer adds no PCI writes.

The read-only Disk Manager checkout at
`0837dc4e5bf10e1c5b890c55645289633faaa516` contains
`kernel/core/ahci.cpp` and `include/kernel/ahci_logic.h`. Its separate
driver is initialized from `kernel/core/main.cpp`. It has bounded
`stop_port`, BIOS handoff polling, command buffers and timeout recovery.
Its initialization also requests ownership and resets the HBA. The
`docs/DISK_MANAGER_PHASE_DM38_PHYSICAL_STORAGE_QUALIFICATION.md` report
describes QAC enumeration and an unresolved IOMMU DMA safety gap.
These paths provide design references for bounded polling and backing
lifetime. Their DMA and reset procedure is unqualified for this service.
No changes were imported or made to that workstream.

## Observation and authority

The [AHCI contract](INPUT3D_AHCI_HANDOFF_CONTRACT.md) records the Intel 1.3.1
and exact QEMU source references. QEMU's source initializes AHCI version
1.0, which does not establish CAP2 or BOHC availability. Actual guest
register values remain unknown.

The hosted observer validates identity, resource bounds, mapping and
generation before aligned reads. It interprets optional registers by
version and capability, handles sparse PI masks, and rejects changing or
invalid samples. The fixture exposes only a read adapter and checks the
allowed register offsets. No PCI, MMIO, interrupt acknowledgment, reset,
command or storage writes are available through that adapter.

The central service records revalidated routed AHCI PCI identity, route,
generation and BAR5 at boot. The current PCI interface lacks verified
assigned resource lengths. Production ABAR mapping and register sampling
therefore remain blocked. The UI and serial report unknown MMIO and handoff
state. The observer's register interpreter has hosted coverage only.
Lifecycle epochs and requester retirement invalidate the service snapshot.
The service does not accept fixture authority or promote observations to
verified ownership or drain. R14 continues to deny DMA with unknown
hardware isolation.

The hosted handoff model covers supported ownership requests, busy timing,
submission closure, completion, engine stops and independent drain. Timeouts,
identity changes, reset, invalid reads, expiry and lost backing fail closed.
The model cannot publish production evidence. Its success is synthetic.

## Affected requester matrix

The seven baseline functions below come from the historical R17R2 QMP
inventory and R17 ownership report. They are non-atomic observations.
The reported Intel route is segment 0, INCLUDE_ALL DRHD `FED90000`.
The listed requester IDs are direct BDF encodings pending alias verification.
Every row had BME set in the historical observation. Current BME is unknown.
Firmware and kernel ownership, actual traffic and verified quiescence remain
unknown for every row.

| BDF / ID | Candidate RID | DMA capability and required coordination |
|---|---|---|
| 00:00.0 / 8086:29c0 | 0000 | Host bridge. Independent DMA capability unverified. Require a model contract. |
| 00:01.0 / 1234:1111 | 0008 | VGA. Display remains in use. Preserve mappings or establish a qualified stop. |
| 00:02.0 / 8086:10d3 | 0010 | Ethernet. DMA capable. Require owner, ring drain and buffer lifetime. |
| 00:03.0 / 1b36:000d | 0018 | xHCI. DMA capable. R14 blocks startup. Require owner-led ring and engine settlement. |
| 00:1f.0 / 8086:2918 | 00f8 | ISA bridge. Independent DMA capability unverified. Require a model contract. |
| 00:1f.2 / 8086:2922 | 00fa | AHCI. Firmware boot CD path. Require handoff, command ledger, engine and transaction drain. |
| 00:1f.3 / 8086:2930 | 00fb | SMBus. Memory DMA capability unverified. Require model-specific evidence. |

The controlled EDU profile substitutes 00:04.0 for Ethernet and xHCI.
Its independent DMA capability is known and its owner and drain are
unverified. The baseline matrix cannot be applied to that topology unchanged.
No bridge or SMBus exemption has a verified architectural basis here.
Complete alias and hidden-source accounting remains unverified.

Resolving SATA alone cannot pass Gate E. The first device-specific blocker
is unknown firmware ownership and drain for AHCI. Other affected requesters
also lack verified ownership or a qualified non-DMA contract. Global unit
ownership, preserved mappings for continuing devices, hardware translation,
invalidation and independent isolation remain unqualified.

## Hosted and build qualification

Fresh AHCI tests passed 443 checks. Trusted ownership passed 71 checks.
The R17R4 manager and R17R5 service passed 977 and 27 checks respectively.
Other fresh results include VT-d image 52, qualification 48, Intel DMAR 92,
xHCI 330, USB HID 27, keyboard 56, input manager 25, diagnostics 163,
ownership model 81, requester handoff 31, QAC policy 17 and QAC hosted
86. USB controller and two PCI census tests passed. AMD IVRS parser and
routing fixtures ran within the diagnostics suite.

The AMD64 freestanding build uses MinGW GCC 15.2.0, C++14, no exceptions,
no RTTI, and the diagnostic and PCI audio skip flags. Build logs are under
`out/input3d-r17r7`. The PE import directory was empty. The service object
references only image bounds, PCI configuration reads and the Intel and AMD
route observers. The runtime snapshot uses bounded static service storage.

The clean source build used commit
`81d1ccca90dc6135932af13701c4b9fd020bf93a` and the command below.

```powershell
mingw32-make -C kernel ARCH=amd64 BUILD_DIR=../out/input3d-r17r7/kernel-commit 'SHELL=cmd.exe' 'EXTRA_CFLAGS=-DGXOS_INPUT3D_DIAGNOSTICS=1 -DGXOS_INPUT3D_SKIP_PCI_AUDIO=1' -j4
```

The resulting `kernel-commit/bin/kernel.elf` is 2,958,392 bytes with
SHA-256 `1d60b5ec869071ec2c65536d7fffc9ba6f3f3b8ecbe2cf4ad5a300f8999eaec1`.
The build linked the service, observation entry point and snapshot API.

## Next scope

R17R8 should establish a trustworthy read-only assigned PCI resource extent
and mapping provenance, then qualify the informational register adapter
under QAC. Complete baseline runtime gates and the requester-specific
ownership accounting. Develop owner-led handoff and independent drain
evidence only under a separately reviewed scope. Hardware programming and
physical boot remain prohibited.
