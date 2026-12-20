# INPUT3D-R17R4 qualification

Outcome: **R17R4_IOMMU_MANAGER_PARTIAL**. Gate E remains blocked and
**PHYSICAL_BOOT_HOLD** remains active. This is a software-only foundation;
it is not approved for hardware-backed implementation or driver integration.

## Preflight and provenance

The repository was on `MODERN_INPUT` at
`86eb1b041dc35ebb1fa2944ff11823634915d082`, the reported R17R3 HEAD.
No staged, unstaged or untracked changes were reported at entry. Existing
ignored builds, ISOs and evidence were retained. The requested
`ESP/build-identity.txt` was left untouched; Git reported it clean at entry,
so the described pre-existing modification was not visible as a Git diff.
Its entry and final SHA-256 was
`97ce22c77e0fc1b3e5c20f9764f9e26ce3597365e5a5defb62ea82f767072218`.
The phase marker remains `last_completed=INPUT2`, `next_expected=INPUT3`.
The local remote-tracking reference initially showed five commits ahead;
live `ls-remote` failed SSH public-key authentication. Remote synchronization
is unverified. No credentials or history were changed.

R17R3's architecture and report were reviewed. Its registry is a hosted
model with fixture booleans and simulated authorization, not a trusted live
producer. R14's evaluator, R15's offline image, R16's conservative sequence,
R17's requester observations, R17R1's census, R17R2's handoff investigation,
and R17R3's static-verification and QAC contracts remain in place. No
pre-existing R17R4 implementation was found.

## What exists

`kernel/core/include/kernel/iommu_manager.h` implements a caller-owned,
non-copyable software object with fixed arrays: 16 units, 256 requesters,
64 domains, 256 mappings and 512 observations over an object lifetime.
Slots are deliberately never recycled. Exhaustion and stale handles fail;
handles cannot cross manager instance lifetimes. There is no reset method or
global mutable manager. Destruction and reconstruction invalidate the entire
handle namespace by contract: callers must not retain handles across it.

Unit records contain provider, PCI segment, MMIO base, table address and
offset, and an observed mode value. Alignment and identity collisions are
checked; an identical rediscovery returns `Duplicate` and the existing
handle. These checks do **not** validate the ACPI table, scope, translation
mode, or a hardware observation. AMD can be represented but nothing infers
its ownership or translation state. No MMIO access is present and programming
permission stays false.

Requester registration validates BDF bounds, segment and unit handle and
detects conflicting BDF identities. The route boolean is an untrusted hosted
fixture input, not an actual DRHD/IVHD resolver or proof. Repeated identical
registration returns the same handle; a changed identity at a live BDF is a
conflict. Driver IDs are exclusive but do not grant ownership. Removal is
blocked while a domain is present and invalidates observations. BME, activity,
firmware and kernel owners, real route provenance, and detailed failure
provenance are **not yet implemented** as complete requester records.

Unit and requester state types are separate. In this foundation units remain
`Discovered` and requesters `RouteRecorded`: no callable path claims verified
firmware ownership, quiescence, domain installation, isolation or DMA
authorization. Their additional enum values describe planned states, not
implemented transitions. The existing R17R3 model's state transitions remain
hosted simulations. There is no trusted, contract-validated handoff producer.

Evidence records have requester handle, kind, source, observation sequence,
epoch, observed value and validity. They can describe boot services ending,
device handoff, driver initialization, drain, engine stop, quiescence and
ownership reports. All are informational, including `valid`: no supplied
record is authority-bearing and none advances ownership. Reset, hardware
change, failed quiescence or ownership change must call `invalidate`; release
and software mapping teardown do so. Because there is no live event producer,
automatic invalidation on real events is not implemented.

`register_driver`, `record_evidence`, `reserve_domain`, `map`, `invalidate`,
`release_domain`, `release_requester`, and `authorization` are prototype
interfaces for serialized hosted callers, not a qualified driver API. A domain
is associated with one routed fixture requester; sharing is rejected by
default. Mapping records require explicit IOVA and permissions, R15's physical
span check, page alignment and a caller-provided whole-span ownership
callback. Overlapping physical backing is rejected across domains and
overlapping IOVAs within a domain. This does not pin or allocate memory, build
an R15 table, validate IOVA width, establish a live allocation generation,
publish tables or invalidate hardware. The callback is untrusted unless a
future memory subsystem enforces its contract. Software release removes only
these records; it cannot release or unpin physical memory. No hardware-active
state is reachable.

`authorization` calls the existing R14 `dma_policy::evaluate` with unknown
hardware evidence. It always refuses, including after manually supplied
records or a software mapping. This conservative adapter does not yet provide
the complete manager-to-R14 integration required for acceptance. No existing
xHCI, input, AMD, PCI command or VT-d path changed.

## Firmware and driver handoff

