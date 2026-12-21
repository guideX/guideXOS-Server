# DM38-5 — Modern Input integration assessment

**Outcome B — `DM38_MODERN_INPUT_DMA_BLOCKED`**

Path C applies. The Server xHCI keyboard transport has no qualified hardware
isolation producer and its current policy denies DMA activation. It also lacks
an xHCI mouse transport and general multi-device enumeration. No controller
driver was imported or enabled. The only production change is a read-only
PCI census on AMD64 physical-reconnaissance boots. No physical HID test or
storage operation is authorized. DM37 remains accepted and DM38 active.

## Baseline and provenance

Disk Manager started on `DISK_MANAGER_IMPROVEMENTS` at
`723046ff6f90641a87330e7d2774dedcb6dfd3a7`, clean, with the same cached
`origin/DISK_MANAGER_IMPROVEMENTS` and the expected commit as an ancestor.
`.phase` remained `last_completed=DM37`, `next_expected=DM38`. The source
change is `4464853f5e76394c8ba11e5974797d88d5eacb9e`. Documentation follows
in a separate commit. The historical DM38 media were read only. The original
USB image hash was rechecked as
`964D925D51F443FA3768EB2D7EE4A741C95BC84AF44483EE54E5674247B1DD23`.
The original ISO hash was `EBFFB2F7CFAE16901B19BBCC75B7C5B0DFD1F4E4D68C3294A799C68A70947175`.

| Checkout | Branch and HEAD | Scope |
|---|---|---|
| `D:/dev/guideXOSServer_MODERN_INPUT` | `MODERN_INPUT`, `4dd4e09de034f5c7253c42e1a2ee70604c07023a` | Clean, three commits ahead of cached tracking ref. R17R6 trusted ownership is partial. |
| `D:/dev/guideXOSUEFI_MODERN_INPUT` | `MODERN_INPUT`, `f41a59f3ee3f84d361cd25910398579ab91463d7` | Clean, MI7-R3 resource investigation. |
| `D:/dev/guideXOSUEFI_OPUS_XHCI_DIAGNOSTIC` | `OPUS_XHCI_DIAGNOSTIC`, `97fa0f1be330d8d24c83f19be6884b8e28ca710c` | Read-only diagnostic branch. |
| `D:/dev/guideXOSUEFI_OPUS_XHCI_ISO1` | `codex/mi8-capability-validation`, `cbfc390af69d6a170685230b040e2f7500d0b146` | MI8 packaging and physical evidence record. |
| `D:/dev/guideXOSUEFI_OPUS_XHCI_ISO1_MI8_SOURCE` | `codex/mi8-xhci-source`, `ff9b29bd42f50221c80157e914236e1dd22f4004` | MI8 decoder source. |
| `D:/dev/guideXOSUEFI_MI9_KERNEL_HANDOFF` | `MI9_KERNEL_HANDOFF`, `5adefe5d6b01e13f9461fc8841e0d24d7f931c0c` | Clean, latest inspected handoff experiment. |

Both Modern Input trees and the additional UEFI worktrees were inspected
without modification. Cached tracking refs do not establish current remote
state. The Server R17R6 report records an earlier SSH authentication failure
and a recovery-required QAC reservation at that time. Neither is treated as
current evidence.

## Physical evidence

The owner reports that the DM38 image reached the desktop on SPARE-CAR-PC,
with icons, taskbar, clock and welcome notification. Neither USB keyboard nor
mouse worked. The same image appeared on two monitors. Independent extended
desktop operation is unverified. The photograph does not identify the USB
controller, establish DMA state or show HID enumeration.

