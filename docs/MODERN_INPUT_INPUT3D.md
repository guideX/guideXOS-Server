# guideXOS Modern Input — INPUT3D hardware diagnostics

INPUT3D adds a boot-time diagnostic snapshot and a persistent desktop overlay
for investigating USB/xHCI input failures. It does not implement the xHCI HID
transport.

## Production boot path audited

The AMD64 UEFI path is: UEFI loads the kernel and BootInfo, establishes
identity-mapped page tables, exits boot services, and jumps through the handoff
trampoline; AMD64 `_start` disables interrupts, installs the kernel stack, and
calls `kernel_main()`. The Multiboot path enters the same kernel entry with a
different handoff and framebuffer initializer. The kernel accepts that memory
context, initializes the framebuffer, probes VirtIO-GPU, initializes the
desktop, and paints the first desktop frame before enabling IDT/PIC interrupts
and the 100 Hz PIT.

After the first paint, the kernel initializes PCI audio (including its PCI
scan), calls the modern-input PCI USB-host scan, initializes the selected xHCI
controller, and attempts one bounded device descriptor enumeration. It then
initializes storage and VFS, refreshes the desktop, initializes NIC/network
services (including DHCP where applicable), initializes PS/2 and the input
manager, prints feature diagnostics, and enters the main event loop. The main
loop does not run concurrently with boot initialization; timer interrupts can
run after PIT setup, but the event loop begins only after those synchronous
boot services return. Storage, network, and input setup can therefore delay
main-loop entry after the xHCI panel has already been painted.

The framebuffer path is the existing desktop back buffer and `present()` call.
The first frame predates PCI audio and modern USB discovery. Later explicit
desktop paints replace the whole software canvas, including the earlier
diagnostic panel; no early framebuffer draw competes with the compositor. The
physical and QEMU production paths share this ordering. UEFI versus Multiboot
changes the handoff/framebuffer setup and physical-base configuration, not the
ordering after the handoff.

PCI audio discovery is a separate PCI scan before the modern-input USB-host
scan. `BootStage::PciDiscoveryEntered/Completed` bracket PCI audio
initialization. The panel's `PCI ... scan=...` fields describe the later
bounded USB-host PCI scan, whose entry is published by
`scan_host_controllers()` itself. A completed audio scan therefore remains
distinct from a not-yet-invoked USB-host scan.

Later, `kernel_main()` initializes the input manager and its main loop calls
`input::poll()`. The generic USB HID decoder is present and is initialized by
the input manager, but the xHCI code does not discover HID interfaces, submit
interrupt reports, decode xHCI reports, or route them into the input manager.
Those stages are displayed as `UNSUPPORTED`; zero report/event counters are
not treated as transport evidence.

## Diagnostic behavior and limits

- The fixed-size, lock-protected snapshot is shared by PCI/xHCI startup and the
  existing desktop renderer. The desktop reads a copy; it does not drive the
  controller. The first `FAIL`, `TIMEOUT`, `BLOCKED`, or unsupported DMA
  prerequisite includes a copied controller identity and stage result and
  survives later status updates or enumeration. Unsupported HID stages remain
  implementation frontiers and do not become hardware failures.
- Up to eight USB controllers retain independent PCI and initialization
  results. Aggregate counts include additional controllers, which are
  reported as omitted. The existing xHCI driver selects and initializes only
  the first xHCI controller in PCI discovery order; the remaining controllers
  are shown as not attempted. If that controller cannot be represented in the
  bounded snapshot, initialization is blocked rather than run without a
  corresponding diagnostic record.
- DMA prerequisites check each static ring, context, and control buffer for
  physical translation within linker-defined kernel image bounds, required
  alignment, and the controller's AC64 limit. UEFI supplies the physical base;
  the bootloader allocates the complete kernel image span in one contiguous
  `AllocatePages` allocation and loads PT_LOAD segments at offsets within it.
  This provides the bounded backing contract for the static xHCI regions; it is
  not a general-purpose DMA allocator. The kernel does not equate MMIO virtual
  addresses with DMA addresses.
- INPUT3D-R5 reads the controller's advertised scratchpad count and the
  operational PAGESIZE bitmap. It reserves a fixed 1.0625 MiB static pool for
  at most 16 pages of at most 64 KiB each, including alignment slack. It
  constructs the scratchpad array only after validating physical alignment,
  non-overlap, range overflow, and AC64 addressability. Unsupported count or
  page requirements fail closed before xHCI ownership, halt, or reset. The
  array is registered through DCBAA[0]; zero-scratchpad controllers leave that
  entry zero. Storage remains static for kernel lifetime.
- The UEFI bootloader checksum-validates a bounded ACPI RSDP/root-table scan
  for DMAR/IVRS. A valid scan with neither table permits the direct-physical
  path; an unknown scan or advertised remapping table blocks controller DMA
  because no IOMMU domain/mapping contract exists. The scan does not inspect
  remapping-unit enable registers, so `NO ACPI REMAP TABLE` is evidence about
  firmware description, not a hardware register proof that translation is
  disabled. Active IOMMU state remains unknown on the VivoBook until a
  standard platform contract or physical read-only measurement supplies it.
  No IOMMU is disabled or bypassed by software.
- The direct path currently assumes the standard coherent x86 PCIe DMA model
  and the existing WB mapping of the loaded kernel image. DMA publication and
  consumption use the architecture's `sfence`/`lfence` helpers; there is no
  cache-maintenance API for non-coherent systems. Such systems and
  non-x86 architectures remain unsupported by this contract.
- Command/Event Ring, ERST, DCBAA, context, EP0 ring, and control-buffer
  physical addresses are cached only after complete range/alignment/AC64
  validation. The command Link TRB cycle is published before its doorbell on
  wrap. Polling event consumption uses bounded cycle checks and advances ERDP
  with EHB after consumption. Controller-owned memory is static and currently
  scoped to the first selected controller; other discovered controllers retain
  independent diagnostic identities and remain not attempted.
- After Run/Stop succeeds, the selected controller reads every advertised
  PORTSC and logs BDF, port index/count, CCS/PED, speed, link state, the full
  raw status word, and the relevant change/error bits. The aggregate snapshot
  records connected count and first connected port. A failed PORTSC read now
  fails the root-port stage instead of being reported as a successful scan.
- Enumeration remains limited to the first connected root port and one device
  descriptor. Completion status and descriptor identity are recorded only
  after observed transfers. A missing xHCI controller is shown by the real PCI
  counts; it is not presented as a failed initialization attempt.
- The panel is compiled only for an AMD64 diagnostic build, appears on normal
  desktop redraws, and uses the existing framebuffer/desktop renderer. It
  needs no input, filesystem, or network services. COM1 logging remains
  available before the desktop.

## INPUT3D-R2: PCI discovery visibility

The production AMD64 call path was present in both `370e4958dc5b` and
`b14073a16da0`: after diagnostic initialization, framebuffer setup, the first
desktop paint, interrupt setup, and PCI audio initialization,
`kernel_main()` calls `usb::diagnostics::scan_host_controllers()`, then xHCI
controller initialization. The scan itself is not conditional on
`GXOS_INPUT3D_DIAGNOSTICS`; that define selects the overlay renderer. The R1
USB scan still enumerated PCI devices and published its result. Its replacement
of the old direct BAR capability read with validated xHCI MMIO mapping did not
remove or guard the scan call.

The first desktop paint happened before the scan. R1 only requested a later
redraw, which was painted after the remaining boot initialization. The panel
could therefore continue showing its initial snapshot while boot was still in
progress. In addition, a successful
zero-controller scan did not update the `Latest` stage, which could leave that
line saying `PCI discovery NOT ATTEMPTED` after the aggregate scan result had
changed. The R1 ISO manifest says it was packaged with `-SkipBuild`; its
embedded kernel hash matched the ESP build identity and the manifest, but that
package step did not compile the source revision again.

R2 publishes bounded scan states (`NOT INVOKED`, `ENTRY REACHED`,
`SCAN COMPLETE`, `NO CONTROLLERS`, or `FAILURE`), records the completed PCI
stage even when no USB controller is found, and paints the entry, discovery,
and xHCI results before unrelated boot services can delay the next desktop
loop. First-failure evidence remains sticky. The R2 kernel was force-rebuilt
with diagnostics enabled and its hash was checked against the ESP build
identity before packaging. The ISO packaging step used `-SkipBuild` because
the full wrapper build stopped in an unrelated PacMan native-package link;
the package manifest verifies the fresh embedded kernel and release ISO boot
structure. QEMU evidence does not establish physical hardware acceptance.

The audit also found two concrete hazards in the existing xHCI path: several
DMA register writes used kernel virtual addresses instead of translated
physical addresses, and the initial eight-byte device descriptor prefix was
validated with the full eighteen-byte rule. DMA translation/alignment/address
width checks and complete 64-bit register writes now guard initialization;
the descriptor prefix has its own validator. Root-port reset writes avoid
clearing unrelated write-one-to-clear status bits. IOMMU presence and physical
qualification still require real-machine evidence.

## INPUT3D-R3: execution, publication, and presentation

R3 adds a fixed-size boot-progress record to the existing diagnostic snapshot.
Each executed milestone advances a boot sequence. Each diagnostic writer
advances a separate snapshot sequence under the snapshot lock. `initialize()`
is called once at kernel entry; the PCI scan is no longer marked `ENTRY
REACHED` by a caller before the scan function is entered. `begin_pci_enumeration`
is owned by `scan_host_controllers()`, and the first-failure record is not reset
by that transition. `copy_snapshot()` remains a bounded value copy of the one
shared instance.

The desktop panel shows the latest boot stage, boot sequence, snapshot
sequence, and displayed frame sequence. After the existing
`framebuffer::present()` returns, the renderer acknowledges the snapshot
sequence and emits a COM1 `INPUT3D: panel presented` breadcrumb. In the normal
main-loop cadence, `presentation_pending()` requests a redraw only when a
newer diagnostic snapshot exists. This uses the existing redraw flag and full
desktop renderer; there is no diagnostic paint loop, no interrupt-context
rendering, and no dependency on pointer or keyboard activity. During
synchronous hardware scans, the display cannot repaint until the call returns.
The serial milestone and snapshot sequence still show execution advancing
while the visible frame retains its earlier sequence.

The first desktop paint happens before PCI audio and USB discovery. R3 does not
infer a hang from a quiet panel. A screenshot that says `NOT INVOKED` is
consistent with a capture before the USB scan; without a capture time series
or serial output from that physical boot, whether progress later stopped is
undetermined. If a boot reaches the main loop, snapshot changes are repainted
without input. If it stops during a synchronous hardware stage, the last
presented milestone remains visible and COM1 identifies the most recently
executed boundary.

Hosted tests cover milestone ordering, state names, sequence monotonicity,
empty and successful PCI scans, multiple controllers, first-failure
retention, repeated publication, reset behavior, stale presentation, early
paint followed by controller failure, formatting termination, and small-panel
layout. These tests validate snapshot state, not pixels. A post-`present()`
serial acknowledgment is software render-state evidence; it is not physical
scan-out or bare-metal USB qualification.

## INPUT3D-R4: PCI startup frontier and controlled audio isolation

The reproduced physical frontier is still the VivoBook report at build
`27980591f302`: the panel reached `PCI_DISCOVERY_ENTERED`, then remained there
for about five minutes with USB scan `NOT INVOKED`, zero xHCI controllers, and
no first failure. That evidence locates the last published broad boot stage;
it does not identify PCI audio or prove an xHCI fault.

### Audited AMD64 call path

In `kernel/core/main.cpp::kernel_main`, after the first desktop presentation,
IDT/PIC initialization, PIT setup and IRQ0 registration, startup records
`PciDiscoveryEntered`. UEFI physical-base setup for PCI audio, native audio,
and xHCI is immediately before that marker. The kernel paints the panel, then
calls `kernel::pci_audio::init()`. When that returns, it records
`PciDiscoveryCompleted`, logs the audio controller count, paints again, and
calls `kernel::usb::diagnostics::scan_host_controllers()`. After the USB scan
returns, it paints and calls `kernel::usb::xhci::controller::init()`, then
continues to storage, networking, input initialization and the main loop.

`PCI_DISCOVERY_ENTERED` is a broad `kernel_main` stage boundary immediately
before PCI audio initialization. It is not an internal PCI-audio scan marker.
The original R3 panel therefore could not tell whether execution entered the
audio function, scanned PCI, probed an HDA controller, or returned from audio.

The relevant source call graph is:

```text
kernel_main (kernel/core/main.cpp)
  ├─ set PCI audio / native audio / xHCI physical bases (UEFI path)
  ├─ record PciDiscoveryEntered; desktop::draw()
  ├─ pci_audio::init()                         [normal diagnostic variant]
  │    ├─ scan_pci_audio()                     [pci_audio.cpp]
  │    │    ├─ 256 buses × 32 devices × 8 functions
  │    │    ├─ CF8/CFC vendor and class reads
  │    │    ├─ multimedia class filter: HDA 04/03, AC'97 04/01
  │    │    ├─ BAR0 and BAR1 (for a 64-bit BAR)
  │    │    └─ PCI command update: IO, memory, bus master
  │    └─ each discovered HDA controller:
  │         ├─ hda_reset()
  │         ├─ hda_init_corb_rirb()
  │         └─ hda_enumerate_codecs() → hda_send_verb()
  ├─ record PciDiscoveryCompleted; desktop::draw()
  ├─ scan_host_controllers()                    [usb_controller.cpp]
  ├─ desktop::draw()
  └─ xhci::controller::init()                   [xhci.cpp]
```

The PCI audio scan is synchronous and checks 65,536 BDF functions. On AMD64,
configuration accesses use direct CF8/CFC port I/O. There is no software
timeout or interrupt wait around a synchronous port instruction. The driver
does not take a startup lock, register an audio interrupt handler, allocate
memory, or wait for an audio interrupt during this path. The diagnostic
snapshot lock is held only while copying or publishing fixed-size state; no
controller access or framebuffer paint occurs while it is held.