| Boundary | Directly observable now | Remaining gap |
|---|---|---|
| Firmware storage driver initialization | No loader observation of its controller lifecycle | Firmware owner, activity and device state unknown |
| EFI image loading | Execution of this loader demonstrates it was entered | Prior I/O and its completion unknown |
| Kernel payload | Loader opens `kernel.elf` and `LoadElf` reports success | No device-specific drain or ownership proof |
| Ramdisk | Loader checks full successful `Read` and records BootInfo | Memory residency does not stop AHCI |
| Final boot-storage access | The ramdisk read is visible in source | No instrumented proof that firmware performs no later storage I/O |
| ExitBootServices call and return | Loader sees success and paints a post-exit framebuffer marker | This ends boot services, not universal DMA or AHCI commands |
| Native kernel entry | Existing kernel execution/serial output observes entry | Does not prove a storage handoff |
| PCI inspection | Existing diagnostic PCI scan observes configuration | Neither BME nor absence of activity establishes drain |
| First driver initialization | Kernel code can report its own initialization | No trustworthy storage-driver ownership/drain producer exists |

The loader has diagnostic output and a post-ExitBootServices framebuffer
marker, but no authenticated, device-specific ownership event is conveyed
to this manager. No new marker or boot protocol was added. R17R2's boot CD
reads do not attribute final completion. SATA firmware ownership, outstanding
commands, engine state and kernel ownership remain unknown. A future SATA
owner must stop submissions, account for completions and errors, stop and
verify command and FIS engines and drain interrupts/transactions with bounded
failure handling. An xHCI owner must manage rings, buffers and controller
quiescence. The central manager must not stop unrelated devices.

## Synchronization and lifetime

`process::schedule` is a stub and AMD64's timer scheduling call is a TODO;
that does not establish single-CPU, interrupt-free, or non-reentrant operation.
The object currently requires exclusive external serialization for **all**
reads and mutations, forbids IRQ and reentrant use, and is not instantiated
in runtime. Until a proven kernel lock and lifetime scheme exists, concurrent
access and publication are unsupported. A future implementation needs a lock
covering transitions and snapshots, non-reentrant callbacks or a two-phase
protocol, owner/generation references and pinned memory until drain and
completed invalidation. Publication needs architecture-specific ordering and
cache maintenance. Failure after hardware publication must quarantine, not
free, potentially reachable memory. Current map ownership callbacks execute
inside the serialized operation and must not reenter it.

## Qualification

Hosted manager test: **977 checks** including capacity loops, invalid
identities, duplicates and conflicts, fixture evidence, invalidation, software
mapping failures, stale handles and fail-closed policy. The count includes
individual iterations; it is not a count of distinct scenarios. A freestanding
C++14 syntax check of the new header passed. This does not prove concurrent
or hardware correctness.

| Current regression | Result |
|---|---|
| R15 offline image; R16/R17 model | 52; 48 checks passed |
| R17R1 census; R17R2 handoff; R17R3 ownership | 2 tests; 31; 81 checks passed |
| Intel DMAR; xHCI including R14 policy | 92; 330 assertions passed |
| USB HID; keyboard; input manager | 27; 56; 25 checks passed |
| Modern Input diagnostics including IVRS | 163 assertions passed |
| USB controller | PASS |
| QAC policy; QAC hosted-only; static ISO safety | 17; 86 checks; 6 tests passed |

The static tests first ran with the system Python (four passed, two skipped);
enabling artifact tests there exposed a missing `pyfatfs` dependency. Rerun
with the existing release venv passed all six. Static verification of the
preserved R17R2 ISO also passed with no guest launch: 91,293,696 bytes,
SHA-256 `494ec9ab2c254f23804bc76fcf4aceca7acc63275a24107e137b45df1ecf807b`,
source revision `d80a8ec29b3ec00780d8cc75f469f96d8cd09d3d`, FAT32 and UEFI
El Torito. This is not an R17R4 artifact.

An isolated AMD64 kernel build passed with diagnostics and PCI-audio-skip
flags. Its kernel is 2,931,432 bytes, SHA-256
`29ab9fbfe0b02ac4263388f270a17d88e84d763320448032da94303d5874322e`,
under `out/input3d-r17r4/kernel-build/`. The manager header is unconnected
and was checked separately; the kernel build does not exercise it. No R17R4
ISO was produced, and no guest boot was attempted.

QAC read-only census at preflight and final check showed zero QEMU processes, one pre-existing
`guideXOSServer` acceptance reservation in **Recovery Required** and no queued
reservations. The coordinator lost contact during launch and did not record
process identity. This run did not create or release that reservation and
must not guess its ownership or clear it. QAC admission was not attempted.

## Remaining work

The next phase should first establish a serialized kernel service and trusted
ACPI route/alias inventory, real device identity and generation lifecycle,
firmware release and device-specific quiescence producers, and complete shared
requester accounting. It must add state transitions, validated evidence and
safe failure provenance, pinned allocation and domain lifetime, and read-only
diagnostics. The SATA gap is a trusted firmware-to-native ownership transfer
plus verified command/engine drain; successful ExitBootServices is insufficient.
Only after all affected sources are accounted for and ownership is established
should a separately authorized QAC phase qualify table publication,
invalidation, translation, fault correlation and isolation. R17R4 does not
permit root/context replacement or live VT-d/AMD programming, protected xHCI
DMA, physical testing, or R18.
