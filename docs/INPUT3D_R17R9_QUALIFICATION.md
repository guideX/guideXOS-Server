# INPUT3D-R17R9 qualification

## Outcome

**R17R9_FIRMWARE_RESOURCE_PARTIAL**

The native guest accepted genuine firmware resources, mapped AHCI read-only,
sampled registers and retired the mapping. Two independent QAC-launched boots
of the final artifact reached the main loop, and a separate input probe
delivered a PS/2 key to Notepad. QAC reported degraded exclusivity during
these reservations. The runtime observations are retained as evidence, but
the final artifact does not have two clean exclusive acceptance runs.
Global ownership and hardware isolation remain blocked independently.

## Repository and provenance

The starting branch was MODERN_INPUT at 053409dac30a48d939dddbbf35502e19157d6c33.
The initial tracked and untracked worktree was clean. Ignored files were
inventoried and retained. Git integrity checks passed. Implementation commits
edbb37a3, 222d65a1 and 688bc5d6 contain the runtime changes. The final image
was built from 688bc5d66168e8b3a01cc88a8bfbafa1d9666096. Subsequent commits
contain tests, qualification tooling and documentation. The final branch
and synchronization state are recorded in the task completion report.

The original ESP/build-identity.txt was preserved with SHA-256
97ce22c77e0fc1b3e5c20f9764f9e26ce3597365e5a5defb62ea82f767072218.
Packaging used an isolated detached worktree with only its build-identity
modified at packaging start. The manifest therefore reports a dirty staged
worktree. The runtime source commit is recorded above. Earlier ISOs and
evidence remain intact. The final artifact has a WP suffix because the
original requested filename already holds the earlier strict-parser candidate.

## Firmware and boot lifecycle

The x64 UEFI loader locates PCI I/O protocol handles, obtains each location,
reads identity, class and BARs, and queries GetBarAttributes for assigned
memory BARs. It frees temporary descriptor buffers, the handle array and
scratch memory before the final memory map. No SetBarAttributes, PCI writes,
BAR sizing probes or bus-master enable are used for discovery. Existing loader
BAR sizing and bus-master modifications were removed.

