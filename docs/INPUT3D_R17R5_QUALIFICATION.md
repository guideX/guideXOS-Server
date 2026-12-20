# INPUT3D-R17R5 qualification

Outcome **R17R5_KERNEL_SERVICE_PARTIAL**. **PHYSICAL_BOOT_HOLD** remains active.
Gate E remains blocked. No hardware translation or DMA authorization was added.

## Baseline and environment

The starting branch was `MODERN_INPUT`, HEAD
`d0814e596228b1a3d0715ce71eaa9ae918f37506`. The tracked tree was clean.
Git fsck completed without reported errors. Ignored build and recovery
artifacts were retained. ESP/build-identity.txt was clean and remained
untouched, SHA-256 `97ce22c77e0fc1b3e5c20f9764f9e26ce3597365e5a5defb62ea82f767072218`.
The phase marker remains INPUT2 / INPUT3.

Fresh SSH ls-remote failed with public-key authentication denied. Remote
synchronization is unverified. No credentials were changed.

## Runtime service

The AMD64 build includes one statically allocated, 64-byte-aligned manager
in iommu_service.cpp. The hosted compiler reports sizeof(Manager) = 38,560
bytes, alignment 8. Additional bounded arrays hold route and observation
records. No manager is placed on the kernel stack. The object has no
observed dynamic initialization symbol in the compiled service object.

Initialization follows the kernel's accepted boot memory context and
BootInfo validation. Discovery runs after PCI discovery on the graphical
boot path. A single firmware provider is required. Calls take a one-attempt
atomic acquire/release guard. Contention returns Busy or an unavailable
snapshot. The guard never waits, so an interrupt cannot deadlock on an
interrupted holder. Discovery and PCI reads occur outside the guard.
There are no driver callbacks or allocation under the guard.

Slots are never recycled. Handles include a slot and generation, and retired
requesters are rejected. Capacity is consumed over the service lifetime.
Retirement invalidates observations and hides the route. Associated domains
remain quarantined. A qualified cleanup path for those domains is pending.
Reset and removal notifications are not yet wired into PCI or drivers.
Software reservation and release are serialized. They establish no driver
ownership, buffer pinning or hardware mappings.

## Routing and provenance

Intel uses the BootInfo ACPI copy, scan validity, unique table count,
checksum and parser validation. DRHD offsets and register bases are retained
with the route. The existing PCI path builder reconstructs bridge paths from
configuration space for segment zero. Explicit scopes and INCLUDE_PCI_ALL
are resolved by the existing DMAR parser. Conflicts and unsupported paths
are rejected. RMRR applicability is recorded. PCI identity and class are
read again before publication. Other segments remain unsupported.

AMD uses validated IVRS and a bounded alias-chain adapter. It rejects
cycles, invalid arithmetic, unsupported entries and changes of IVHD.
The collector checks the IOMMU PCI capability and configured MMIO base and
requires a present alias target. IVMD presence conservatively marks reserved
memory requirements. The ASUS ambiguity remains blocked without valid
evidence. AMD live execution has not been qualified.

Route records are discovery-time observations. They cannot authorize DMA.
There is no hotplug revalidation or trusted runtime ownership producer yet.
The private discovery publisher is accessible to the kernel discovery
implementations. Hosted fixture access is compiled only with
GXOS_IOMMU_HOSTED_TEST. These C++ boundaries rely on trusted kernel code.
The requested specification URLs were inaccessible during this work.
The [Intel revision 4.0 specification](https://cdrdv2-public.intel.com/671081/vt-directed-io-spec.pdf)
describes DRHD scope and INCLUDE_PCI_ALL in section 8.3. The
[AMD 3.06 specification](https://kib.kiev.ua/x86docs/AMD/IOMMU/48882-3.06.pdf)
describes IVRS revision 1 and 2 formats. The adapter rejects other
revisions and restricts type 40h to revision 2. Full review against the
requested revisions remains outstanding.

## Ownership and handoff

Observation reports distinguish firmware services termination, device state,
handoff request and acknowledgment, driver ownership, drain and engine
quiescence. They carry a device generation, producer and method claims,
hardware-state claim and sequence. All submitted records are informational.
No report advances ownership or verifies quiescence. A future trusted
producer must establish prerequisites, freshness, reset/removal revocation,
buffer ownership and the device-specific verification procedure before
publishing authority. No such producer is registered.

The existing loader's successful ExitBootServices and boot reads establish
boot-stage observations only. SATA firmware release and outstanding DMA
remain unknown. The ATA implementation currently initializes IDE PIO.
Its AHCI initialization is explicitly a future implementation, and no
qualified AHCI handoff producer exists.

For a future AHCI owner, establish controller ownership using the supported
BIOS/OS handoff capability where present, stop new submissions, account for
outstanding commands and retained buffers, and verify each implemented
port. PxCI and PxSACT track command activity. PxCMD.ST/CR and FRE/FR
distinguish command and FIS engine control and running state. Errors and
reset can invalidate a drain observation. Empty command bits alone do not
prove ownership or safe memory release. Any stop or reset requires a
separately qualified driver procedure. No SATA registers were accessed
for this investigation. Reference [AHCI 1.3.1](https://www.intel.de/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf).

## Domains and policy

The R17R4 manager remains the software mapping foundation. The service
exposes software reservation and release. It does not expose a mapping
producer because a qualified memory pinning and ownership service is
unavailable. Existing hosted mapping validation remains in the manager.
Release invalidates observations. Slots and backing are never reused
implicitly. Hardware mapping, invalidation and isolation remain unverified.
R14 evaluates unknown hardware evidence through the service adapter.
No xHCI DMA permission is granted.

The movable Modern Input panel shows service state, unit and route counts,
unresolved routes and blocked isolation. Reads use a bounded snapshot.
Existing provider diagnostics and panel controls are retained.

## Qualification

R17R4 977 checks passed. The new hosted service suite passed 27 checks,
including threaded reservation races, coherent snapshots, rejection of
fabricated quiescence, retirement and AMD alias fixtures. Hosted concurrency
is simulation evidence and does not establish guest behavior.

Other passing suites included Intel DMAR 92, VT-d image 52, VT-d qualification
48, R17R2 handoff 31, R17R3 ownership 81, xHCI 330, USB HID 27, keyboard 56,
input manager 25, Modern Input diagnostics 163, USB controller, R17R1 census
2 tests, QAC policy 17 and QAC hosted-only 86. Static safety ran six tests
with the preserved R17R2 ISO. No new ISO was verified.

The isolated freestanding AMD64 build linked successfully with diagnostics
and PCI-audio-skip enabled. The final report records the post-commit
kernel hash and revision. No production qualification ISO was created because the
ownership and runtime qualification requirements remain incomplete.

QAC 2.0 was online with zero QEMU processes, one recovery-required
guideXOSServer acceptance reservation, owner PID 11064 exited, no recorded
child identity and zero queued reservations. The reservation remains
untouched. No guest was launched. Guest gates A–H and repeatability remain
pending. No physical testing was performed.

## Remaining work

Qualify runtime identity and reset notifications, trusted device-specific
handoff and quiescence producers, memory pinning and mapping ownership,
AMD alias semantics against the specification, and guest diagnostics through
normal QAC admission. Future hardware activation additionally requires
qualified table publication, invalidation completion, isolation verification
and safe fault handling. Gate E remains blocked by unknown SATA ownership
and drain plus unqualified shared DMA. R17R6 should focus on these evidence
producers and qualification. Physical boot hold remains in force.
