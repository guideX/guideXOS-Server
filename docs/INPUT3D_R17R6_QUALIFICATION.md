# INPUT3D-R17R6 qualification

**R17R6_TRUSTED_OWNERSHIP_PARTIAL**

**PHYSICAL_BOOT_HOLD** remains mandatory. Gate E is blocked.

## Baseline and scope

The checkout began on `MODERN_INPUT` at
`15a9e5a9677e758d722f1c629b6dcbed501e16d2`. The tracked tree was clean.
Git integrity checking completed with dangling objects and no reported
integrity errors. Fresh SSH remote verification failed with public-key
authentication denied. Current remote synchronization is unverified.
No credentials or history were changed.

The original ESP identity remains untouched, with SHA-256
`97ce22c77e0fc1b3e5c20f9764f9e26ce3597365e5a5defb62ea82f767072218`.
The phase marker remains INPUT2 / INPUT3. Previous media and evidence remain
in place.

The R17R5 service remains the single kernel-owned manager. Its bounded
registry is statically allocated and protected by a one-attempt atomic
guard. The manager retains 16 units, 256 requesters, 64 domains, 256 mappings
and 512 observations. The original 977-check manager and 27-check service
baselines passed.

## Evidence and lifecycle

The PCI discovery implementations publish through a private interface after
checking PCI identity and validated ACPI routing. Runtime revalidation
reconstructs the segment-zero bridge path, rereads endpoint identity,
class, header and command state, and compares bridge identities and bus
ranges. Intel routes retain the DRHD provenance. AMD routes retain the
effective requester ID, alias identity and alias ancestry. Unresolved
topology, unsupported segments and ambiguous IVRS routes remain blocked.
The ASUS VivoBook ambiguity remains unresolved.

The probe runs outside the registry guard. Commit checks the lifecycle epoch
and requester generation again. A failed probe advances the global epoch.
Rescan, ACPI initialization and the existing xHCI controller reset path
also invalidate it. The next registry operation retires prior requesters
and quarantines their dependent domains and mappings. A new discovery pass
can publish new slots. Device removal, driver release and ownership
transfer have notification reasons, but no general driver lifecycle
dispatcher exists yet. Future owners must notify before changing state.
No reset or PCI configuration write was added for qualification.

The guard is nonblocking and has no driver callbacks. Software mutations and
snapshots are serialized. Foreground revalidation rejects AMD64 callers with
interrupts disabled. NMI use is unsupported. MSI configuration transactions
preserve interrupt state and serialize with each other. Other legacy direct
PCI port users still require a common arbiter for SMP qualification.
The kernel is monolithic and private C++ call paths do not provide isolation
from hostile kernel code. Hardware can change after a sample; future
hardware use requires a stronger lifecycle and revocation protocol.

## Buffer lifetime

The existing free-list heap has no physical allocation identities, pinning
or DMA lifetime tracking. The huge-page reservation code uses simulated
addresses. A dedicated 64 KiB static kernel-image span is therefore used
for software-only records. Boot validation checks the linked image bounds,
physical arithmetic and a single non-runtime UEFI LoaderData descriptor.
Failure leaves the pool unavailable. The loader allocates the image in
contiguous pages. The pool is never supplied to a device.

Allocation records bind a generation to the service-owned backing,
requester, domain, length, alignment and access. Preparation checks the
current requester and domain and rejects overlapping or invalid mappings.
Unprepare removes only the software mapping. Release requires no remaining
mapping, and domain release requires no live buffer references. Retired
requesters retain quarantined backing. Buffer generations saturate without
reuse; manager slots are never recycled. No physical address is exposed by
the public buffer API. There is no hardware-active state.

## AHCI and Gate E

The ATA implementation provides IDE PIO and has no qualified AHCI ownership
provider. ExitBootServices and RAM residency provide no device-specific
handoff or drain proof. No SATA registers were accessed in this phase.

The internal AHCI transcript describes the current requester generation,
owner registration, supported BIOS/OS handoff state, submission closure,
drain and final per-port command, FIS and allocation evidence. It checks
ownership and quiescence independently. These checks only identify
candidates. A future private storage owner must authenticate the transfer,
command ledger and retained allocations before issuing trusted evidence.
Platforms without the supported handoff capability need a separately
qualified procedure. Firmware handoff, SATA ownership and quiescence remain
unknown. Gate E first requires a trusted SATA transfer and drained command
and FIS engines, followed by accounting for all shared DMA sources.

R14 receives unknown hardware isolation. No bus mastering, translation,
hardware mapping, invalidation or isolation is enabled. Future hardware
activation needs qualified table publication, completed invalidation,
independent isolation and fault verification, and a device-quiescence and
revocation protocol before memory can be released.

## Hosted qualification

The trusted ownership suite exercises invalid producer results, changed
identity, command, route and ancestry, stale handles, buffer allocation and
release, mapping lifetime, global invalidation, concurrent retirement,
memory-map rejection and independent AHCI candidates. Its synthetic
publisher and pool initialization exist only under
`GXOS_IOMMU_HOSTED_TEST`.

Existing regression results include VT-d image 52, qualification 48, Intel
DMAR 92, xHCI 330, USB HID 27, keyboard 56, input manager 25, Modern Input
diagnostics 163, ownership model 81, requester handoff 31, QAC policy 17
and QAC hosted-only 86 checks. USB controller passed and the PCI census
Python suite passed two tests. Logs are under `out/input3d-r17r6`.

## QAC admission

Fresh read-only QAC status showed coordinator 2.0 online, zero QEMU
processes, one blocked recovery-required guideXOSServer acceptance
reservation and zero queued reservations. Its owner PID 11064 had exited.
The coordinator lost contact during launch before recording process
identity. The reservation was left untouched. Authorized recovery must
establish the uncertain launch outcome through the QAC owner/recovery
process before new admission. No coordinator restart, reservation
modification or guest launch was attempted. Guest gates A–I and repeatability
remain unqualified. Only QAC-managed boots may qualify them.

## Closeout

Build, artifact and Git results are recorded in the final closeout below.
R17R7 should qualify guest service and memory evidence after legitimate QAC
admission, complete lifecycle integration and PCI arbitration, and establish
the private AHCI ownership procedure. Physical testing remains held.