The primary reference is [UEFI 2.11 PCI Bus Support, section 14.4.18](https://uefi.org/specs/UEFI/2.11/14_Protocols_PCI_Bus_Support.html).
The parser accepts one fixed QWORD memory descriptor and End Tag, checks
the explicit length, base, width, translation, alignment, overflow and
optional checksum. I/O BARs, unsupported descriptor shapes and inconsistent
ranges are excluded. The first strict candidate rejected all seven QEMU
descriptors. [EDK II PciBusDxe](https://github.com/tianocore/edk2/blob/master/MdeModulePkg/Bus/Pci/PciBusDxe/PciIo.c)
reports an alignment mask in AddrRangeMax. For EDK II vendor identification
only, the loader accepts that shape when the mask equals length minus one
and the programmed base and alignment agree. Flags distinguish this case.
The vendor string is a compatibility hint, not authentication.

GetBarAttributes has no separate buffer length. The parser checks that the
fixed 48-byte span lies in an appropriate firmware memory-map region before
reading it. This cannot prove the exact pool allocation boundary. Parsing
therefore depends on conforming firmware for that boundary and rejects other
descriptor shapes. A malicious firmware implementation remains outside this
trust model.

All PCI discovery ends before the first ExitBootServices attempt. The bounded
retry loop uses preallocated memory and only GetMemoryMap and ExitBootServices
after an invalid key. It halts on failure. Hosted mocks exercised success,
allocation failure, missing handles, invalid locations, malformed descriptors,
cleanup and an invalid-key retry. Guest boots exercised successful exit.

## ABI and admission

BootInfo v5 adds an inline little-endian resource section in loader-owned
memory. The section has a 32-byte header, version 1, 40-byte records and a
maximum of 64 records. The header includes total and record sizes, count,
flags and a byte-sum checksum. Records carry segment/BDF, PCI identity and
class, BAR index and width, base, length, provenance and validation flags.
The checksum detects accidental damage. No protocol pointer or handle is
passed. The kernel accepts the prior v4 layout without resource authority.

The kernel validates the bounded section, copies it once, requires complete
discovery and rejects duplicate or overlapping claims. It checks native
identity, class, BAR encoding and base, and excludes overlapping RAM or
firmware memory. The handoff is tied to the current topology epoch.
Re-enumeration or identity and BAR changes invalidate it. Missing or partial
data disables observation. The guest reported seven handles, seven queries,
seven accepted EDK II alignment descriptors and zero rejects. Both final
boots accepted seven records and revalidated the AHCI BAR.

## Mapping and observation

The boot-only observer uses the existing page-table mapper with exclusive
supervisor, uncached, NX and read-only mappings. Read-only admission requires
CR0.WP. Existing window or identity aliases are rejected. The mapping is
limited to verified whole pages and the register reader checks bounds,
identity, BAR and epoch before each read. No raw pointer escapes the scoped
adapter. The bounded lease state tracks generations and references, blocks
new readers on retirement and permits unmap after drain. Failed unmap
quarantines the mapping. The current implementation relies on the
single-processor kernel and local TLB invalidation. SMP requires a qualified
cross-processor shootdown.

Both final boots reported AHCI 8086:2922 at 0000:00:1f.2, BAR5 81084000,
extent 1000, mapping generation 1 and MMIO=RETIRED. CAP=C0141F05,
GHC=80000000, PI=0000003F, VS=00010000 and six ports were observed.
AHCI 1.0 does not provide the optional CAP2/BOHC path here. Their logged zero
values are defaults. The observer reads supported port registers within the
verified extent. It never writes control registers, acknowledges interrupts,
submits commands or dereferences DMA buffers.

The serialized IOMMU service retains the observation as informational evidence
bound to the requester and epoch. Firmware handoff and drain remain UNKNOWN,
DMA remains BLOCKED. The R14 refusal is visible as
XHCI DMA blocked: VTD_TRANSLATION_DISABLED_MAPPING_UNAVAILABLE.
No live IOMMU programming, native xHCI DMA or ownership promotion occurs.

## Guest evidence and QAC

The final artifact was run using QEMU 11.0.0
(v11.0.0-12122-ga4bb4b10c9), q35, 1024 MiB, EDK II, Intel IOMMU,
QEMU xHCI, headless display and read-only ISO. Each run used a separate
variable store and QAC acceptance reservation. QMP identity and the
registered child were checked before shutdown.

| Run | Reservation | Result |
| --- | --- | --- |
| Boot1 | ff1a2424124b41ee8601868ec9981598 | Main loop, resources, AHCI, DMA blocked, quit and release |
| Boot2 | 95f06ec65c304712a050a52f93461e27 | Same milestones |
| InputProbe | d90147bfc0a14e4f86607f08ec5052b4 | PS/2 A delivered to Notepad |

These three runs and subsequent bounded repeats reported QAC degraded
exclusivity. A live QAC census during one repeat labeled the same PID that
the CLI had registered as unmanaged/foreign, while listing zero reservations.
This suggests a coordinator classification or visibility issue. It does
not establish that no other process existed throughout the runs. No foreign
process or reservation was changed. The qualification runner now rejects
degraded reservations. A clean exclusive pair for the final artifact
remains required.

The preceding EDK candidate, SHA-256
e4a9910e5623296576c820a7efbefa636c9a4808466f462a8befa7ced9cdc3bc,
had two QAC-launched boots without recorded degradation warnings and a
successful input probe with a degradation warning. It predates the CR0.WP
admission check and is not the final artifact.

Run directories, serial logs, QMP logs, reservation messages and preflight
and postflight censuses are retained under out/input3d-r17r9/runs.
No screenshot was captured in the headless profile. All owned guests exited
with code zero and reservations were released. The final census reported zero
QEMU processes, foreign processes, reservations, managed sessions and queue
entries.

## R17R6 acceptance debt

The R17R6 ISO was reauthenticated at 91,293,696 bytes with SHA-256
9970893bf3fce84f166d64d9199a6c5af86eee60fb1acc4e140ce7ae67011694.
The R17R8 two-boot evidence remains valid for boot and cleanup. The new
R6InputProbe reached the desktop and delivered a PS/2 key while DMA remained
blocked, with a QAC degradation warning. Native PCI inventory and candidate
DMAR routing were visible in serial logs.

The existing R17R6 image lacks explicit service initialization and
generation-safe operation markers, genuine kernel buffer ownership proof and
software domain association proof. Those detailed gates remain unresolved.
No destructive invalidation tests were attempted. The R17R9 observation
does not retroactively establish R17R6 acceptance.

## Global requester ownership and Gate E

The native guest reported seven functions in segment 0. Each showed BME=1
in the read-only inventory and candidate DRHD FED90000. The route used by
the xHCI authorization path remained unsupported. Firmware owner, kernel
owner, aliases, drain, mapping ownership and isolation remain unverified.

| BDF | Identity | First unresolved prerequisite |
| --- | --- | --- |
| 00:00.0 | 8086:29c0 host bridge | Ownership and isolation evidence |
| 00:01.0 | 1234:1111 VGA | Retained mapping or qualified stop and drain |
| 00:02.0 | 8086:10d3 Ethernet | Owner and ring drain |
| 00:03.0 | 1b36:000d xHCI | Owner, drain and isolation |
| 00:1f.0 | 8086:2918 ISA bridge | Ownership and isolation evidence |
| 00:1f.2 | 8086:2922 SATA | Firmware ownership and DMA drain |
| 00:1f.3 | 8086:2930 SMBus | Ownership and isolation evidence |

DMA capability is not inferred solely from BME. Gate E is BLOCKED.
The first global blocker is qualified ownership and drain evidence for all
requesters, followed by verified translation, invalidation and isolation.
An idle-looking register sample does not establish quiescence.

## Hosted tests and builds

The expanded firmware and lifetime suite passed 117 checks, including
malformed descriptors, 32-bit and 64-bit ranges, header corruption,
conflicts, identity and BAR mismatch, exit retry, bounded concurrent leases,
stale tokens, retirement and quarantine. It is hosted evidence. Not every
firmware allocation failure mode or hardware mapping failure was exercised
in a guest. Static MMIO mapping source checks passed.

| Reexecuted suite | Result |
| --- | --- |
| R17R4 manager | 977 passed |
| R17R5 service | 27 passed |
| R17R6 trusted ownership | 71 passed |
| R17R7 AHCI | 443 passed |
| R17R8 PCI resources | 33 passed |
| IOMMU ownership model | 81 passed |
| VT-d offline image and qualification | 52 and 48 passed |
| Intel DMAR | 92 passed |
| xHCI | 330 passed |
| USB controller | Pass |
| USB HID, keyboard, input manager | 27, 56 and 25 passed |
| Modern input diagnostics | 163 passed |
| Python INPUT3D tests | 8 passed with the release environment and final ISO |
| QAC plan policy | 17 passed |

No dedicated AMD IVRS, native memory-manager or storage suite was identified
for this run. The guest reported IVRS absent. The regression results above
are current executions, with logs under out/input3d-r17r9/regression and
regression-final.

The x64 UEFI MSBuild and isolated freestanding AMD64 kernel builds passed.
The kernel used GXOS_INPUT3D_DIAGNOSTICS=1 and
GXOS_INPUT3D_SKIP_PCI_AUDIO=1. The linked kernel includes the service and
observer. The unrelated PacMan audio-link path was left untouched.

## Artifact

Final ISO
dist/guideXOS-ModernInput-INPUT3D-R17R9-FirmwareResources-WP-QAC.iso

Size 91,293,696 bytes. SHA-256
daf279d88c5e39b29249616dc0c2cf479a849cefa1da32961212d48837c5f6cd.

| Embedded input | SHA-256 |
| --- | --- |
| UEFI loader | 675b29747e64e1a7c986f2bbfb5bfd5410aad44326d98f6c52259f8970c910ee |
| Kernel | 3ad367cdaa04b0f71740245d6c4027435b49be617511d3209f7a6773268ae324 |
| Ramdisk | 9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9 |
| EFI FAT32 image | 2b4a0405a5b0fc3346901d40f83f9c9639a581e6e2c48b2c41b814c734708140 |

The canonical packaging process statically verified ISO9660, the UEFI
El Torito entry and FAT32 image. The companion checksum and manifest record
the inputs, source revision and flags. Static verification launches no guest.

## Safety and next scope

.phase-modern-input remains last_completed=INPUT2 and next_expected=INPUT3.
PHYSICAL_BOOT_HOLD remains active. No physical boot, firmware changes,
physical MMIO, PCI Command changes, passthrough, physical storage writes or
DMA activation occurred.

Recommended R17R10 scope is to resolve clean QAC exclusivity evidence and
design qualified per-requester ownership, drain and isolation evidence for
the full inventory. Keep R14 refusal and the physical hold. Do not activate
hardware translation or native xHCI DMA until the separate ownership and
isolation prerequisites are established. R17R10 and R18 were not started.
