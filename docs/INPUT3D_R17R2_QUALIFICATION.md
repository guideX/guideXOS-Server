# INPUT3D-R17R2 qualification

Outcome **R17R2_HANDOFF_FOUNDATION_PARTIAL**. PHYSICAL_BOOT_HOLD remains in force.
The RAM qualification profile boots twice with kernel storage initialization
and persistent mounting skipped. Gate E remains blocked. No AHCI writes,
BME changes, VT-d programming or DMA experiments were performed.

## Source and ownership

The R16 classifier requires a virtual-test authorization, complete scope and
inventory, no preexisting root or enabled facilities, resolved reservations,
clear faults, and every listed requester identified, routed, BME clear and
quiesced. Duplicate IDs block it. BME is a permission observation and does
not measure traffic. R17R2 adds a hosted evidence model in
`requester_handoff.h` for storage independence, AHCI quiescence and bounded
requester accounting. It accepts verified evidence only and refuses active
managed devices for exclusive replacement. It has no live evidence producer
and does not authorize DMA or replace the R16 classifier.

The loader reads kernel.elf through LoadElf and copies ramdisk.img into
allocated pages before ExitBootServices. The last explicit boot-file read
identified in the loader is RamdiskFile->Read. Firmware implements the
underlying storage operations. Its final device transaction and drain were
not observed. ExitBootServices does not establish controller inactivity.

The normal kernel initializes ATA and NVMe and attempts persistent mounting.
The ATA implementation currently probes legacy PIO; its AHCI implementation
is explicitly deferred. No native AHCI ownership or drain was established.
The normal path also discovers external packages and reloads persisted
wallpaper. Shutdown and restart issue platform power/reset operations;
storage flush exists in the block layer. No complete post-handoff access
trace or shutdown storage independence proof was obtained.

The qualification-only compile flag skips VirtIO block, ATA, NVMe,
persistent mounting, persistent wallpaper reload and external package
discovery. RAM disk initialization, VFS and boot payload handling remain.
The loader still boots from the ISO and the SATA function remains present.
The boot payload was observed in the RAM profile through the boot wallpaper
marker and main-loop entry. This establishes the tested boot path, with
storage driver initialization skipped. It does not prove all future
application paths are storage independent or firmware has released AHCI.

## AHCI assessment

No verified firmware-to-kernel ownership transfer exists. No live AHCI
port registers were sampled and no command completion, pending FIS,
interrupt drain or DMA idleness was proven. Path A was not attempted.
AHCI 1.3.1 section 10.3 describes separate command and FIS engines.
A future owner must establish no new requests, verify completion using
PxCI/PxSACT and completion/error state, clear ST and wait for CR to clear,
then clear FRE and wait for FR to clear, preserving backing memory.
A clear CI/SACT snapshot is insufficient. Timeouts or invalid readback
must block handoff. QEMU's AHCI model clears command issue and active
bits when ST is cleared, so those bits after stopping cannot prove a
successful drain. No blind reset or BME clearing was used.

## Requester census

DMAR reported one DRHD, segment zero INCLUDE_ALL at FED90000 and no RMRR.
The guest resolved the listed functions to that unit. QMP and guest
observations are non-atomic. Aliases and firmware ownership remain unknown.
Segment-zero scanning cannot prove all possible aliases or hidden sources.

| BDF | ID | BME | Capability and ownership assessment |
|---|---|---|---|
| 00:00.0 | 8086:29c0 | 1 | Host bridge, independent DMA unverified |
| 00:01.0 | 1234:1111 | 1 | VGA, GOP/display required, DMA state unknown |
| 00:02.0 | 8086:10d3 | 1 | Ethernet, baseline only, rings and owner unknown |
| 00:03.0 | 1b36:000d | 1 | xHCI, baseline only, R14 denies startup |
| 00:04.0 | 1234:11e8 | 1 | EDU, controlled profiles only, DMA capable, untested |
| 00:1f.0 | 8086:2918 | 1 | ISA bridge, independent DMA unverified |
| 00:1f.2 | 8086:2922 | 1 | AHCI boot CD, DMA capable, firmware ownership unknown |
| 00:1f.3 | 8086:2930 | 1 | SMBus, memory DMA capability unverified |

The first failure is missing verified firmware handoff and complete
requester ownership, including SATA. VGA and EDU also lack verified
ownership and drain in the controlled profile. Bridge and SMBus exemptions
lack sufficient proof. No device is declared quiesced. An active display
or other requester would require coordinated translation management or a
verified preservation protocol. A private EDU domain cannot justify
replacing the global root. Gate E is blocked.

## QAC evidence

QEMU 11.0.0, v11.0.0-12122-ga4bb4b10c9, QAC 2.0 acceptance.
Exact arguments, marker observations, serial, QMP and pre/postflight logs
are under `out/input3d-r17r2/runs/<scenario>-<guest-id>/`.
The runner is `scripts/run-qac-r17r2-guest.ps1`. All launches used QAC.
The baseline uses the immutable R17R1 ISO, q35, USB off, standard VGA,
Intel IOMMU, xHCI and default devices. It reproduced
VTD_TRANSLATION_DISABLED_MAPPING_UNAVAILABLE. Controlled and RAM profiles
use q35, USB off, nodefaults, standard VGA, EDU at 04.0, Intel IOMMU,
1024M RAM, private UEFI variables, read-only ISO CD, serial file and
loopback QMP. RAM uses the new ISO and the explicit kernel build flag.