The separate [MI8 record](D:/dev/guideXOSUEFI_OPUS_XHCI_ISO1/docs/modern-input/MI8_PHYSICAL_CAPABILITY_DECODER_VALIDATION.md)
and [MI9 review](D:/dev/guideXOSUEFI_MI9_KERNEL_HANDOFF/docs/modern-input/MI9_KERNEL_XHCI_HANDOFF_QUALIFICATION.md)
describe owner-supplied ISO1 v1.2 evidence for SPARE_CAR_PC. The underlying
physical capture was not independently located in the inspected checkout.
Those records report one xHCI controller among 15 PCI handles, BAR0
`0xF7C20000`, 64-bit aperture `0x10000`, version `0x0100`, CAPLENGTH `0x80`,
32 slots, 21 ports, 8 interrupters, 32-byte contexts, AC64, DBOFF `0x3000`,
RTSOFF `0x2000` and HCSPARAMS2 `0x84000054`. Bits 25:21 are Hi and 31:27
are Lo, yielding 16 scratchpads. The earlier v1.1 count of 512 was a decoder
error. These are firmware-stage read-only measurements. PCI vendor/device,
kernel MMIO access, ownership, DMA remapping and native HID on this boot
remain unverified. Do not substitute SARAH_DT's `8086:06ED` identity.

## Server implementation

`kernel/core/xhci.cpp` scans PCI class `0C/03/30`, validates a BAR and maps
capabilities, walks bounded extended capabilities, requests OS ownership,
checks BIOS/OS semaphores, and masks legacy SMI writes to preserve reserved
bits without acknowledging RW1C status. It requires halt before disabling
bus mastering, verifies BME readback, and resets with BME off. Reset retires
IOMMU evidence. Source checks cover the old ownership and BME ordering defects.

The implementation has command, event, endpoint-zero and interrupt rings,
DCBAA, ERST, contexts and bounded scratchpad storage. It checks physical
alignment and 64 KiB boundaries. Endpoint context construction preserves DCS
in the dequeue pointer. EP0 reserves cycle-tagged TRBs, handles wrap and
quarantines a timed-out ring instead of reusing outstanding transfers.
Timeout conversion uses the PIT rate with a phase guard. The R11 report
records QAC descriptor, transfer and separate press/release evidence, and R12
records two virtual keyboard runs with modifiers and focused Notepad text.
These runs qualify their respective historical images only.

The bounded descriptor parser accepts a boot keyboard interrupt-IN endpoint.
Reports enter `usb_hid::receive_boot_keyboard_report`, then the input manager
and focused desktop window. The xHCI path selects the first connected port
and configures a boot keyboard. The generic HID class can decode mouse state,
but the xHCI transport does not configure or deliver an xHCI mouse. General
multi-device enumeration, detach/reconnect recovery and physical HID remain
unqualified. PS/2 keyboard delivery goes directly to the desktop, while PS/2
mouse input uses the input manager. A USB connector may still produce PS/2
events through firmware emulation. R13 distinguishes configured, available,
initialized, preferred, active and last-event-source providers. R13 guest
qualification did not complete.

R14 removed the permissive direct-physical admission. R15/R16 provide offline
mapping and qualification work. R17R4–R6 add a bounded software manager,
serialized service, PCI/ACPI route revalidation and a 64 KiB permanently
reserved loader-data-backed pool. The pool is software-only. It supplies no
hardware-active mapping or isolation proof. The xHCI path still sets isolation
to unknown and `dma_policy::evaluate` rejects it. R17R6 reports 70 trusted
ownership checks, earlier 977 manager and 27 service checks, 330 xHCI, 27 USB
HID, 56 keyboard, 25 input-manager and 163 diagnostics checks. Its QAC
reservation was blocked, no guest launched, and `PHYSICAL_BOOT_HOLD` remains.

## UEFI implementation

MI8 validates PCI identity, BAR agreement and firmware resource descriptors,
including EDK II alignment masks. MI9 copies bounded resource records and
the memory map into loader-owned storage. Its kernel-side diagnostic checks
PCI identity, aperture, descriptor coverage and a read-only UC/NX MMIO mapping
for capability offsets `0x00–0x18`. It does not map operational registers or
initialize xHCI. MI9 reports 533 hosted assertions, but its NativeAOT build
was blocked by missing managed artifacts and unresolved runtime/link work.
No post-ExitBootServices kernel execution was demonstrated. The standalone
EFI diagnostic is not a USB HID driver. The corrected scratchpad field order
is present in both C++ and C#.