For an audio-class device, the scan reads BAR0 and the upper BAR dword when the
BAR declares a 64-bit memory resource, then sets PCI command bits `0x0007`.
HDA BAR access in `pci_audio.cpp` casts the BAR physical value directly to a
volatile pointer. Unlike the R1 xHCI path, that audio code does not validate a
mapped virtual span before its first register access. A bad or absent mapping
can therefore cause a synchronous fault before later USB discovery. The audio
scan also enables BAR decoding before testing an HDA MMIO register.

The HDA reset has fixed spin delays and a 1,000-read CRST poll. HDA verb
response polling is capped at 100,000 iterations with a bounded delay per
iteration. Codec node and widget ranges are checked using 16-bit end
arithmetic; malformed ranges that exceed the 8-bit node space are rejected,
and the loops cannot wrap an 8-bit counter indefinitely. Verb response
failures now propagate to the codec-enumeration and probe result. These
polling paths can time out and return; raw PCI reads and direct HDA MMIO reads
cannot safely be declared timed out by checking a clock around them.

### Diagnostic frontier and bypass

Diagnostic builds keep a fixed 16-record startup trace. Each record has a
monotonic enter sequence, a separate return sequence, operation/status,
optional BDF, IDs, class, config offset, result and error code. The snapshot
preserves the most recently entered operation separately from the most
recently returned operation. `IN PROGRESS` remains distinct from `TIMED OUT`;
the code only reports a timeout when a bounded polling operation actually
expires.

PCI config transactions are recorded for the sparse class-filter read of a
present PCI function and for transactions on a known audio-class function.
The scan's exhaustive vendor-ID probes (including 65,536 empty BDFs) are not
written one by one to serial or the bounded trace. A stopped vendor-ID access
before a PCI identity is known would therefore leave the last visible
frontier at `PCI_AUDIO_SCAN_ENTER`; the hardware instruction cannot be
interrupted safely. This keeps ordinary probing from generating unbounded
text or per-read rendering while still showing the full BDF/ID/class context
for audio BAR, command, reset, ring and codec boundaries.

Before selected candidate PCI transactions, HDA reset/response boundaries,
USB scan entry, and xHCI initialization entry, diagnostic code publishes the
operation and uses the established desktop renderer outside snapshot locks
and interrupt context. It emits matching COM1 `INPUT3D` breadcrumbs. Completion
records the returned result/status; the next safe paint exposes it. No main
loop repaint is needed to show an entry frontier. The panel retains R3 boot,
snapshot and presentation reporting, sticky first-failure state, and now adds
the last entered/returned operation, BDF identity, config offset, and audio,
USB and xHCI status. A static screen is not itself reported as a timeout.

The bypass is safe for this comparison because the USB scan and xHCI driver do
not consume state created by `pci_audio::init()`. The
`GXOS_INPUT3D_SKIP_PCI_AUDIO=1` define is rejected unless the diagnostic define
is also present and AMD64 is selected. It skips only the call to
`pci_audio::init()` after shared physical-base setup, explicitly records and
prints `PCI AUDIO: DIAGNOSTICALLY SKIPPED`, and continues through the same USB
scan and xHCI calls. It is disabled by default; the normal diagnostic and
production path still calls `pci_audio::init()`.

Variant A is the normal instrumented startup. Variant B is built from the
same source commit and package inputs with only the diagnostic audio-skip
define added. The ISO manifest and embedded build identity record the active
flags and bypass state. Neither variant writes to removable media, and neither
is physical qualification. The packaging manifests record artifact hashes,
embedded file identities, source revision and compile flags; the final handoff
reports those values alongside the QEMU evidence and physical test steps.

## INPUT3D-R1: BAR/MMIO failure frontier

On the 2026-10-11 physical boot, the recorded result `0xe1020004` was the raw
BAR0 dword passed to the generic stage formatter, not an xHCI error code. Its
low attribute bits identify a 64-bit memory BAR, and its address bits decode
to `0x00000000e1020000` when BAR1 is zero. The former validator rejected both
BAR1 zero and BAR1 all-ones as unassigned, even though zero is a valid upper
dword for a 64-bit BAR below 4 GiB. The old overlay did not retain BAR1, so
this boot proves that the initial BAR-validation branch failed before any
capability access, but it cannot distinguish which of those two BAR1 values
was read. INPUT3D-R1 records both raw dwords and the exact validation substage
and reason for the next boot.

The second defect was independent of BAR decoding: xHCI initialization cast
the decoded physical BAR address directly to a C++ pointer. The UEFI loader
builds new four-level page tables from a bounded list of identity-mapped
ranges (kernel, boot data, framebuffer, and selected devices); it does not add
the xHCI BAR. Therefore physical and virtual addresses could not be assumed
identical. PCI scanning also had an earlier read-only capability probe that
dereferenced the BAR before xHCI validation.

INPUT3D-R1 now decodes all defined PCI memory BAR types, masks address and
attribute fields, validates the full xHCI register span for overflow, verifies
PCI memory-space decoding, maps the physical BAR into the kernel's AMD64 UC,
non-executable MMIO window, and checks the returned physical-to-virtual
translation and covered span before the first register read. The xHCI path
performs no raw BAR dereference. The overlay reports BAR0/BAR1, decoded base,
type/attributes, initial and current PCI memory-enable state, required span,
mapping result, validation substage, and reason. CAPLENGTH and HCIVERSION are
published only after the initial capability range maps and passes validation.
BAR1 zero is accepted as address data; invalid or unmapppable resources still
stop initialization with their reason intact. No new physical boot has been
performed, so this repair is not yet physical acceptance and makes no HID
input claim.

## Physical comparison procedure

Do not write either ISO to removable media automatically. Boot only with the
machine's normal removable-media procedure and only when the user is ready to
authorize that physical boot.

### Test 1 — ASUS VivoBook, normal R4

1. Boot `guideXOS-ModernInput-INPUT3D-R4.iso`.
2. Wait about 60 seconds and photograph the panel. Record the last entered
   operation, last returned operation, operation sequences, PCI identity,
   audio status, USB scan status, xHCI status and first failure.
3. If the frontier is unchanged, leave it for up to five minutes only if that
   adds useful evidence. Do not repeatedly power-cycle the machine.
4. Check the built-in keyboard and touchpad independently. If external wired
   USB devices are available, test them separately; the built-in touchpad may
   use I2C-HID.

### Test 2 — ASUS VivoBook, audio-bypass R4

Run this comparison only if Test 1 remains blocked in the PCI audio stage.

1. Boot `guideXOS-ModernInput-INPUT3D-R4-AudioBypass.iso`.
2. Verify the panel or COM1 explicitly reports
   `PCI AUDIO: DIAGNOSTICALLY SKIPPED`.
3. Observe whether USB-host discovery begins; photograph the frontier and any
   xHCI failure.

If the bypass reaches USB discovery while normal R4 does not, that strongly
implicates the skipped audio stage, but additional evidence is needed to name
the exact defective operation.

### Test 3 — SARAH_DT or LEON2_RDT

After the VivoBook comparison, boot the normal R4 ISO on one second machine
when authorized. LEON2_RDT is the HP ProDesk 600 G6 MT with known Intel Q470
xHCI controller `8086:06ED` and external wired keyboard and mouse. SARAH_DT is
the other comparison system from the earlier qualification plan.

For any machine, record whether PCI discovery, BAR/capability reads, ownership,
halt/reset, DMA, ring startup, controller running, port reset, Enable Slot,
Address Device and descriptor retrieval reached `PASS`, `FAIL`, `TIMEOUT`,
`BLOCKED`, `UNSUPPORTED`, or remained `NOT ATTEMPTED`/`UNKNOWN`. Include a
panel photo and input observations. QEMU results do not replace these physical
observations.

## INPUT3D-R6: AMD IOMMU discovery and xHCI routing

