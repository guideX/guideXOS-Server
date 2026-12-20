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
The final hosted suite passed **70 checks**. The R17R4 and R17R5 baselines
passed 977 and 27 checks respectively.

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

## Freestanding build

The source commit was `f65723f77593ae2266ff68e763d01e83114697a9`.
The isolated AMD64 build passed with MinGW GCC 15.2.0 and the kernel
Makefile's freestanding C++14, no-exceptions and no-RTTI flags. The command
was

```powershell
mingw32-make -C kernel ARCH=amd64 BUILD_DIR=../out/input3d-r17r6/kernel-final 'SHELL=cmd.exe' 'EXTRA_CFLAGS=-DGXOS_INPUT3D_DIAGNOSTICS=1 -DGXOS_INPUT3D_SKIP_PCI_AUDIO=1' -j4
```

The kernel is 2,953,832 bytes, SHA-256
`db24c63c0fb05140f030076cb7fd3a4f5bc3daed9a701fac229f1edcf0afeebc`.
Symbol inspection found both route observers, revalidation and pool
initialization in the linked kernel. The service object has no dynamic
initialization or exception-runtime symbols. The PE import directory is
empty. The ELF symbol table retains the same 50 undefined entries as R17R5
after PE-to-ELF conversion. The service object's only external references
are the linked image bounds and the two route observers.

## Static ISO

The canonical release packager ran in an isolated detached worktree under
`out/input3d-r17r6/package-checkout`. The original ESP was preserved.
The generated identity and fresh kernel identify the source commit above.
The loader and ramdisk were reused from the preserved ESP. The loader hash
matches its previous identity and the bootloader source has no changes
since that identity's source revision. Packaging recorded the generated
identity as a modified worktree file.

| Payload | SHA-256 |
|---|---|
| Kernel | `db24c63c0fb05140f030076cb7fd3a4f5bc3daed9a701fac229f1edcf0afeebc` |
| UEFI loader | `192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2` |
| Ramdisk | `9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9` |

The ISO is
`dist/guideXOS-ModernInput-INPUT3D-R17R6-TrustedOwnership-QAC.iso`,
91,293,696 bytes, SHA-256
`9970893bf3fce84f166d64d9199a6c5af86eee60fb1acc4e140ce7ae67011694`.
The adjacent manifest and checksum accompany it. Static verification passed
for ISO9660, UEFI El Torito, FAT32, all 12 embedded files, identity and
diagnostic flags. Six static safety tests passed. No guest was launched.

## Closeout

Final QAC census remained zero QEMU processes, one preexisting
recovery-required reservation and zero queued reservations. This task
owned no reservation. The first Gate E blocker remains unknown SATA
firmware ownership and command/engine drain. Shared DMA accounting and
hardware isolation also remain unqualified.

The source commit is followed by a documentation-only closeout commit on
`MODERN_INPUT`. Fresh remote verification again failed with SSH public-key
authentication denied. No push was attempted and synchronization remains
unverified. The phase marker and ESP identity remain unchanged.

R17R7 should qualify guest service and memory evidence after legitimate QAC
admission, complete lifecycle integration and PCI arbitration, and establish
the private AHCI ownership procedure. Physical testing remains held.