## Compatibility matrix

| Subsystem | Disk Manager | Server Modern Input | UEFI Modern Input and integration decision |
|---|---|---|---|
| PCI and MMIO | AMD64 CF8/CFC discovery; UHCI startup and existing MMIO helpers | PCI scan, BAR validation and xHCI MMIO helpers | Loader PCI I/O resource descriptors and kernel handoff are separate ABI work. Reuse read-only PCI census only. Segment 0 only. |
| Ownership and reset | No xHCI ownership or reset | Bounded USBLEGSUP handoff, SMI masking, halt/reset and BME checks | Firmware resource discovery does not prove ownership. No reset or BME changes in DM. |
| Memory and DMA | Kernel image physical-base arithmetic used by legacy drivers; no requester-bound DMA mapping service | Boot memory-map validation, static workspaces, software IOMMU service and fail-closed policy | MI9 validates MMIO pages, not DMA mappings. Porting requires memory-map lifetime, trusted allocation, address width and requester-specific hardware isolation. Blocked. |
| Rings and transfers | UHCI descriptors and BOT are gated with storage startup | xHCI command/event/transfer rings, scratchpads, contexts and EP0 | No production UEFI transport. Server code depends on its DMA, timing and diagnostic helpers. No ring programming admitted. |
| HID and events | Existing generic HID code and mouse polling, PS/2 keyboard/mouse; no native xHCI backend | Boot-keyboard parser and queue delivery, single selected device; PS/2 remains separate | No HID transport. Mouse report transport and concurrent keyboard/mouse delivery require further work. |
| Interrupts | Legacy IRQ1/IRQ12 and PIT | Polling event ring with PIT-backed waits, input queue and provider diagnostics | No firmware runtime input provider. Adapt only with verified timer and event ownership. |
| Boot and tests | Recon-required loader profile, storage callback gate and hosted storage suite | UEFI memory-map handoff, xHCI and HID hosted suites, historical QAC keyboard evidence | MI9 adds resource handoff and hosted fixtures, no bootable kernel. No bootloader or architecture changes imported. |
| Storage admission | Recon quarantines VirtIO block, ATA, AHCI, NVMe, UHCI/USB storage, mounts and proof paths | USB keyboard code is not storage authorization | Keep all existing gates. No BOT/UAS, SCSI, block registration or filesystem mount is added. |

## DMA and containment

Contiguous physical backing and CPU page mappings do not establish a
device-visible address. The Server static workspace checks bounds and loader
ownership, alignment, address width and lifetime assumptions. x86 coherent
memory and barriers do not provide IOMMU isolation. R17R6 validates PCI
routes and software records, but does not publish hardware translation tables,
complete invalidations or verify isolation and fault containment. Intel DMAR
and AMD IVRS discovery are observations, and ambiguous or unsupported routes
remain blocked. Neither absent tables nor disabled translation authorizes
direct DMA. The current policy also needs BME observed off, verified ownership
and a halted/reset controller before authorization.

The existing xHCI failure path attempts a bounded halt before disabling BME.
If halt cannot be verified it leaves BME enabled and retains the workspace.
That is not a qualified revocation or reclamation protocol. Firmware ownership,
outstanding DMA, hardware domain setup, invalidation and fault containment need
independent proof. No firmware protection settings were changed.

## Diagnostic and isolation

On AMD64 recon boots, before interrupts and driver startup, the new census
reads PCI identity, class, header and command registers via configuration
mechanism 1. It visits segment 0 and reports at most 16 USB controllers,
while counting all discovered controllers. It writes only the CF8 address
selector, never PCI configuration data. Serial records include BDF, vendor,
device, interface and BME state. The summary marks ownership unknown, DMA
blocked, initialization not attempted, ports not examined, HID not enumerated,
and zero input reports/events from this path. These zeros are not a measurement
of all desktop input. There are no rejected transfer operations because none
are submitted. The existing storage admission code is unchanged. No BAR MMIO,
port reset, USB control transfer, storage registration or mount is added.