R6 adds a bounded, allocation-free IVRS parser and read-only IOMMU snapshot for
the AMD64 UEFI path. The layout follows the [AMD I/O Virtualization Technology
(IOMMU) Specification, 48882 Rev 3.09-PUB, October 2023](https://www.amd.com/content/dam/amd/en/documents/processor-tech-docs/specifications/48882_IOMMU.pdf)
and the ACPI table/header rules in [ACPI Specification 6.6](https://uefi.org/sites/default/files/resources/ACPI_Spec_6.6.pdf).
The loader checks the RSDP, RSDT/XSDT, table spans, and checksums while UEFI
memory services are still available. It copies exactly one IVRS table into
loader-owned pages before `ExitBootServices`; the kernel reads this copy and
does not follow the firmware RSDP pointer.

The R6 BootInfo handoff was version 3. R7 advances it to version 4 and retains
the IVRS copy physical base, byte length, and table count, plus flags for a
valid ACPI remap scan, any DMAR/IVRS table, a valid IVRS copy, and multiple
IVRS tables. The loader identity-maps the copy before handoff. Both the shared BootInfo validator and
the kernel's early validation check alignment, bounds, count/flag consistency,
scan validity, overflow, version, exact structure size, and checksum before the
kernel casts the physical base to a pointer. A malformed scan or a DMAR and
IVRS coexistence keeps the table state unknown/unparsed and blocks xHCI DMA.

### Parser bounds and supported records

The parser accepts IVRS tables up to 1 MiB, at most eight IVHD units, 96 device
rules per unit, and 64 IVMD ranges. ACPI checksum, table length, subtable
length, entry length, range ordering, and arithmetic overflow are checked
before any record is retained. It understands IVHD block types `0x10`, `0x11`,
and `0x40` (24-byte and 40-byte fixed headers), and IVMD types `0x20`, `0x21`,
and `0x22` (32-byte records). It retains IVMD range attributes for diagnostics;
it does not apply them to page tables or create DMA permissions.

Supported IVHD device records include PAD4, ALL, SELECT, START/END RANGE,
PAD8, ALIAS SELECT/RANGE, EXTENDED SELECT/RANGE, SPECIAL DEVICE, and the
variable-length ACPI HID entry. The alias UsedID field is read at byte offset
4 for alias entries; the special-device variety and UsedID are at offsets 4
and 5. ACPI HID records use UID format at offset 20, UID length at 21, and UID
bytes from 22 onward. Unrecognized structures or device entries are skipped
only when their encoded span is bounded; the topology is then marked
unsupported and no controller route is accepted. Truncated or inconsistent
records invalidate the table. Multiple IVRS tables, conflicting unit
coverage, conflicting aliases, and unmatched devices remain ambiguous or
unresolved; the parser never picks the first matching unit.

The controller requester ID is formed as `(bus << 8) | (device << 3) |
function`. R6 currently routes PCI segment 0 because the existing PCI config
reader has no segment argument. Nonzero-segment IOMMU units cannot be inspected
through that reader and remain unresolved/unsupported.

### Read-only IOMMU register qualification

Before mapping an IOMMU register window, R6 validates the unit's PCI identity,
class `08:06:00`, PCI capability-list presence, capability ID `0x0f`, IOMMU
capability type, capability revision, and enabled Base field against the IVHD
unit's MMIO address. It rejects unsupported PCI segments, misaligned or
overflowing bases, insufficient register spans, and inconsistent resources.
For a supported revision, it maps a 16 KiB span as uncached, supervisor-only,
non-executable device MMIO. It then performs volatile 64-bit reads of the
Control register at offset `0x0018` and Status register at `0x2020`. Only
Control bit 0 (`IommuEn`) is interpreted as enabled/disabled; if identity,
revision, mapping, or reads cannot be validated, translation state stays
unknown. The panel and serial log report the read status and state, not the raw
register values. The code does not write PCI configuration, IOMMU registers,
command buffers, event logs, or device-table entries; it does not enable,
disable, reset, or program an IOMMU.

The overlay adds IVRS presence/status, table and unit counts, per-xHCI segment,
requester ID, effective alias ID, resolved IOMMU identity/base, register
inspection state, translation observation, and the DMA block reason. Each
xHCI controller keeps independent route and inspection status. The selected
controller's first failure remains visible. A clear `IommuEn` bit is an
observation only and does not authorize direct DMA: R6 has no IOVA allocator,
domain setup, page-table ownership contract, invalidation path, or validated
device DMA mapping. The existing xHCI DMA prerequisite stays blocked unless
the preexisting direct-physical DMA contract is established with a valid ACPI
remap scan showing no remapping table. An absent/invalid/ambiguous/unsupported
table, unmatched route, unreadable IOMMU, or unestablished mapping remains
blocked with a specific reason.

### R6 physical observation — pending

Use `guideXOS-ModernInput-INPUT3D-R6-AudioBypass.iso` only when an authorized
physical boot is available. Capture the build identity, ACPI scan/IVRS state,
each xHCI requester and selected route, IOMMU identity and register-read state,
DMA block reason, and the first failure. Record each controller's state
separately. Do not change firmware settings or write the ISO to USB as part of
this software qualification. A panel or QEMU log demonstrates diagnostics;
only observed device behavior on the target machine can establish hardware
acceptance.

R6 does not implement HID input, alter firmware settings, reconfigure the
IOMMU, write USB media, or establish physical hardware acceptance. QEMU
qualification verifies the software path only. Physical acceptance still
requires the per-system procedure above and observed keyboard/mouse behavior.
R7 should define and validate the complete IOVA/domain mapping contract before
any remapped xHCI controller can be permitted to DMA.

## INPUT3D-R7: Intel scratchpads and VT-d diagnostics

R7 adds the Intel path alongside the existing AMD IVRS implementation. It
keeps the AMD parser and read-only inspection source unchanged. The loader
copies a single checksummed DMAR table into loader-owned identity-mapped pages
and supplies its base, length, and count through BootInfo v4. Multiple tables,
malformed handoff fields, or an unsupported table revision never provide a
route.

### Scratchpad interpretation and bounded storage

The xHCI decoder reads HCSPARAMS2 bits 25:21 as the high field and bits 31:27
as the low field, then calculates `(high << 5) | low`. The architectural field
can represent 0 through 1023. R6's software pool was capped at 16 buffers; that
cap was a static software limit, not an xHCI hardware limit. The R7 pool holds
34 scratchpad pages, matching the count in the earlier physical log. That log
did not include the raw HCSPARAMS2 dword, so R7 records the raw value and both
fields on the next boot instead of inventing one from the count.

Each page is selected from the controller's PAGESIZE bitmap, up to 64 KiB. A
34-page pool plus one maximum-page alignment margin reserves about 2.19 MiB of
static kernel storage. The xHCI driver validates the full backing span against
the loaded kernel image, translates it through the loader-provided physical
base, checks alignment, contiguity and AC64 addressability, clears the pages,
and validates the entire Scratchpad Buffer Array before setting DCBAA[0]. A
failed check clears the array and leaves DCBAA[0] zero. The driver still has a
single-controller DMA workspace; it does not share active mutable rings across
simultaneous xHCI instances. Counts above 34 remain blocked until a verified
DMA page allocator and per-controller lifetime model exist.

The field definitions and allocation procedure follow the [Intel xHCI
specification, sections 4.20, 5.3.4, 5.4.3 and 6.6](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf).

### DMAR parser and routing

The bounded parser supports DRHD, RMRR, ATSR, RHSA, and PCI device scopes for
endpoints and bridges. It also validates the known I/O APIC, HPET, and ACPI
namespace scope encodings. It checks ACPI checksum, table and substructure
lengths, ordering, reserved fields, register-range arithmetic, PCI path bounds,
RMRR page boundaries, duplicate DRHD/RMRR/RHSA identities, and RHSA-to-DRHD
association. Unknown DMAR structures, unsupported scope records, and
unsupported topologies remain visible as unsupported and prevent a route from
being accepted.

For segment 0, the kernel reconstructs the target xHCI bridge path from bounded
PCI configuration reads. Each parent must be a unique PCI-to-PCI bridge whose
primary/secondary bus numbers match the discovered chain. Explicit endpoint
and bridge scopes are matched against that path; a segment-matching
INCLUDE_PCI_ALL unit is only a fallback and must follow other DRHDs for that
segment. Overlapping explicit coverage is ambiguous. The current PCI config
reader cannot address nonzero segments, so those routes remain unsupported.

DMAR definitions and routing follow the [Intel VT-d Architecture
Specification, Rev. 4.0, sections 8.1–8.6](https://cdrdv2-public.intel.com/671081/vt-directed-io-spec.pdf).

### Read-only VT-d state and DMA eligibility

Before MMIO mapping, R7 validates the DMAR-declared register-set size, required
register span, alignment, and address overflow. It uses the existing UC,
kernel-only, non-executable MMIO mapper. It reads VER first and stops if the
major version is unsupported. For a supported unit it reads CAP, ECAP, GCMD,
GSTS, RTADDR and FSTS through volatile accesses. It does not write or clear
any VT-d register. Translation enable is reported from GSTS.TES; RTADDR
reserved bits, table mode, and whether a nonzero root address is configured
are classified separately. CAP.MGAW and CAP.SAGAW are shown as observed
capabilities, not proof of a per-device mapping.

An Intel xHCI routed to a DMAR unit remains blocked even when registers are
readable, translation is enabled, the root address is configured, and its
scratchpad pages are physically valid. R7 does not set up an IOVA domain,
program a translation root, satisfy RMRR mappings, or establish device-visible
addresses. It therefore reports `DEVICE_DMA_MAPPING_NOT_ESTABLISHED` (or the
more specific routing/register/RMRR blocker) and never authorizes the remapped
Intel controller to DMA. A disabled translation observation is not permission
to bypass VT-d. The preexisting valid-scan/no-remapping direct-DMA contract is
unchanged; AMD systems with IVRS continue on their IVRS safety path. If an AMD
platform lacks IVRS but advertises DMAR, the DMAR path remains fail-closed.

When a DMAR table is present, read-only route diagnostics also inspect xHCI
devices with non-Intel PCI vendor IDs. This lets virtual and mixed-vendor
systems report DMAR coverage without changing AMD DMA eligibility, which still
uses the IVRS path.

The overlay now shows platform, raw HCSPARAMS2 and decoded fields, required and
supported scratchpad capacity, allocation status, IVRS/DMAR summaries,
per-controller VT-d route, register/translation/root-table state, DMA reason,
and the existing first-failure and controller stages. Short layouts use a
bounded concise view and the displayed snapshot generation reflects the actual
last-presented sequence.

### R7 qualification and physical observations

Hosted tests cover HCSPARAMS2 decoding, the 34-page backing boundary, page
selection, failure clearing, DMAR bounds and checksums, scopes and bridge
routing, INCLUDE_PCI_ALL precedence, RMRR/ATSR/RHSA validation, unsupported
structures, VT-d resource/register classification, multi-controller diagnostic
publication, and DMA refusal without a mapping. These tests use synthetic
firmware and register data; they do not establish SARAH_DT or LEON2_RDT's raw
HCSPARAMS2, DMAR topology, VT-d state, or xHCI Running state.

The R6 physical log reports 34 scratchpads on SARAH_DT (`00:14.0 8086:06ED`)
but does not contain a raw HCSPARAMS2 sample. Capture the R7 serial log and
panel on SARAH_DT to establish the exact dword, hi/lo fields, DMAR table count,
DRHD units, route, read-only register state, and first remaining DMA blocker.
Do not retry controller halt/reset while DMA eligibility remains blocked. After
SARAH_DT evidence is recorded, repeat the same comparison on LEON2_RDT; do not
assume its firmware tables match because the chassis model is the same.

R7 did not implement USB HID delivery, reconfigure VT-d, alter BIOS settings,
disable audio in production, or claim physical acceptance. R8 adds conditional
direct-physical qualification; it does not enable Intel IOVA domains. See the
R8 section below for the remaining physical and mapping limits.

## INPUT3D-R8: conditional Intel direct-physical DMA

R8 replaces the R7 refusal for Intel hardware whose validated DMAR route
reports translation disabled. The former first blocker was
`VTD_TRANSLATION_DISABLED_MAPPING_UNAVAILABLE`. That reason did not establish
that direct DMA was safe; it identified that R7 had no device-visible address
contract. R8 adds a narrow admission contract and continues to block whenever
one of its independent proofs is missing.

### Specification basis

- The reviewed Intel VT-d source is the **Intel Virtualization Technology for
  Directed I/O Architecture Specification, Revision 4.1, Order Number
  D51397-016**. Sections 8.1–8.3 describe remapping-unit scope and PCI topology;
  section 8.4 defines RMRR reporting and requires its memory-map range to be
  reported reserved or as EFI runtime; sections 11.4.4.1 and 11.4.4.2 define
  GCMD and GSTS. GCMD.TE is write-only and a read is undefined; GSTS.TES is the
  read-only translation status. R8 therefore bases the observed state only on
  GSTS.TES and no longer reads GCMD. [Intel VT-d Architecture Specification,
  Rev. 4.1](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf)
- The reviewed xHCI source is the **Intel xHCI Requirements Specification,
  Revision 1.2, May 2019**. Relevant sections include 4.2 (initialization),
  4.20 (scratchpads), 4.21.2 (PCI Bus Master Enable), 4.22.1 (pre-OS handoff),
  5.3.4 (HCSPARAMS2), 5.4.3 (PAGESIZE), 5.4.5–5.4.6 (CRCR/DCBAAP), 5.5.2.3
  (event-ring registers), 6.1 (DCBAA), 6.3 (TRB rings), 6.5 (ERST), and 6.6
  (Scratchpad Buffer Array). [Intel xHCI Requirements Specification,
  Rev. 1.2](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf)
- The reviewed firmware contract is **UEFI Specification 2.10 Errata A**,
  sections 7.2.1 (page allocation), 7.2.3 (`GetMemoryMap` and descriptor
  stride), and 7.4.6 (`ExitBootServices`). The loader passes the descriptor
  stride and map into BootInfo, and the kernel validates the stride rather
  than assuming a fixed descriptor size. [UEFI 2.10 Errata A, Boot Services](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html)

### Admission contract

`DMA_VERIFIED_DIRECT_PHYSICAL` is published only after all of these conditions
pass:

1. DMAR parsed and checksummed as valid; the selected xHCI has an unambiguous
   segment-0 DRHD route. Unsupported scopes/topology, uncovered or ambiguous
   routes, and nonzero PCI segments fail closed.
2. The saved requester identity matches fresh PCI vendor, device, class and
   programming-interface reads. The bounded bridge path is reconstructed
   again and must match the path used for DMAR scope resolution.
3. The routed VT-d register set is valid, readable, and reports supported
   capabilities. Translation is disabled only when GSTS.TES is readable and
   clear. GSTS.TES set blocks direct DMA; unreadable or invalid register state
   remains unknown/blocked. The root-table register must not have invalid or
   unknown encoding. No VT-d register is written, and existing firmware
   mappings are never replaced.
4. Every static xHCI DMA workspace address is derived from the kernel's
   validated physical load base, lies inside the loaded kernel image, satisfies
   the xHCI alignment and AC64 checks, and has complete UEFI `EfiLoaderData`
   coverage. The workspace includes command/event rings, ERST, DCBAA, input and
   device contexts, EP0 ring, control buffer, scratchpad storage and array.
   These objects remain static for the kernel lifetime and are reserved to the
   one selected controller.
5. Every RMRR has a valid 4 KiB-aligned range and scope. Its memory-map
   coverage must be `EfiReservedMemoryType`, `EfiRuntimeServicesCode`, or
   `EfiRuntimeServicesData` with `EFI_MEMORY_RUNTIME` set for runtime types.
   Gaps, ambiguous descriptors, other memory types, and any overlap with the
   xHCI workspace block admission. Each entry logs segment, base, limit,
   whether its scope covers the selected xHCI, ownership result, and
   workspace-overlap result. Unrelated RMRRs are still validated and retained;
   none are rewritten or reused.
6. PCI bus mastering is observed disabled before enabling PCI memory decoding
   and before DMA qualification. If it is already enabled, R8 blocks rather
   than trying to clear it while firmware ownership or controller activity is
   unknown. After qualification, ownership
   handoff, halt, reset, CNR clear, and ring configuration, R8 enables BME with
   a 16-bit PCI command write and verifies readback before setting Run/Stop.
7. If Running times out, the timeout snapshot remains the sticky first
   failure. R8 makes one bounded attempt to clear Run/Stop and observe
   HCHalted; only after halt is confirmed does it clear and verify PCI BME.
   If halt cannot be confirmed, BME remains enabled because the controller may
   still be issuing DMA. R8 does not retry reset or restart the controller.

This mode means the xHCI is given vetted **system physical** addresses while
VT-d translation is disabled. It does not provide IOMMU isolation from a
misbehaving or compromised controller. The contract relies on the statically
owned xHCI structures, validated address widths, the supported x86 PCIe DMA
coherency model, and the controller's descriptor-following behavior. It is not
a general DMA allocator or a claim that arbitrary physical memory is safe to
expose. Intel devices with enabled translation still require a future explicit
DMA domain/IOVA implementation.

### RMRR evidence and platform limit

The accepted SARAH_DT R7 transcript reports **three RMRR regions**, but it
does not contain their segment, base, limit, or device-scope entries. R8 does
not infer those values or claim which entries apply to `00:14.0`. The next
physical boot will log each raw region and its current applicability and
ownership result. Until that boot, SARAH_DT's exact RMRR ownership and direct
DMA eligibility remain unobserved. An RMRR that overlaps the workspace, lacks
reserved/runtime map ownership, or has unsupported scope blocks DMA.

For future VT-d enablement, each selected-device RMRR must remain reserved and
be identity-mapped into that device's remapping domain as required by the
platform contract; its pages cannot be allocated to controller rings or other
kernel data. R8 does not enable translation, build a domain, or perform
invalidation.

### Controller state and diagnostics

The one-shot controller state machine remains DMA approval → ownership
resolution → halt → reset → CNR clear → ring setup → BME enable → Run/Stop.
Each wait remains bounded. No second controller can reuse the active static
workspace, and a failed initialization is not blindly retried. After Running,
the existing code samples and reports each root port without clearing
write-one-to-clear status bits. Running, root-port connection, USB descriptor
completion, and HID delivery remain separate outcomes.

The overlay now reports physical-backing and reserved-memory validation
independently, in addition to VT-d route, RMRR relevant/unrelated counts,
GSTS.TES, DMA decision reason, controller identity, first failure, and stage
results. `NOT ATTEMPTED` remains distinct from a successful result.

### R8 verification and physical procedure

Hosted tests cover GSTS-only translation classification; enabled, disabled,
unreadable and unsupported states; exact requester and route decisions;
physical range alignment, overflow, missing/partial backing, ownership type,
and addressability; relevant/unrelated and overlapping RMRRs; BME state; and
exclusive workspace ownership. They use synthetic maps and register values,
not SARAH_DT measurements.

For a single controlled SARAH_DT boot, record the source/build identity,
selected xHCI BDF and vendor/device, raw HCSPARAMS2 and scratchpad fields, DMAR
status and DRHD route, every logged RMRR entry, GSTS.TES and root-table state,
physical-backing and reserved-memory results, final DMA decision, and exact
first failure. Only if DMA is verified should the log proceed through ownership,
halt/reset/CNR, Running, and root-port status. Do not change BIOS settings or
disable VT-d. A blocked result is valid evidence; a Running result does not
prove keyboard/mouse HID delivery without observed HID events. No physical
boot was performed during source qualification, so SARAH_DT controller Running
remains unverified.

## INPUT3D-R9: xHCI transport correctness recovery

R9 reviewed the requested ownership, initialization, timing, DMA, register,
ring, and EP0 findings against the repository and the Intel specifications.
The investigated baseline was commit `26f54d40` on branch `MODERN_INPUT`; the
working tree was clean before this phase. Hosted baseline results were xHCI
269 assertions, USB controller pass, Modern Input diagnostics 140 assertions,
and Intel DMAR 74 assertions. The independent literal USBLEGSUP regression
checks produced five expected failures when replayed against the baseline
implementation, then passed after correction.

### Finding-by-finding assessment

| Area | Assessment and correction |
|---|---|
| USBLEGSUP semaphore positions | Confirmed defect. BIOS-owned is bit 16 and OS-owned is bit 24. Constants and ownership-state detection now use those positions; both asserted is a conflict, neither is unowned, and an absent capability is distinct from an unresolved/unknown state. |
| Extended capabilities | Confirmed incomplete bounds handling. Traversal now uses the DWORD-relative `Next` offset, a mapped-span limit, a 64-DWORD visit bound, payload checks, and duplicate USBLEGSUP detection. Malformed chains fail closed. |
| SMI and USBLEGCTLSTS semantics | Confirmed write-mask risk. Handoff clears only the SMI enables, writes read-back RsvdP values as required, and writes zero to RW1C and reserved-zero positions. It verifies that the SMI enables cleared and records before/after values on failure. |
| Ownership acquisition and timeout | Confirmed. Success is recorded only after OS semaphore readback with BIOS ownership released. A bounded timeout logs raw semaphore/control values and does not force firmware takeover. |
| BME-on-entry admission | Confirmed deadlock in the former gate. BME already enabled is recorded but does not block ownership or halt. After ownership is established, the driver requests Run/Stop clear and observes HCHalted; only then does it clear and verify BME. If halt or BME readback fails, initialization stops without reset or new DMA authorization. |
| DMA admission | Tightened state-machine checks. Reset completion, recorded workspace qualification, recorded protection qualification, ownership resolution, observed halt, and BME-off readback are all required before authorization. BME is re-enabled only after ring setup and authorization, with readback required before Run/Stop. |
| VT-d protected memory | Missing direct-DMA check. The selected VT-d unit is reread immediately before authorization. PMEN, PLMR, and PHMR are classified read-only; unknown or invalid PMEN/register state and any conservative PMR overlap block direct physical DMA. VT-d translation, protected memory, and firmware settings are never disabled or changed. |
| Timing | Confirmed CPU-speed-dependent polling. Firmware handoff, halt, reset, CNR, port debounce/recovery, control-transfer waits, and required delays now use the configured PIT tick source and bounded deadlines. The 16 ms xHCI halt limit is conservatively guarded by three 100 Hz PIT ticks (20–30 ms depending on the phase of the periodic counter), avoiding a false early timeout. Other waits also include at most one tick of phase margin. Initialization blocks if the PIT rate is unavailable. No calibrated TSC facility was present in the kernel source. |
| MMIO and DMA publication | Confirmed ordering gaps. Split 64-bit register writes use upper DWORD then lower DWORD with fences; DMA structures are initialized and published with the appropriate barriers. ERSTSZ and ERDP precede ERSTBA, which is written last to enable the event ring. Controller-visible command/event/EP0 rings and the control buffer are checked against 64 KiB crossings. Existing AC64 and address-range checks were present and remain enforced. |
| EP0 and rings | Confirmed cycle/correlation/accounting defects. The EP0 producer and cycle persist across requests; dequeue pointers carry DCS; Link TRBs carry the pre-toggle cycle; outstanding capacity and completion pointers are checked; timed-out rings are poisoned against reuse. Setup/Data/Status TRB lengths, direction, and chain bits are corrected. Input/output contexts now contain 33/32 entries and use the advertised 32-byte or 64-byte context size. EP0 MPS is validated and changed through Evaluate Context when enumeration requires it. |
| Preserved foundations | PCI discovery, BAR validation/mapping, scratchpad decoding, DMAR/IVRS parsing, RMRR checks, direct-physical range/address checks, and existing diagnostics were retained. The full diagnostics overlay was not expanded for presentation features. |

The semaphore, transfer-ring, context-layout, and event-correlation checks are
independently derived hosted regressions. They do not share the production
constants for the literal semaphore positions. The tests exercise synthetic
registers, memory maps, and transfer events; those results are not hardware
acceptance.

### Ownership, DMA, and protection safety

The takeover order is: resolve firmware ownership; request and verify halt;
clear and verify PCI BME; reset the halted controller and wait for reset/CNR;
qualify the DMA workspace, physical ranges, VT-d state, RMRRs, and protection;
initialize and publish rings; enable and verify BME; then request Run/Stop.
Clearing BME after positively observing HCHalted prevents new PCI bus-master
transactions after the controller has stopped its pending work. It is a
quiescence step, not permission to submit new DMA. If HCHalted is not observed
within the bounded wait, BME is left as found and initialization fails closed.

For active PMRs, Intel's alignment `N` is implementation-specific and cannot
be discovered by writes in this read-only phase. R9 therefore treats an active
low PMR as the superset from PLMB through 4 GiB minus one, and an active high
PMR as the superset from PHMB through the maximum 52-bit host address. This can
block a safe workspace that is actually outside the exact protected range, but
will not authorize a workspace that may overlap it. Determining the exact range
would require platform-specific evidence or changing protection state, neither
of which is in scope.

R9 supersedes the R8 BME contract paragraph that required BME to be disabled
before firmware ownership and halt. R9 intentionally permits BME-on-entry for
those quiescence steps, then requires it disabled before reset and DMA
qualification.

### Verification and limits

| Check | Result |
|---|---|
| `scripts/run-xhci-test.ps1` | Pass, 307 assertions |
| `scripts/run-usb-controller-test.ps1` | Pass |
| `scripts/run-modern-input-diagnostics-test.ps1` | Pass, 140 assertions |
| `scripts/run-intel-dmar-test.ps1` | Pass, 84 assertions |
| `C:\\mingw64\\bin\\mingw32-make.exe -C kernel ARCH=amd64 -j4` | Pass; freestanding AMD64 kernel linked and converted to ELF |
| `git diff --check` | Pass; Git reports line-ending normalization notices for edited files |

The kernel build still prints existing warnings, including bounded comparisons
on 8-bit xHCI fields, a strict-aliasing warning, and unused helpers. No QEMU,
physical hardware, or QAC process was run or changed. No default guest launch
configuration was changed.

Known limits remain: no guest or physical acceptance has been performed; a
timed-out EP0 ring is quarantined rather than recovered for more requests; hub,
HID, and multi-device support remain out of scope; active PMR bounds are
conservative. R9 therefore does not claim Modern Input is operational. The
offline source, hosted-regression, and freestanding-build gates are accepted
for the next dedicated guest validation phase.

### INPUT3D-R10 recommendations

Prepare a separate QAC-managed guest configuration with QEMU's xHCI controller
and a USB keyboard and USB mouse on separate emulated root ports. Keep the
existing default PS/2 guest configuration unchanged. Capture evidence for
controller initialization and Running state, several consecutive successful
EP0 requests, authentic device/configuration/interface/endpoint descriptor
bytes, and survival of bounded failures without unsafe DMA or a corrupt ring.
Do not fold R10 guest validation into default launch behavior.

### Specification references

- Intel, [xHCI Specification](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf): USBLEGSUP semaphore bits and USBLEGCTLSTS access semantics; the 16 ms halt bound; event-ring initialization ordering; TRB cycle and Link TRB behavior; and ring/buffer constraints.
- Intel, [VT-d Architecture Specification, Revision 5.0](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf): PMEN EPM/PRS state, PLMR/PHMR capability and register definitions, disabled-region encoding, and implementation-specific region alignment.

## INPUT3D-R11: USB HID keyboard report acceptance

**Outcome A — `XHCI_GUEST_HID_REPORT_ACCEPTED`.** R11 demonstrated QAC-managed
USB boot-keyboard configuration, a real xHCI interrupt-IN completion, and
matching key-press and key-release bytes in guest DMA memory on two independent
boots. The result proves keyboard-report reception in QEMU. It does not prove
desktop keyboard delivery or physical hardware support.

### Scope and source corrections

The accepted R10 baseline was source commit
`1a9245468cace57e6b682a232c5abb02cd5249ed`; R10's accepted ISO remains
`dist/guideXOS-ModernInput-INPUT3D-R10-QAC.iso`, SHA-256
`9dd534ea77be46141c85684e24eef1c24d628e2770ccf838afc25275b3a09e32`.
The R11 kernel source revision used for the final image is
`b1b0798211127d0dfdd193e85c44703f91a97dc6` on `MODERN_INPUT`.

R11 corrected these transport defects:

- Slot Context USB Device Address is read from DWORD 3 bits 7:0; Root Hub
  Port Number is treated as an 8-bit field. The earlier DWORD 4 read stalled
  enumeration after the device descriptor.
- HID report startup no longer depends on the undefined
  `KERNEL_HAS_USB_HID` build macro.
- `input_manager::poll()` drains xHCI events on USB-enabled builds using the
  actual `kernel::usb::xhci` namespace. This is required to consume asynchronous
  Transfer Events. It does not enqueue desktop keyboard events.
- QAC runner compatibility now checks QMP's advertised command list before
  using `query-usb` (absent on the tested QEMU 11 build), waits for QAC cleanup,
  and matches the full zero-padded diagnostic buffer while separately checking
  `bytes=8` for the transferred report length.

The xHCI hosted suite covers the corrected slot-context fields. No changes were
made to PacMan, DMA/IOMMU safety gates, general mouse support, phase markers, or
desktop keyboard routing.

### QAC qualification

QAC 2.0.0 was online and idle before the final matrix. The QEMU build identified
itself as `v11.0.0-12122-ga4bb4b10c9`. All four accepted runs used the exact same
ISO SHA-256 `7e6916de372f8f843d55338f957cf4a3d596ced961aada578b33a97fc31ac161`.

| Run | Scenario | QAC reservation | Result |
|---|---|---|---|
| `R11-FinalA-NoUsb-20261205` | `pc,usb=off` | `44dc1aea2f0c47b2857acc1856fb88f1` | Boot ready; no xHCI controller or HID reports |
| `R11-FinalB-EmptyXhci-20261205` | `pc,usb=off` + `qemu-xhci,id=xhci` | `d8406fbede8440ee9c432375c8ec3dda` | Boot ready; xHCI running; no connected device or phantom HID |
| `R11-FinalE-Keyboard-A-20261205` | xHCI + `usb-kbd,bus=xhci.0,id=hostkbd` | `df5a029ccfa849a9b47e3f90eb560e94` | A press and release reports observed in DMA |
| `R11-FinalF-Keyboard-B-20261205` | xHCI + `usb-kbd,bus=xhci.0,id=hostkbd` | `19464f0fede7417f8c93e4ed591c4213` | B press and release reports observed in DMA |

Each accepted run had healthy preflight and postflight censuses, QAC and QEMU
exit code 0, and `qacOwnerStillRunning=false`. The final coordinator census was
online with zero reservations, managed sessions, queued sessions, or QEMU
processes.

Two diagnostic attempts were retained but excluded from the acceptance matrix.
`R11-FinalC-Keyboard-A-20261205` recorded both reports, but the original runner
pattern rejected the logger's 64-byte zero-padded buffer; the runner now checks
the first eight bytes and the explicit `bytes=8` transfer length. An experiment
with `i8042=off` in `R11-FinalD-Keyboard-A-USBOnly-20261205` timed out in the
existing PS/2 mouse initialization before the keyboard-report start marker; QAC
cleaned that reservation with exit code 0. The accepted runs use the normal
machine configuration and the xHCI-attached USB keyboard. The `input-send-event`
QMP schema was inspected; its optional `device` argument is a display target,
not a USB keyboard selector. The event's matching usage in the actual xHCI DMA
report is the routing evidence. No claim is made that QMP delivered the event
exclusively to one emulated input device.

### Descriptor and transfer evidence

The guest again received Device Descriptor bytes
`12 01 00 02 00 00 00 40 27 06 01 00 00 00 01 04 0b 01`
(VID `0627`, PID `0001`, one configuration, EP0 maximum packet 64).

The real Configuration Descriptor set was 34 bytes:

```text
09 02 22 00 01 01 08 A0 32
09 04 00 00 01 03 01 01 00
09 21 11 01 00 01 22 3F 00
07 05 81 03 08 00 07
```

It describes one interface (number 0, alternate 0) with one HID boot-keyboard
endpoint; class/subclass/protocol are `03/01/01`. The HID descriptor is version
1.11 with a 63-byte Report Descriptor. The endpoint is interrupt-IN `0x81`,
maximum packet 8, interval 7. The report descriptor was retrieved from the
guest and is:

```text
05 01 09 06 A1 01 75 01 95 08 05 07 19 E0 29 E7 15 00 25 01
81 02 95 01 75 08 81 01 95 05 75 01 05 08 19 01 29 05 91 02
95 01 75 03 91 01 95 06 75 08 15 00 25 FF 05 07 19 00 29 FF
81 00 C0
```

Configure Endpoint completed with `CC_SUCCESS`: slot 1, endpoint ID 3,
interval field 6, Max ESIT Payload 8, Average TRB Length 8, three context
entries. SET_CONFIGURATION value 1, SET_PROTOCOL boot mode, and SET_IDLE all
completed successfully. The event ring consumed Transfer Events and requeued
the interrupt-IN Normal TRB. The report ring has seven usable TRBs, cycle 1;
the logged report DMA address was `0x000000003BB46340` and the first transfer
TRB address was `0x000000003BB46380`.

The report logger prints a fixed 64-byte backing buffer, while `bytes=8`
identifies the bytes transferred. The accepted eight-byte reports were:

| Run | Press report bytes | Release report bytes |
|---|---|---|
| A | `00 00 04 00 00 00 00 00` | `00 00 00 00 00 00 00 00` |
| B | `00 00 05 00 00 00 00 00` | `00 00 00 00 00 00 00 00` |

Both keyboard runs logged `cc=Success`, slot 1, endpoint 3, `bytes=8`, and
independent report counters for press and release. QMP sent explicit qcode
key-down and key-up events for `a` and `b`; each command returned successfully,
and each DMA payload matched the injected usage before its separately observed
all-zero release. The complete logs, QMP schema evidence, QAC censuses, and run
manifests are preserved under `out/input3d-r11/runs/`.

### Build and regressions

The final AMD64 freestanding kernel was built directly with
`GXOS_INPUT3D_DIAGNOSTICS=1` and `GXOS_INPUT3D_SKIP_PCI_AUDIO=1`; it linked and
was converted to ELF. The canonical release ISO script packaged and structurally
verified a UEFI bootable, no-emulation ISO with a FAT32 EFI image.

| Artifact | Size | SHA-256 |
|---|---:|---|
| R11 ISO | 91,293,696 bytes | `7e6916de372f8f843d55338f957cf4a3d596ced961aada578b33a97fc31ac161` |
| Embedded kernel | 2,883,696 bytes | `842c647b4b390dda136dc3e824492a88549f9fb0c53a8efb25e0175f81c5a93d` |
| UEFI bootloader | 61,952 bytes | `192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2` |
| Ramdisk | 67,108,864 bytes | `9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9` |

| Hosted regression | Result |
|---|---|
| xHCI | Pass, 321 assertions |
| USB controller foundation | Pass |
| USB HID transport | Pass, 25 checks |
| Modern Input diagnostics | Pass, 150 assertions |
| Intel DMAR/VT-d | Pass, 84 assertions |

No standalone AMD IVRS hosted test runner is present in this checkout; no AMD
IVRS code changed. The top-level build remained blocked by unrelated PacMan
audio-link symbols, so the verified direct kernel build and canonical ISO
packaging path were used. PacMan was not modified.

The ISO manifest records source commit `b1b0798211127d0dfdd193e85c44703f91a97dc6`,
branch `MODERN_INPUT`, diagnostic flags, input-file hashes, and successful ISO
verification (`bootable=true`, UEFI platform ID `0xEF`, FAT32). The packaging
worktree was dirty because generated R11 ESP/ramdisk outputs and preserved
recovery evidence were present; those files were not folded into the source
qualification commits. The R10 ISO and its hash remain unchanged.

### Limits and next phase

No physical hardware was tested. Desktop keyboard event delivery was not added;
the R11 poll change only drains xHCI events. No USB mouse support was added, no
DMA/IOMMU safety bypass was used, and `.phase-modern-input` remains at
`last_completed=INPUT2`, `next_expected=INPUT3`.

R12 should connect qualified USB keyboard reports to the existing generic HID
decoder and input-manager path, with modifier, rollover, and focus-delivery
tests. Keep desktop delivery and physical qualification as explicit milestones;
do not begin either automatically. A controlled SARAH_DT test should be planned
separately after its DMA/IOMMU prerequisites are reviewed. QEMU acceptance does
not establish that physical test's safety or compatibility.

### R11 specification references

- USB-IF, [USB 2.0 Specification](https://www.usb.org/document-library/usb-20-specification): standard configuration, interface, endpoint, and control-transfer formats.
- USB-IF, [HID Class Specification 1.11](https://www.usb.org/sites/default/files/hid1_11.pdf): boot keyboard protocol and report-descriptor interpretation.
- Intel, [xHCI Specification, Table 6-4](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf#page=447): Slot Context field offsets, including USB Device Address at DWORD 3 bits 7:0.
- QEMU, [QMP Reference: `input-send-event`](https://www.qemu.org/docs/master/interop/qemu-qmp-ref.html#command-input-send-event): accepted key event format and optional display-device/head arguments.

## INPUT3D-R12: USB HID keyboard desktop integration

R12 connects the existing asynchronous xHCI boot-keyboard transport to the
keyboard state manager and native desktop application callbacks. The USB HID
driver does not call a window or application directly. The path is:

```text
xHCI Transfer Event and DMA report
  -> boot-keyboard validation and per-device report state
  -> input-manager source arbitration and bounded event queue
  -> desktop event consumer
  -> existing handle_key / KernelCompositor callbacks
  -> focused KernelApp
```

### Existing input architecture and integration boundary

- PS/2 IRQ input continues through its legacy key queue and
  `desktop::handle_key`, including when USB is present. Source-specific
  counters and delivery traces distinguish it from USB. The manager's
  preferred-source snapshot does not suppress a non-selected provider's
  desktop events; this keeps a connected PS/2 keyboard usable alongside USB.
- `input_manager` now owns USB per-device report state, the active keyboard
  source, modifier state, transition queue, overflow policy, and consume
  counters. Source identity remains internal (`USB_HID`, `PS2`, `VirtIO`, and
  `Platform`); no application ABI structure changed.
- The current VirtIO input implementation exposes mouse polling but no keyboard
  provider in this build. Its existing source-selection behavior is retained;
  this change does not add a VirtIO keyboard driver.
- The desktop drains at most 16 common-queue events per pass. It dispatches
  printable text through the existing `handle_key` and `onKeyChar` path and
  control/special keys through `onKeyDown`. A bounded source/device/usage owner
  table routes key-up to the window that received key-down, including after a
  focus change, and uses the existing `onKeyUp` callback.
- The diagnostic build launches the existing Notepad via `AppManager` after
  input initialization and logs its focused window ID. This is a regular
  desktop application target, not a USB-specific consumer.

### HID state, mapping, and safety

- Each validated eight-byte boot report is compared with the prior state for
  that USB address/interface. Key order changes and duplicate usages do not
  create false transitions; identical reports are deduplicated. Modifier
  transitions precede new keys, and releases precede modifier releases.
- Physical HID usage remains in the internal event for provenance. Logical
  key identity uses the existing desktop key representation; text is a
  separate field so Shift changes text without changing the physical usage.
  This build supplies a minimal US-QWERTY text map. Runtime keyboard-layout
  selection is not implemented by R12.
- Rollover, POST-failure, error-undefined, and out-of-range usages are ignored
  without changing the prior valid report state. Three consecutive invalid
  reports fail the transport and release held keys through the input manager.
  A manager queue-full result retains the prior state and defers one xHCI
  rearm until a later bounded event poll, allowing the desktop to make room
  without blocking Event Ring consumption.
- Device state is fixed-capacity (eight keyboards) and queue capacity is 64
  events. Report publication is atomic; there is no heap allocation in the
  polling path. The queue producer and desktop consumer run serially on the
  kernel main loop. DMA translation and IOMMU authorization are unchanged.
- The Modern Input diagnostics panel retains its R11 xHCI information and adds
  USB/PS2/VirtIO counts, active source, queue publication/consumption, desktop
  delivery, focus ID, and last USB usage/logical key/transition.

Hosted regression suites and QAC guest evidence for this revision are recorded
in the R12 qualification section below.

### Final R12 qualification

**Outcome A — `XHCI_GUEST_DESKTOP_KEYBOARD_ACCEPTED`.** The qualified source is
`4f2f2c683e828b4964d6179aa9beeaf2a9fc2d55`. The final keyboard acceptance was
run twice using the same final ISO and independent QAC reservations. Both boots
show USB-derived down/up transitions entering the existing input manager,
reaching the focused Notepad window, and producing visible text. The QMP
keyboard selector is not treated as proof of the USB source: the successful
xHCI Transfer Events, eight-byte DMA reports, and source-tagged queue and
desktop traces establish that attribution. The corresponding PS/2 counters
remain zero during both USB keyboard boots.

#### QAC guest matrix

Every row below used QAC 2.0.0 `acceptance` mode and the final ISO SHA-256
`2b08983809d7dde0fa3a1183a0331b2d0589788dcac3241e0406f273485c6703`. QAC
launched QEMU as its direct child, the child exited with code 0, and the
reservation was released.

| Check | Run ID / reservation | Observed result |
|---|---|---|
| A — No USB | `R12-A-NoUsb-Final-20261206` / `6d489c9fe9f84d9789e707de348ee726` | Ordinary boot; no xHCI or USB events; PS/2 input reached the desktop. |
| B — Empty xHCI | `R12-B-EmptyXhci-Final-20261206` / `06c3fecea7e243399fd714a5161ff82b` | xHCI initialized with no HID device; zero reports and USB events; PS/2 remained usable. |
| C — USB keyboard boot 1 | `R12-C-USB-Desktop-A-Final-20261206` / `20efa30047794272877f36d0b9206c9e` | USB A/B down/up, repeat de-duplication, Shift+A and release, queue consumption, focused-window delivery, and visible Notepad text passed. |
| D — USB keyboard boot 2 | `R12-D2-USB-Desktop-B-Final-20261206` / `74633323bb3d4257ab0b5c498f1b3a12` | Independent repeat of the same keyboard scenario on the same ISO; all checks passed. |

Final artifact path: `dist/guideXOS-ModernInput-INPUT3D-R12-QAC.iso`.
After the last guest, the coordinator census reported zero QEMU processes (zero
foreign), managed sessions, reservations, queued reservations, and blocked
reservations.

The No USB QEMU configuration omitted both xHCI and USB devices. The empty-xHCI
configuration used `-machine pc,usb=off -device qemu-xhci,id=xhci`. Both keyboard
boots used:

```text
-machine pc,usb=off
-device qemu-xhci,id=xhci
-device usb-kbd,bus=xhci.0,id=hostkbd
```

The runner retained each exact QEMU command, QMP input sequence, QAC
pre/postflight snapshots, reservation ID, serial log, QEMU debug log, run
manifest, screenshots, and clean QMP shutdown under
`out/input3d-r12/runs/`. Final run manifests record QAC and QEMU exit code 0,
verified owner exit, clean pre/postflight state, boot readiness, and no guest
first-failure marker. One earlier same-image attempt encountered a transient
QAC coordinator timeout while reconciling the reservation; it is excluded from
the matrix. QAC later reported that reservation `Released`, and the clean D2
boot supplies the second accepted run.

#### USB-to-desktop trace

Both keyboard boots used QMP `input-send-event` for A down/up, B down/up, Shift
down, A down/up while Shift was held, and Shift up. With the USB keyboard
attached, the controller enumerated QEMU VID/PID `0627:0001`, HID interface
`0` class/subclass/protocol `03/01/01`, interrupt-IN endpoint `0x81`, xHCI
endpoint context index `3`, and max packet size `8`. Configure Endpoint,
`SET_CONFIGURATION`, `SET_PROTOCOL`, and `SET_IDLE` completed successfully.

The trace shows the report bytes and each pipeline boundary:

```text
QMP A down -> xHCI Transfer Event (Success, 8 bytes)
  DMA 00 00 04 00 00 00 00 00
  USB_HID_KEYBOARD usage=0x04 logical=0x61 DOWN -> queue PUBLISHED
  queue CONSUMED -> window 0x000003E8 DELIVERED

QMP A up -> xHCI Transfer Event (Success, 8 bytes)
  DMA 00 00 00 00 00 00 00 00
  USB_HID_KEYBOARD usage=0x04 logical=0x61 UP -> queue PUBLISHED
  queue CONSUMED -> window 0x000003E8 DELIVERED

QMP B down/up -> DMA usage 0x05 / zero report
  USB_HID_KEYBOARD usage=0x05 logical=0x62 DOWN/UP
  queue CONSUMED -> window 0x000003E8 DELIVERED

QMP Shift+A -> DMA modifier 0x02 plus usage 0x04
  Shift usage 0xE1 DOWN; A text becomes 0x41 without changing physical usage
  A UP is delivered before Shift usage 0xE1 UP
```

Each keyboard boot received eight successful DMA reports. The run summaries
recorded two letter key-down and two letter key-up transitions, with two of each
consumed and delivered to the focused window; Shift transitions were separately
observed. Repeated identical reports did not create another A key-down. The
focused window ID was `0x000003E8`. Both final screenshots show the existing
Notepad containing `abA`; the final desktop screenshot also shows the R12
diagnostic row with USB report/down/up totals, queue publication/consumption,
desktop delivery, PS/2 and VirtIO counts, and focus ID. Screenshot A is
`out/input3d-r12/runs/R12-C-USB-Desktop-A-Final-20261206/desktop-final.png`;
screenshot D is
`out/input3d-r12/runs/R12-D2-USB-Desktop-B-Final-20261206/desktop-final.png`.

The no-USB and empty-xHCI runs each recorded PS/2 input, while USB keyboard runs
recorded no PS/2 event. The manager no longer gates legacy PS/2 desktop
delivery on the preferred-source field. The current build contains no VirtIO
keyboard provider; hosted arbitration and source-separation tests cover its
selection contract without claiming a runtime VirtIO keyboard test.

#### Hosted regressions and safety

| Suite | Result |
|---|---|
| Keyboard transitions, mappings, modifiers, overflow, ownership, and focused consumer | Pass, 55 tests |
| Production input manager, USB/PS2 source separation, releases, queue overflow/retry | Pass, 25 tests |
| USB HID transport and malformed/rollover report handling | Pass, 27 checks |
| xHCI bring-up and ring regression | Pass, 321 assertions |
| Modern Input diagnostics | Pass, 150 assertions |
| USB controller foundation | Pass |
| Intel DMAR/VT-d | Pass, 84 assertions |

The direct AMD64 freestanding kernel build passed with exceptions, RTTI, and
hosted runtime dependencies disabled. The final package used the canonical ISO
script with `-SkipBuild` after the fresh kernel was copied into the ESP. No
HDA, PacMan, Intel DMAR/VT-d, or AMD IVRS code was changed; no DMA/IOMMU bypass,
USB mouse support, physical test, or unmanaged QEMU launch was used.

### Final R12 artifact and phase state

| Artifact | Size | SHA-256 |
|---|---:|---|
| `guideXOS-ModernInput-INPUT3D-R12-QAC.iso` | 91,293,696 bytes | `2b08983809d7dde0fa3a1183a0331b2d0589788dcac3241e0406f273485c6703` |
| Embedded kernel | 2,910,552 bytes | `94aa3f6918cc25c6711d74151fa96261fedb031c1538624c7046703a508e0d0c` |
| UEFI loader | 61,952 bytes | `192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2` |
| Ramdisk | 67,108,864 bytes | `9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9` |
| FAT32 EFI image | 91,226,112 bytes | `eb5d967651e38b0574b6b7599b3f077a78ae12d9bba70c9e5239c547fa3d9e30` |

The release manifest and `.sha256` sidecar match the ISO. The manifest records
branch `MODERN_INPUT`, source commit
`4f2f2c683e828b4964d6179aa9beeaf2a9fc2d55`, and compile flags
`GXOS_INPUT3D_DIAGNOSTICS=1;GXOS_INPUT3D_SKIP_PCI_AUDIO=1`. ISO inspection
reports bootable UEFI El Torito platform `0xEF`, no-emulation media, and the
verified FAT32 EFI image. Packaging began with only the generated tracked
`ESP/build-identity.txt` modified; its embedded kernel hash and source commit
match the final build. The manifest correctly records that staging state as
dirty. The R10 and R11 ISOs and all prior evidence remain preserved.

`.phase-modern-input` remains unchanged:

```text
project=guideXOS-modern-input
last_completed=INPUT2
next_expected=INPUT3
```

No physical hardware was tested. The next phase should start with a read-only
review of DMA/IOMMU and xHCI ownership prerequisites, then plan one controlled
physical USB keyboard test on the ASUS VivoBook. The prior SPARE_CAR_PC Intel
xHCI ownership block makes it a poor next acceptance target until separately
understood. R13 should focus on that physical provider/provenance qualification
and document any firmware or ownership prerequisites without changing firmware
settings as part of R12.

## INPUT3D-R13: physical input provider identification and interactive diagnostics

### Reconciliation and outcome

R13 started from local `MODERN_INPUT` HEAD
`ffca09470c8bb87df2d0ed4b0e62bcaaa1fc1ec7`, the reported R12 accepted HEAD.
The R12 image had been built from
`4f2f2c683e828b4964d6179aa9beeaf2a9fc2d55`; its two independent QAC native USB
keyboard runs remain the recorded guest acceptance. At R13 start, the cached
`origin/MODERN_INPUT` ref also pointed to `ffca0947`. The R13 implementation
commit is `d2cb6a5f06534a1fb848dda5b32661bf7269d0e9`.

The owner reports that an older R7-AUDIO-BYPASS image booted on physical
hardware and provided a working desktop, mouse, keyboard, Notepad text entry
(“both mouse and keyboard are working :)”), and mirrored output on two
monitors. This is useful evidence of physical input functionality, but the
reported R7 controller panel showed xHCI DMA blocked and rings, Run/Stop, and
Address Device not attempted. It did not identify the software input
providers. The monitor observation establishes mirrored output only.

**Outcome B — `R13_PARTIAL`.** The provider diagnostics, interactive panel,
hosted regressions, AMD64 kernel build, and ISO media verification completed.
QAC was unavailable at preflight, so none of the R13 guest matrix ran. The
read-only DMA review also found that the current no-remapping-table branch can
authorize direct physical DMA without evidence of a remapping domain. Do not
use this image for physical qualification until that policy is corrected and
reviewed. No physical R13 result is claimed, and physical native xHCI
acceptance remains a separate pending milestone.

### Input provider audit and live attribution

- **PS/2/i8042 keyboard:** the IRQ1 driver reads the i8042 data/status ports
  and decodes scan set 2. The legacy desktop path calls the key dispatcher
  directly and does not publish through the common input-manager queue. R13
  observes bounded diagnostic copies of key transitions, without consuming
  the legacy path or delivering a second desktop event. On hardware where
  firmware translates a physically USB-connected keyboard into i8042 input,
  diagnostics correctly report the software-visible PS/2 path; they cannot
  infer the cable connector from that event.
- **PS/2 mouse:** the IRQ12 driver feeds relative movement and button state
  through the input manager to the desktop. This remains the legacy mouse path
  available when native xHCI is not initialized.
- **Native xHCI USB HID keyboard:** a qualified xHCI transfer is decoded by
  the boot-keyboard transport, published to the common manager queue, consumed
  by the desktop, and dispatched to the focused window. R12 established this
  path twice in QAC. R13 did not establish it on physical hardware.
- **EHCI:** PCI discovery may report EHCI controllers, but this repository has
  no production EHCI HID input transport. Controller discovery is not input
  delivery.
- **VirtIO:** this build has an optional VirtIO mouse provider. It has no
  demonstrated production VirtIO keyboard provider; the keyboard side remains
  unimplemented. Provider availability depends on a configured device.
- **Platform/firmware:** the platform source is a placeholder, not an active
  runtime input provider. UEFI boot input and the firmware USB compatibility
  path are not reported as a separate OS desktop provider; firmware-emulated
  input is attributed to the driver receiving it, such as i8042.
- **Direct desktop paths:** PS/2 keyboard delivery bypasses the common queue;
  native USB keyboard delivery uses it. Mouse desktop delivery is counted
  separately by source. These distinctions prevent a successful desktop
  interaction or text entry from being misattributed to xHCI.

Keyboard and mouse diagnostics independently show configured, available,
initialized, preferred, active, and last-event-source providers. They include
saturating per-provider event, rejection, and desktop-delivery counters; the
last keyboard physical usage, logical key, modifiers, and down/up state; mouse
movement and button counts; common queue publication, consumption, and overflow
counts; and legacy delivery totals. Multiple valid sources remain able to
deliver; the preferred provider does not suppress another source. The PS/2
observer ring and event trace are fixed-capacity, and diagnostic counters
saturate instead of wrapping. These fields identify the OS event path, not the
physical connector.

### Interactive diagnostic presentation

The diagnostic panel is shown automatically on diagnostic boots for useful
startup evidence. Its title bar moves it. The custom diagnostic overlay has no
window-manager resize support. The close control hides the panel while
diagnostic collection continues; clicking its small desktop reopen handle or
pressing `Ctrl+Alt+F11` restores the live view. Reopening redraws current
counter and provider state. The shortcut is handled through the existing
keyboard paths and does not change an application ABI. No general window
manager redesign was made.

### DMA, IOMMU, and ownership review

This phase made no DMA policy or controller ownership code change. The physical
R7 observation of no reported ACPI DMAR/IVRS table is not enough to conclude
that remapping hardware is absent, disabled, unsupported, or safely configured.
An absent table can also mean firmware did not expose a usable description;
it is not proof that an xHCI controller is limited to kernel-owned memory.

The source audit found a concrete fail-open case. In
`kernel/core/include/kernel/xhci.h`,
`xhci_device_dma_translation_verified(Evidence::NoAcpiRemappingTable)` returns
true. In `kernel/core/xhci.cpp::validate_dma_prerequisites()`, after the
controller is reset and halted and PCI bus mastering is observed disabled, a
valid ACPI scan with no remapping table can set both the DMA workspace and DMA
protection qualification flags. The code then reports
`DMA_VERIFIED_DIRECT_PHYSICAL_NO_REMAP_TABLE`, permits bus mastering, and can
proceed to rings and controller start. Static-buffer address, alignment,
boundary, scratchpad, and controller address-width checks help validate those
buffers, but do not demonstrate that the controller cannot DMA to other
physical memory. This branch does not establish an IOMMU domain or equivalent
platform isolation. It fails the requested safety criterion for physical
qualification.

Evidence needed before a safe native physical test includes: a valid ACPI scan
and table contents/checksums; platform and firmware evidence of whether the
remapping unit is present and enabled; PCI requester IDs and actual xHCI
routing; controller DMA address-width capabilities; the final UEFI memory map
and kernel/boot allocations; physical addresses and ownership of every ring,
context, scratchpad, and transfer buffer; and a demonstrated isolation policy
with PCI bus mastering disabled until the policy and all mappings are active.
The review must also establish firmware ownership handoff and legacy USB
routing, including any EHCI/xHCI port-routing implications. R13 did not collect
these physical-hardware facts. It did not create identity mappings, fabricate
ACPI tables, enable unrestricted bus mastering, or change firmware settings.

Recommended separate **R14** scope: distinguish absent, invalid/unknown,
firmware-disabled, and unsupported remapping evidence; define an explicit
positive safety basis for any direct-DMA mode; otherwise fail closed before
bus mastering. If an IOMMU-backed policy is justified, implement only the
bounded domains and buffers supported by measured platform evidence, with
requester/routing checks and tests that a missing table alone stays blocked.
Keep that policy review separate from native USB mouse work.

### Hosted qualification and QAC status

Hosted regression results after the R13 changes:

| Suite | Result |
|---|---|
| Modern Input diagnostic/provider and panel lifecycle | Pass, 163 assertions |
| Keyboard transitions and desktop delivery | Pass, 56 tests |
| Production input manager | Pass, 25 tests |
| USB HID transport | Pass, 27 checks |
| xHCI bring-up/rings | Pass, 321 assertions |
| USB controller foundation | Pass |
| Intel DMAR/VT-d | Pass, 84 assertions |
| PowerShell syntax for R13 QAC runner | Pass |
| `git diff --check` | Pass |

The diagnostic tests cover separate keyboard/mouse attribution, simultaneous
sources, preferred versus actual event source, the PS/2 legacy path, duplicate
delivery prevention, counter saturation/bounds, hide/reopen, collection while
hidden, and no-device operation. Existing xHCI, HID, manager, DMAR/VT-d, and
controller suites were retained.

The full top-level `build.ps1` attempt stopped before the kernel build in an
unrelated PacMan package link because `pacman_audio_load_resources` and
`pacman_audio_submit` were unresolved. PacMan sources were not changed and
tracked generated objects were restored. The canonical AMD64 kernel Makefile
build then passed in isolated `kernel/build/amd64-r13` with
`GXOS_INPUT3D_DIAGNOSTICS=1` and `GXOS_INPUT3D_SKIP_PCI_AUDIO=1`. Canonical ISO
packaging and media verification passed using `-SkipBuild` and that freshly
built kernel; the manifest identifies this packaging mode. Therefore the
freestanding kernel and package are verified, while the complete top-level
application build remains blocked by the unrelated PacMan link failure.

R13 QAC preflight was attempted through `scripts/run-qac-r13-guest.ps1`. QAC
`status`, `list`, and `queue` each returned exit code 2 with “Coordinator
unavailable: Coordinator connection timed out or is unavailable.” The runner
recorded `preflightHealthy=false`, no QAC reservation or process ID, and no
QEMU child; it did not launch a guest. Evidence is under
`out/input3d-r13/runs/R13-A-NoUsb-20261212/`. Consequently no R13 QAC scenario
passed: no-USB PS/2; empty xHCI; native USB keyboard; legacy mouse; panel
movement/hide/reopen and Settings access; continued delivery after lifecycle
operations; or the independent repeat native-keyboard run. R12 QAC evidence is
still valid for the R12 source/image and is not substituted for R13 results.
A final `NoUsb` runner retry also failed the same preflight with no guest
launched; its logs are in `out/input3d-r13/runs/R13-Z-NoUsb-Retry-20261212/`.

### R13 artifact identity

The fresh AMD64 diagnostic ISO is
`dist/guideXOS-ModernInput-INPUT3D-R13-PhysicalQualification.iso` (91,293,696
bytes; SHA-256
`3ac6d950143f5c145b84272e7ca5742b83c2b0a1dd310c9f1fd0ba896373027c`). Its
sidecar is `dist/guideXOS-ModernInput-INPUT3D-R13-PhysicalQualification.iso.sha256`;
the artifact manifest is
`dist/guideXOS-ModernInput-INPUT3D-R13-PhysicalQualification.manifest.json`.
Manifest source is `d2cb6a5f06534a1fb848dda5b32661bf7269d0e9`, branch
`MODERN_INPUT`, with build flags
`GXOS_INPUT3D_DIAGNOSTICS=1;GXOS_INPUT3D_SKIP_PCI_AUDIO=1`.

| Embedded artifact | Size | SHA-256 |
|---|---:|---|
| UEFI loader | 61,952 bytes | `192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2` |
| AMD64 kernel | 2,923,184 bytes | `73ea4ab01391e34735206fe46d441c8a6181fcceb8d175d9362cd11aed1989ef` |
| Ramdisk | 67,108,864 bytes | `9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9` |
| FAT32 EFI image | 91,226,112 bytes | `38665091839c1359fa469cb178ef136d1aa02c0bf39202465a4f1d022e8b5d92` |

Media inspection verified a UEFI El Torito `0xEF` no-emulation boot entry and
the embedded EFI image hash. The R13 ISO has a unique name; R7–R12 artifacts
and evidence were not overwritten. The pre-existing local modification to
`ESP/build-identity.txt` was saved byte-for-byte before packaging and restored
afterward; it is not part of the R13 source commit. The manifest records the
generated staging identity present during packaging.

### Physical instructions and remaining limits

**Hold physical boot of this R13 ISO** until a separate DMA policy correction
passes safety review. Once an approved image is available, use the same
non-destructive checklist on SPARE-CAR-PC, ASUS VivoBook, and HP EliteDesk 600
G6 MT, preserving current BIOS settings for the first comparison:

1. Photograph the initial diagnostics and record controller discovery,
   firmware ownership, DMA/IOMMU evidence, and keyboard/mouse provider
   availability, initialization, preference, and current event source.
2. Type a short unique string into Notepad, then photograph it with keyboard
   press/release identity and per-provider counters visible.
3. Move the mouse and click a desktop control; record movement, button,
   provider, and legacy desktop-delivery counters.
4. Hide the diagnostics, open Display Settings, and photograph that it is
   accessible. Reopen diagnostics with `Ctrl+Alt+F11` or the desktop handle;
   verify the counters continued changing while hidden.
5. Record controller ownership and DMA status again. Do not infer native xHCI
   from a USB connector or text entry: require initialized native xHCI and
   observed HID transfer/report and desktop delivery evidence.

Do not format or install to internal disks, perform destructive storage
operations, or change firmware settings. Return the photographs and the
reported counter/status values for each machine. Physical acceptance stays
pending until those actual owner results are supplied. R13 does not add native
USB mouse support or independent multi-monitor operation; the owner-observed
two-monitor output was mirrored. `.phase-modern-input` remains at
`last_completed=INPUT2`, `next_expected=INPUT3`.

### Repository synchronization

Final live GitHub API inspection confirmed `MODERN_INPUT` remained at
`ffca09470c8bb87df2d0ed4b0e62bcaaa1fc1ec7`, matching the cached local remote
tracking ref. The local branch contains the R13 implementation and report
commits above that base. Normal SSH push failed with `Permission denied
(publickey)`; non-interactive HTTPS push failed because no Git credential was
available. Local commits were retained, and no alternate API-generated commit
or remote ref update was made, preserving the ISO's recorded source commit and
local ancestry. The pre-existing `ESP/build-identity.txt` modification is
still preserved outside those commits.

## INPUT3D-R14 — DMA policy correction and guest safety qualification

**Outcome B — R14_DMA_POLICY_PARTIAL. PHYSICAL_BOOT_HOLD.**
The production path refuses DMA until a requester-bound hardware isolation
implementation exists. QAC verified the refusal on the tested guests. Native
USB transport acceptance under a verified DMA domain remains outstanding.

### Finding and policy

At R13 HEAD c7cfd8ca, xhci.h:811–814 returned true from
xhci_device_dma_translation_verified when its argument was
NoAcpiRemappingTable. In xhci.cpp:826–854, a valid ACPI scan without a
remapping table, after the address and scratchpad checks and BME-off check,
set both workspace and protection qualification to true. The authorization
helper accepted those booleans and allowed the later BME write. The Intel
direct-physical path at lines 795–824 also accepted disabled translation and
disjoint PMRs as sufficient protection. A focused hosted assertion against
the missing-table predicate failed on the original code before correction.

The new dma_policy.h separates addressability, ownership, isolation and
activation. It requires verified isolation bound to the requester and current
allocation generation, resolved routing and BME off. Unknown, conflicting,
bounded and unavailable isolation all block the default policy. No production
code currently produces verified isolation evidence. Missing firmware tables
leave isolation unknown. Intel direct physical qualification now ends with
DMA_BLOCKED_NO_PROTECTION_CONTRACT even when the other checks pass.
No emulator or physical bypass was introduced. The verified evidence fixture
in hosted tests exercises the policy contract only.

### Architectural review

[Linux DMA mapping guide](https://docs.kernel.org/core-api/dma-api-howto.html)
distinguishes CPU physical and device bus addresses and explains coherent
memory and ordering barriers. [UEFI 2.10 section 7](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html)
defines GetMemoryMap and ExitBootServices ownership transitions. Loader data
classification alone does not establish a device domain. The driver uses static
kernel storage with boot lifetime and checks physical spans, alignment,
address width and ring boundaries. It checks the captured memory map for
loader-data ownership and rejects overlapping workspace ranges. The current
exclusive-workspace check selects one controller; it is not a general
allocator or DMA permission mechanism.

[Intel VT-d](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf)
describes translation, root/context tables and protected memory registers.
PMRs protect configured ranges and do not establish a requester-specific
allowlist. The read-only inspection checks routing, register availability,
translation, root state, RMRR and conservative PMR overlap. Disabled
translation and a disjoint PMR do not authorize unrestricted DMA. No VT-d
registers are reprogrammed. [AMD IOMMU](https://www.amd.com/content/dam/amd/en/documents/processor-tech-docs/specifications/48882_IOMMU.pdf)
defines IVHD device routing, device-table permissions and IVMD memory
requirements. Existing AMD routing remains read-only and ambiguous routing
remains blocked. Hosted AMD fixtures cover ambiguity, unsupported topology,
malformed tables and control-state classification. Physical AMD routing and
IVMD enforcement were not qualified.

[The xHCI specification](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf)
sections 4.2, 5.4, 5.5 and 6 describe initialization, registers and data
structures. The driver requests ownership, performs bounded halt, clears BME
with readback after halt, resets, then validates prerequisites. The BME enable
path requires authorization and readback. Start timeout attempts a bounded
halt before clearing BME. Firmware BME on entry grants no ownership.
The current gate cannot reach new DMA publication or enablement. Recovery
when halt cannot be verified leaves the observed hardware state for review.
No hardware domain setup or invalidation implementation exists.

### Workspace review

The static workspace includes DCBAA and its scratchpad entry, scratchpad
array and pages, command and event rings, ERST, input and device contexts,
EP0 ring and control buffer, and HID ring and report buffer. The address
conversion validates kernel-image backing and controller address width;
individual region alignment and relevant 64 KiB boundaries are checked.
DMA barriers remain in the publication and consumption paths. Direct
physical addresses are the current device address model. The code does not
prove IOVA mappings, direction-specific hardware permissions, or isolation.
A future domain implementation must establish those properties for every
region and maintain mapping lifetime through quiescence and invalidation.

The diagnostic panel retains provider and lifecycle controls and adds
addressability, ownership, isolation, required policy, authorization and
observed BME. First-failure recording remains unchanged. The new panel
lines were built and hosted lifecycle tests passed; visual interaction with
the new lines was not independently verified in QAC.

### Hosted results

| Suite | Result |
|---|---|
| Modern Input diagnostics | 163 assertions passed |
| Keyboard | 56 tests passed |
| Input manager | 25 tests passed |
| USB HID | 27 checks passed |
| xHCI | 330 assertions passed |
| USB controller | PASS |
| Intel DMAR/VT-d and AMD IVRS fixtures | 92 assertions passed |

The policy fixtures reject unknown, unavailable, bounded and conflicting
isolation, mismatched requester, stale generation, ambiguous routing, BME on,
invalid ownership and invalid addressability. Existing address, scratchpad,
RMRR, halt and readback helper tests remain. Full hardware timeout and
cleanup fault injection and per-buffer hardware permission tests remain
unverified. Native transport code is retained.

### QAC guest evidence

Coordinator 2.0.0 was online with zero QEMU processes and zero reservations
before admission. QAC run acquired exclusive reservations and released them
after QMP quit. Final census showed zero managed or foreign QEMU processes
and zero reservations. Logs, QMP responses, arguments and results are under
out/input3d-r14/runs/.

| Scenario | Observed result |
|---|---|
| No USB | Main loop reached, no xHCI activation |
| Empty xHCI, no remapping table | Main loop reached, DMA_BLOCKED_NO_PROTECTION_CONTRACT |
| USB keyboard | Same refusal, controller did not run |
| Intel IOMMU on q35 | DMAR valid, route resolved, translation disabled, root unconfigured, DMA blocked |
| AMD | Hosted routing fixtures only |

The initial Intel attempt used the pc machine and QEMU rejected intel-iommu.
The q35 retry completed. R11/R12 keyboard report reception and desktop
delivery could not be requalified with the current guest configuration.
A verified domain is the first remaining transport prerequisite. No
physical machine was booted.

### Artifact and repository

Source commit e62a43c16dc729d8ec6a00e80ffc47166972ba86 on MODERN_INPUT.
The isolated AMD64 kernel build passed with GXOS_INPUT3D_DIAGNOSTICS=1 and
GXOS_INPUT3D_SKIP_PCI_AUDIO=1. The canonical packager used -SkipBuild with
the fresh kernel and existing loader and ramdisk. The original ESP identity
and kernel were saved and restored. The manifest records the modified
identity file in the worktree at packaging time. Existing R10–R13 artifacts
were preserved.

ISO dist/guideXOS-ModernInput-INPUT3D-R14-DMA-Policy-QAC.iso
is 91,293,696 bytes, SHA-256
39964df415287487b19d39b3b7259c1a28b2c5bfc76f9e63285475aa51e6c497.
FAT32 and UEFI El Torito no-emulation structure verified. Embedded hashes
are listed in the adjacent release manifest.

| Component | SHA-256 |
|---|---|
| Kernel | 19d03c924b95b172287a72c1a40e91cfe11b7f1eef8629a8ed4c6569b45584af |
| Loader | 192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2 |
| Ramdisk | 9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9 |

Starting HEAD c7cfd8ca053746a50aa826f6de5905b4dbca90f4 matched the live
GitHub branch at preflight. The preexisting ESP/build-identity.txt
modification retains SHA-256
97ce22c77e0fc1b3e5c20f9764f9e26ce3597365e5a5defb62ea82f767072218.
The phase file remains last_completed=INPUT2, next_expected=INPUT3.

### Physical decision and next scope

PHYSICAL_BOOT_HOLD remains in force. The R13 hold cannot be lifted on these
guest results. No physical testing or firmware changes were performed.
Recommended R15 scope is a separately reviewed requester-bound IOMMU domain
and mapping lifecycle, with permission, reserved-memory and invalidation
verification before BME. Requalify transport through QAC after that work.
No R15 implementation was started.

### Synchronization result

After the implementation and report commits, live GitHub still pointed to
c7cfd8ca053746a50aa826f6de5905b4dbca90f4. SSH push failed with
Permission denied (publickey). Non-interactive HTTPS push failed because
no password could be obtained. No credentials were changed. The local
commits were retained on MODERN_INPUT. The preexisting ESP identity
modification remains the only tracked working-tree change.

## INPUT3D-R15 — Protected DMA foundation

Outcome: R15_PROTECTED_DMA_FOUNDATION_PARTIAL. PHYSICAL_BOOT_HOLD remains
in force. The ISO is for QAC virtual testing only. No physical IOMMU was
programmed and no physical boot or media write was performed.

### Baseline and scope

Started at 3480dbf50a665f790842c7318c6e33336c0f44b0 on MODERN_INPUT.
R14 commits e62a43c1, 62bb40eb and 3480dbf5 are present. R10–R14
acceptance records and the R14 policy were reviewed. The phase file remains
last_completed=INPUT2, next_expected=INPUT3. The preexisting ESP/build-identity.txt
modification was preserved, along with earlier ISOs and recovery evidence.

R14 requires verified addressability and ownership, resolved routing, BME
off and requester- and generation-bound verified isolation. Missing remapping
tables cannot supply isolation and produce the no-protection-contract
refusal. Unknown isolation produces the IOMMU-unknown refusal. The Intel
direct-physical decision ends in no-protection-contract even with otherwise
valid checks. xHCI clears BME after a verified halt and requires authorization
before enabling it. The R14 policy, refusal and negative tests remain intact.
AMD IVRS/IVHD handling and Intel DMAR/DRHD/RMRR and PMR inspection remain
unchanged.

### Offline design

The new vtd_image.h constructs an offline legacy VT-d image for one PCI
bus/devfn and domain. It encodes 128-bit root and context entries, a four-level
second-stage walk and 4 KiB leaves. The context uses second-stage translation
with ATS translation requests blocked. The caller supplies a page-aligned
contiguous table span and an ownership validator. The builder rejects invalid
widths, unsupported modes, invalid domain IDs, overlapping backing, unowned
spans, overflow and exhausted capacity. Sixteen fixed 2 MiB IOVA windows
start at 0x10000000. Each mapping uses only the requested whole pages, with
explicit read/write flags. Revocation removes the offline entries and the
window is not reused during the image lifetime. Discard clears the image.

This is a software construction and inspection facility. It has no MMIO,
hardware publication, cache invalidation, device-address handoff or policy
authorization path. The ownership callback and capability inputs are
contracts for future integration and have only been exercised with fixtures.
The offline image is not installed or linked into the running kernel.
The software permission walk is not a hardware isolation test.

Architecture references were Intel VT-d revision 5.0 sections 3, 6 and 9,
Intel xHCI revision 1.22, the QEMU invocation guide and the Linux DMA mapping
guide. Legacy and scalable structures differ. Only legacy four-level
second-stage images are represented. Hardware capability and ownership must
be independently qualified before any use.

### Guest evidence

QAC 2.0 acceptance reservations used the documented CLI and QMP quit path.
Arguments, serial logs, census and results are in out/input3d-r15/runs/.
All four guests reached the main loop and exited through QMP. Postflight
showed zero QEMU processes and zero reservations.

| Guest | Reservation | Observation |
|---|---|---|
| NoUsb, pc | a4213c0b39044e0b8798795198060096 | No controller, no remapping table |
| EmptyXhci, pc | 4f65f096f1d74f6db62e001169a35118 | 00:04.0, DMA_BLOCKED_NO_PROTECTION_CONTRACT |
| IntelIommu, q35 + intel-iommu | 497404647d664e979bf81ccabc4301ee | 00:03.0, resolved DRHD at FED90000, DMA blocked |
| Keyboard, pc | 9ca462b0389a4777a11ba86abcea320c | Same refusal, no enumeration |

The Intel guest reported CAP 80D2008C222F0646, ECAP 0000000000F00F0A,
GSTS 0, RTADDR 0 and FSTS 0. MGAW is 48 bits, SAGAW is 0x06 (39- and
48-bit adjusted widths), and ND is 6. Translation was disabled and the
root unconfigured. These observations do not establish firmware handoff or
ownership. No translation enable, invalidation, or hardware fault test
was performed. No device-specific live domain or xHCI IOVA publication
exists. No new BME enable, protected startup or HID delivery was demonstrated.

### Tests and artifacts

Hosted offline image test passed 52 checks. Existing suites passed xHCI 330,
Intel DMAR/VT-d 92, USB HID 27, keyboard 56, input manager 25, Modern Input
diagnostics 163, and USB controller foundation PASS. The header compiled
in a freestanding C++14 translation unit. The AMD64 kernel build passed with
GXOS_INPUT3D_DIAGNOSTICS=1 and GXOS_INPUT3D_SKIP_PCI_AUDIO=1.

Canonical packaging structurally verified FAT32 and the UEFI El Torito
no-emulation image. Source ae631f854d9c0239f27950db245f67e1ee139ea0;
the offline builder is not used by the kernel. The manifest records the
preexisting modified ESP identity at packaging. Original ESP files were
restored after packaging.

ISO dist/guideXOS-ModernInput-INPUT3D-R15-ProtectedDMA-QAC.iso
is 91,293,696 bytes, SHA-256
8caeb0e151c7a4a72be360177766b3c5ba3f86bb63b6df84c1a2f83a70d0b2a9.

| Embedded component | SHA-256 |
|---|---|
| Kernel | f92535994cef47c6f25b343258b5c393413ba495aa1246d10f0eed7ae7bbad7c |
| Loader | 192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2 |
| Ramdisk | 9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9 |

### Remaining gates

No safe ownership transfer for the shared remapping unit has been established.
Other DMA requesters and firmware mappings require an inventory and a
preservation or isolation plan. The kernel needs dedicated owned table
storage, a verified virtual-only installation gate, capability-qualified
publication and bounded invalidation completion, and safe quiescence and
revocation. Each xHCI workspace region needs a device-visible address and
direction-specific permissions with lifetime tracking. R14 authorization
must receive independently verified evidence tied to the requester and
generation. Reset and failure cleanup must revoke it.

Independent negative hardware tests must demonstrate denied unmapped and
wrong-requester accesses and revocation after invalidation. Existing R13/R14
diagnostics remain unchanged; protected-domain status is unavailable.
Guest D–G and two successful protected boots remain unqualified. R16 should
first establish ownership and a safe virtual-only invalidation and negative
test mechanism, then integrate the xHCI workspace when those gates pass.
Physical qualification remains a separate release decision.

## INPUT3D-R16 — VT-d qualification

Outcome: R16_VTD_QUALIFICATION_BLOCKED. PHYSICAL_BOOT_HOLD remains in force.
The strongest QAC milestone is repeatable read-only discovery and refusal.
No physical hardware was programmed or booted.

### Baseline and provenance

Started at f579c5345019b01da1b7dd67808f462c6fff144f on MODERN_INPUT.
R14 policy and R15 offline source and evidence were reviewed. The original
ESP/build-identity.txt modification retained SHA-256
97ce22c77e0fc1b3e5c20f9764f9e26ce3597365e5a5defb62ea82f767072218.
The original ESP/kernel.elf was restored after packaging. Earlier ISOs
were preserved. The phase file remains last_completed=INPUT2 and
next_expected=INPUT3. SSH ls-remote failed with Permission denied
(publickey). Live synchronization is unverified. The local tracking ref
reported the starting branch ahead by five commits. No push was attempted.

### R15 compatibility assessment

The offline image encodes legacy 128-bit root and context entries, one
bus/devfn association and a caller-selected nonzero domain ID. It uses a
four-level second-stage walk with 4 KiB leaves. Sixteen 2 MiB IOVA windows
start at 0x10000000. Each mapping validates page alignment, physical span,
ownership callback, capacity and overlap, and carries explicit read/write
permissions. The caller supplies contiguous aligned table storage and the
ownership callback. Revocation clears the directory entry and leaves;
windows are not reused during the image lifetime. Discard clears the image.
There is no runtime domain allocator, live backing ownership proof,
hardware publication, invalidation, or device IOVA handoff in R15.

The observed hardware advertises 48-bit adjusted width and legacy register
invalidation is a candidate for a controlled implementation. Hardware
compatibility of the actual image remains unverified. Scalable mode and
queued invalidation are outside the model.

### Architecture and implementation

The supplied Intel specification is revision 4.1, D51397-016, particularly
sections 3, 6.5.1, 6.5.4, 6.8 and 11.4. The later revision 5.0, D51397-017,
sections 6.5 and 11.4.6, was also consulted for register completion and
invalidation ordering. QEMU invocation and Linux DMA API guidance were
reviewed. QEMU EDU documentation describes a potential controlled DMA test
interface. No EDU driver or isolation experiment was executed.

References
- https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf
- https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf
- https://www.qemu.org/docs/master/system/invocation.html
- https://docs.kernel.org/core-api/dma-api-howto.html
- https://www.qemu.org/docs/master/specs/edu.html

HOSTED_MODEL: vtd_qualification.h supplies a conservative ownership
classifier, bounded legacy register-sequence model and lifecycle bookkeeping.
The model checks live register values through an injected transport, orders
context and global IOTLB invalidation, checks completion granularity and
faults, and keeps eligibility dependent on separate requester/generation
isolation evidence. Failure after programming requires containment and
quarantine. The model has no MMIO transport, root backing validation,
production policy integration or teardown implementation. Its booleans are
fixture inputs and cannot establish ownership or isolation. The programming
sequence is excluded unless the hosted model or explicit virtual-test
compile gate is defined. No kernel hardware programming path is bound.

QAC_VIRTUAL_HARDWARE: the kernel adds a read-only segment-zero PCI census.
This cannot establish complete routing, quiescence, outstanding DMA,
firmware ownership or reservation safety. No existing firmware state is
replaced. R14 authorization and bus-master admission remain unchanged.

### QAC evidence

QEMU 11.0.0, v11.0.0-12122-ga4bb4b10c9, used pc for baseline scenarios and
q35 with intel-iommu for discovery. No host passthrough was used. Default
IOMMU properties were used, with 48-bit address width and queued invalidation
disabled in observed GSTS. Two independent Intel launches used the same ISO.
Both resolved xHCI 00:03.0 in segment zero to DRHD base FED90000. DMAR had
one DRHD and no RMRR. CAP=80D2008C222F0646, ECAP=0000000000F00F0A,
GSTS=00000000, RTADDR=0, FSTS=0. Translation was disabled and the root
unconfigured. Seven segment-zero functions had BME set at census time.
BME indicates permission to initiate transactions, not proof of traffic.

Ownership remained unverified. Root/context installation, invalidation,
translation enablement, mapped and unmapped DMA, permission tests, revocation
and fault correlation were not executed on virtual hardware. No live IOVA
ranges were installed. xHCI remained blocked and protected HID delivery was
unqualified. The first blocker is exclusive ownership of the shared unit
with all requesters safely contained.

| Scenario | Reservation | Result |
|---|---|---|
| NoUsb | 8366875c5a53492e85eea9e865b250f6 | Boot and QMP quit |
| EmptyXhci | 07df9bd67b994961b72c3c9a7ca06eb8 | Boot, DMA refused |
| Keyboard | ddbb1b30685a424c8f68222751c00002 | Boot, DMA refused |
| IntelIommu | 1ebfe5aa528a4045bd519e81353b254b | Discovery, DMA refused |
| IntelIommu repeat | a9cf6cd789214670bd9ac82a75e243c9 | Same discovery and refusal |

All five QAC children exited through QMP quit with exit code zero.
Postflight showed zero QEMU processes, zero foreign processes and zero
reservations. Arguments, serial logs, QMP logs and results are under
out/input3d-r16/runs/.

### Tests and package

HOSTED_MODEL: qualification 45 checks, offline image 52 checks. Seven
regressions passed: xHCI 330, Intel DMAR/VT-d 92, HID 27, keyboard 56,
input manager 25, diagnostics 163 and USB controller foundation PASS.
Run scripts/run-vtd-qualification-test.ps1 to repeat the model tests.

The freestanding AMD64 direct Make build passed with
GXOS_INPUT3D_DIAGNOSTICS=1 and GXOS_INPUT3D_SKIP_PCI_AUDIO=1. Direct
building kept the kernel output isolated from the preserved ESP inputs.
The canonical packager used -SkipBuild with the freshly built kernel,
existing loader and ramdisk. FAT32 and UEFI El Torito no-emulation
structure were verified. Source commit 8b6e14cdd087002fdd300c6f9d31d9fff5b50c70
was used for the final kernel and package. Subsequent hosted-only model
and test changes do not affect that kernel.

ISO dist/guideXOS-ModernInput-INPUT3D-R16-VTd-Qualification-QAC.iso
is 91,293,696 bytes, SHA-256
3666ee732d9069ed007888aced4cdf5ff3eae16bcd6b9004de4d1c86a840ce86.

| Embedded component | SHA-256 |
|---|---|
| Loader | 192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2 |
| Kernel | 4ff34e76408a4789be0a8a998419fde3c052e81fc9711092ec751e1b9a1fccf3 |
| Ramdisk | 9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9 |

### Remaining scope

Recommended next work is a controlled QAC topology with explicit ownership
and quiescence of every requester, validated table backing and a dedicated
EDU DMA test driver using disposable guest buffers. Verify invalidation,
faults and revocation before connecting R14 authorization or xHCI IOVAs.
The current census is insufficient to authorize programming. No R17 work
or physical qualification was started.

## INPUT3D-R17 — initial ownership investigation (incomplete)

Outcome at this checkpoint: R17_VTD_QUALIFICATION_BLOCKED. No controlled
ownership contract or independent isolation test has been established.
PHYSICAL_BOOT_HOLD remains in force. This is not a completed R17 package.

QAC_VIRTUAL_HARDWARE: a fresh R16 ISO baseline boot, run directory
out/input3d-r16/runs/IntelIommu-757df32d83a64713b5e8f8269df38fc0,
reproduced the seven BME observations and xHCI DMA refusal. It used ISO
SHA-256 3666ee732d9069ed007888aced4cdf5ff3eae16bcd6b9004de4d1c86a840ce86.
The guest booted, exited via QMP, and QAC postflight recorded zero QEMU
processes, reservations and queued reservations. DMAR resolved xHCI to
FED90000; CAP=80D2008C222F0646, ECAP=0000000000F00F0A, GSTS=0,
RTADDR=0 and FSTS=0. These reads do not prove firmware handoff.

The earlier saved QMP query-pci and serial census can be correlated by BDF:

| Segment:BDF | Vendor:device | QMP class | Ownership/activity |
|---|---|---|---|
| 0000:00:00.0 | 8086:29c0 | Host bridge | unknown |
| 0000:00:01.0 | 1234:1111 | VGA | unknown |
| 0000:00:02.0 | 8086:10d3 | Ethernet | unknown |
| 0000:00:03.0 | 1b36:000d | USB controller (xhci) | unknown |
| 0000:00:1f.0 | 8086:2918 | ISA bridge | unknown |
| 0000:00:1f.2 | 8086:2922 | SATA controller | unknown |
| 0000:00:1f.3 | 8086:2930 | SMBus | unknown |

QMP inventory was taken before the serial census, and does not provide the
command register, programming interface, ownership or DMA activity. All
seven later had BME set; this establishes permission, not traffic or
quiescence. Segment-zero scanning does not prove completeness across
segments, bridges or requester aliases. No owner has verified quiescence.
The SATA controller supports the boot path and must not be disturbed on
the basis of this inventory. DRHD coverage beyond the resolved xHCI route
requires further evidence.

HOSTED_MODEL: the R16 classifier refuses when any listed requester has BME
set or lacks verified quiescence; the installation routine returns before
publication or register writes. A seven-requester regression now checks
that refusal (48 qualification checks; R15 image remains 52 checks).
This is a model regression, not an emulated IOMMU fault. Replacing a global
root requires control of all affected requesters or a coordinated global
IOMMU subsystem preserving their translations; a requester domain alone
does not confer ownership of that root.

QEMU 11.0.0 lists both edu and iommu-testdev as PCI devices and intel-iommu
as a system device. Neither device's DMA routing through this Intel IOMMU
has been audited or tested. A reduced profile, complete live census,
ownership and quiescence contract, test device path, hardware programming,
invalidations, mapped and denied DMA, fault correlation and revocation remain
unqualified. No R17 ISO was built, and xHCI remains blocked. No physical
hardware was programmed. Further R17 work is needed before considering R18.

## INPUT3D-R17R2 — RAM qualification and ownership

Outcome **R17R2_HANDOFF_FOUNDATION_PARTIAL**. The separately gated RAM
profile booted twice with kernel storage initialization skipped. SATA
remains present and firmware release and shared requester ownership remain
unverified. Gate E blocks live VT-d programming. R14 remains fail-closed
and PHYSICAL_BOOT_HOLD remains in force. See
[the R17R2 qualification report](INPUT3D_R17R2_QUALIFICATION.md) for
the census, build, QAC evidence and remaining work.

## INPUT3D-R17R3 — Execution safety and ownership architecture

Outcome **R17R3_OWNERSHIP_ARCHITECTURE_PARTIAL**. Static ISO verification
no longer launches guests. The coordinated ownership design and hosted
evidence model preserve fail-closed DMA policy. Gate E and physical boot
remain blocked. See the [qualification report](INPUT3D_R17R3_QUALIFICATION.md)
and [ownership architecture](INPUT3D_IOMMU_OWNERSHIP_ARCHITECTURE.md).

## INPUT3D-R17R4 — Software manager foundation (partial)

Outcome **R17R4_IOMMU_MANAGER_PARTIAL**. A bounded, caller-serialized
software registry and observation and mapping ledger have been added for
hosted qualification. They have no trusted handoff producer, live route
validation, runtime integration or hardware activation path. R14 continues
to deny manager authorization, Gate E remains blocked, and
**PHYSICAL_BOOT_HOLD** remains in force. See the
[R17R4 report](INPUT3D_R17R4_QUALIFICATION.md) for implementation boundaries,
current test results, the QAC recovery state and remaining work.

## INPUT3D-R17R5

Outcome R17R5_KERNEL_SERVICE_PARTIAL. The freestanding kernel includes
a serialized IOMMU service and read-only diagnostic projection. Boot route
discovery and software reservations are available. Ownership evidence
remains informational and hardware DMA remains blocked.

QAC admission was blocked by a preexisting recovery-required reservation.
Guest qualification and repeatability remain pending. See
INPUT3D_R17R5_QUALIFICATION.md for the detailed evidence and remaining gaps.

## INPUT3D-R17R6

The central service rechecks PCI identity and route provenance before software
reservations and buffer preparation. A bounded kernel-image pool supplies
software-owned backing when the boot memory map verifies its span. Lifecycle
changes invalidate the service epoch and quarantine dependent records.
Diagnostics remain read-only and R14 continues to block hardware DMA.

AHCI ownership and drain remain unknown. The preexisting QAC recovery-required
reservation prevents guest admission. See INPUT3D_R17R6_QUALIFICATION.md for
the build, static ISO verification and remaining Gate E requirements.
PHYSICAL_BOOT_HOLD remains in force.
PHYSICAL_BOOT_HOLD remains active.

## INPUT3D-R17R7

Outcome **R17R7_RUNTIME_HANDOFF_PARTIAL**. The R17R6 ISO passed static
verification. QAC admission did not yield a guest boot. The service records
revalidated AHCI PCI identity while MMIO remains unknown pending verified
resource extents. Hosted observation and handoff tests preserve R14 denial.
Gate E remains blocked and PHYSICAL_BOOT_HOLD remains active.
See [the qualification report](INPUT3D_R17R7_QUALIFICATION.md) and
[the AHCI contract](INPUT3D_AHCI_HANDOFF_CONTRACT.md).

## R17R8

The PCI resource validation contract is hosted-qualified. Firmware handoff and runtime AHCI mapping remain blocked. Two R17R6 QAC boots reached the main loop with DMA refused. See INPUT3D_R17R8_QUALIFICATION.md for limits.
## INPUT3D-R17R9

Firmware PCI resource handoff and scoped read-only AHCI observation are
covered in [the handoff contract](INPUT3D_FIRMWARE_PCI_RESOURCE_HANDOFF.md)
and [qualification report](INPUT3D_R17R9_QUALIFICATION.md).

## R17R10 qualification

Two independent R17R9 guest executions completed functionally with degraded
QAC evidence. Exclusive acceptance remains withheld. The coordinator source
can omit active entries when bounding terminal history. See
INPUT3D_R17R10_QUALIFICATION.md and INPUT3D_REQUESTER_OWNERSHIP_GAP_MATRIX.md.
Gate E and PHYSICAL_BOOT_HOLD remain closed.