| Guest ID | Reservation | Result |
|---|---|---|
| 6f74e0cda8a54863b87d78f5d1f81bd2 | 3275cd0b18694b789b8135a6eb39d2ce | Baseline boot, DMA refused |
| 2c92ce7952494440b903bb0a057b29f5 | 8ac962510109410299c80c4d33d53785 | EDU boot, no transfer |
| 72c1944d95554204baaafaf4a30cda2f | 3df1f5e933fb4779a772943954fb68dd | RAM boot |
| 3ca5347feb004fd78cd29f19e554ec4c | 2be35d50f11745f6a66ab25ff262a58a | RAM boot repeat |

Both RAM launches used the same ISO hash and emitted the storage-skip
markers and main-loop marker. QMP CD counters rose from zero to 34,431
reads and 70,514,688 bytes in each run. These samples bracket boot and
cannot attribute individual reads to firmware or kernel. QMP and serial
are sampled separately. Interrupt output damaged some serial census records.
QAC reported degraded exclusive conditions due to incomplete process census
for the baseline and first RAM run. All four children exited via QMP quit
and released reservations. Final status showed zero QEMU processes,
foreign processes, reservations and queued reservations.

## Test requester and safety

EDU RID 0020 uses PCI DMA read/write in the upstream QEMU 11.0.0 model.
The default mask is 28 bits and addresses are masked. The internal buffer
is 4096 bytes. The timer clears RUN even when a DMA operation fails;
completion alone cannot prove success. The PCI bus supplies the IOMMU
address space when available. The installed build is a later revision
than the upstream tag. Actual translated routing and fault delivery remain
unverified. R15's default IOVA start is outside the default EDU mask.
No transfer was started. Gates F–J were not executed after Gate E failed.

R14 authorization and AMD IVRS ambiguity handling remain unchanged.
The existing R16 programming gate remains disabled in ordinary builds.
The RAM flag changes boot behavior only and grants no DMA permission.

## Build and tests

The freestanding AMD64 build passed at
`d80a8ec29b3ec00780d8cc75f469f96d8cd09d3d` with
GXOS_INPUT3D_DIAGNOSTICS=1, GXOS_INPUT3D_SKIP_PCI_AUDIO=1 and
GXOS_INPUT3D_R17R2_RAM_QUALIFICATION=1. The canonical packager verified
FAT32 and UEFI El Torito structure in an isolated checkout. The loader and
ramdisk match the R17R1 hashes. The generated identity was modified only
in that checkout.

ISO `dist/guideXOS-ModernInput-INPUT3D-R17R2-Handoff-QAC.iso` is
91,293,696 bytes, SHA-256
`494ec9ab2c254f23804bc76fcf4aceca7acc63275a24107e137b45df1ecf807b`.

| Component | SHA-256 |
|---|---|
| Kernel | a69d0fdb78bdb9dcc6b617952b1c55b4ae197f332d6bc50cb3278d057cd8e978 |
| Loader | 192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2 |
| Ramdisk | 9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9 |

Hosted handoff model 31 checks passed. R15 52, R16/R17 48,
census 2, Intel DMAR 92, xHCI 330, USB HID 27, keyboard 56,
input manager 25 and diagnostics 163 passed. USB controller foundation
passed. xHCI exercises R14 DMA policy and diagnostics includes IVRS cases.
These are hosted checks and do not establish hardware isolation.

## Next scope

R17R3 should establish a trustworthy firmware release and device-specific
drain contract, or a coordinated IOMMU owner for active requesters.
Add time-correlated AHCI and emulator transaction evidence before any
root replacement. Then verify EDU routing and permitted and rejected
transactions with independent fault evidence. R18 has not started.
The physical boot hold remains mandatory.

## References

- [AHCI 1.3.1](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf)
- [QEMU AHCI](https://github.com/qemu/qemu/blob/v11.0.0/hw/ide/ahci.c)
- [QEMU EDU](https://github.com/qemu/qemu/blob/v11.0.0/hw/misc/edu.c)
- [QEMU PCI](https://github.com/qemu/qemu/blob/v11.0.0/hw/pci/pci.c)
- [QEMU Intel IOMMU](https://github.com/qemu/qemu/blob/v11.0.0/hw/i386/intel_iommu.c)

## Execution exception and Git

An additional invocation of `scripts/test-release-iso.ps1` launched QEMU
outside QAC. It stopped after its bounded grace period. This violated the
requested QAC-only execution contract and is excluded from qualification.
The final independent process and QAC census was empty. Qualification results
above use only the four QAC-managed runs.

Starting HEAD was `ea834261c5fc1ae1152adc85f7549fa140be6254` on
`MODERN_INPUT`. The initial tracked working tree was clean, including
ESP/build-identity.txt. The original ESP identity and .phase-modern-input
were left unchanged. The fresh remote check failed with SSH public-key
authentication, so synchronization is unverified.