## Qualification and package

Fresh hosted storage qualification passed 1,536/1,536, including the 13 boot
profile checks and 249 USB Mass Storage checks within the total. Gate H passed
24/24 and the PS/2 FIFO 9/9. The separate PCI census test passed 12 checks.
The AMD64 freestanding kernel built successfully. The initial make invocation
used an incompatible shell and failed; the successful retry used `SHELL=cmd.exe`.
No native keyboard or mouse delivery was implemented or verified.

QAC 2.0.0 granted exclusive acceptance for both virtual runs. Recon run
`8733bff04cbd4db5b112bef12809e924` detected QEMU xHCI `1B36:000D` at
`0000:00:04.0`, with BME on at discovery. It reached the desktop with
storage startup and automatic mounts skipped. QMP accepted key and pointer
injections with virtual USB devices attached. Native HID delivery was not
enabled or demonstrated. QMP recorded no writes to the read-only ISO.

Normal run `12971e67779f4ae496fadb2bed4f99f1` reached the desktop and
registered one virtual USB Mass Storage device through UHCI. The read-only
fixture was unchanged, with zero write operations. Both QAC processes exited
0 after QMP `quit` and released their reservations. A separate managed
development session resumed immediately after the normal run, so the global
postflight census was not empty. The runner consequently reported an overall
failure. The per-reservation release and guest markers were independently
verified in `qualification-summary.json`. No other session was modified.
The recon run had virtual HID devices attached to xHCI. It did not attach
USB storage to that controller. The storage quarantine is supported by the
unchanged production gate, hosted tests and the boot skip markers. A further
mixed-device run was deferred while QAC remained occupied.

Diagnostic package and logs are under
`E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm38/dm38-5-modern-input/`.
The package uses the verified DM38-4 recon loader and ramdisk with the new
kernel. Its ISO and GPT image are for diagnostic qualification only. The
package provenance and full hashes are in `package/provenance.json`, the
ESP manifests and adjacent checksum files. No physical USB was written.

The diagnostic ISO SHA-256 is
`FABF3C1009FBA63641A8394AC20D91DDB088BC050FD45877006A7F6287FBBE0B`.
The GPT USB image SHA-256 is
`E073219148335D5A930943A64346E5F8EC51ED14659CB913EBC6B405B8AEDB21`.
The kernel SHA-256 is
`D940EE16D059D63489D18CF5E3804A7831FE0FBED6C4A9C9C184E62EE1824FAD`.
`package-sha256.csv` covers all package files. The new media contain the
PCI diagnostic only and are not approved for physical HID execution.

QAC evidence is in `qac/recon-02` and `qac/normal-02`, including commands,
serial logs, QMP block statistics, shutdown events and reservation logs.
Fresh `git ls-remote` failed with SSH public-key authentication denied.
The local commit was retained. No push was attempted because live remote
ancestry could not be verified. Credentials and history were unchanged.

## Next work

First qualify a requester-bound hardware DMA mapping and revocation contract
with verified ownership, isolation, reset and failure containment. Obtain
exclusive QAC admission for virtual tests. Then develop and test bounded
keyboard and mouse transports, concurrent devices, disconnect and provider
identity against the existing event paths. Keep storage class admission
separate. Only after those gates and a source-matched package pass may the
owner consider a supervised physical HID test with all internal drives
disconnected. SPARE-CAR-PC physical xHCI execution remains on hold. Stage B
storage testing remains unauthorized.

## DM38-6R1 follow-up

[DMA mapping and revocation](DISK_MANAGER_PHASE_DM38_6R1_PRODUCTION_DMA_MAPPING.md)
records the bounded ownership pool, software stop sequence and remaining
hardware enforcement gates. Physical xHCI and storage remain unauthorized.
DM38 stays active.
