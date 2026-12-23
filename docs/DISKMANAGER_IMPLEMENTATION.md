# Disk Manager: Current Implementation Status

## DM38-6R4R2 — Platform DMA fencing

Outcome B — `DM38_PLATFORM_FENCING_PARTIAL`. The
[platform fencing report](DISK_MANAGER_PHASE_DM38_6R4R2_PLATFORM_DMA_FENCING.md)
records the membership checks and remaining independent drain and boot
admission blockers. DM38 remains active.

## DM38-5 — Modern Input assessment

Outcome B — `DM38_MODERN_INPUT_DMA_BLOCKED`. AMD64 reconnaissance boots now
report bounded PCI USB controller identity and bus-master state before driver
startup. The diagnostic does not initialize xHCI or authorize storage access.
The Server keyboard transport and UEFI capability probe were reviewed, with
hardware DMA isolation and native mouse delivery still outstanding. See the
[DM38-5 assessment](DISK_MANAGER_PHASE_DM38_5_MODERN_INPUT_INTEGRATION.md).
DM37 remains accepted and DM38 remains active.

**Current phase status (2026-11-07): DM37 is formally accepted and closed;
DM38 is active.** `.phase` remains `last_completed=DM37`,
`next_expected=DM38`. DM38-4 adds the explicit UEFI
`physical-reconnaissance` profile and gates VirtIO block, ATA, AHCI, NVMe,
UHCI/USB Mass Storage initialization, automatic persistent mounting, and QEMU
storage proof callbacks before controller startup. Unknown profile values
fail closed. DM38-4 reaches **Outcome A — `DM38_PHYSICAL_STAGE_A_READY` for
the isolated software package and bounded owner procedure**. Both QAC virtual
scenarios passed: reconnaissance reached desktop with storage quarantined;
normal profile registered one virtual USB BOT device and preserved its
read-only target image. The hosted suite passed 1,536/1,536, with fresh AMD64,
UEFI x64, and desktop builds. No physical USB was written and SARAH_DT was
not booted. The physical procedure still requires disconnecting every
internal drive; Stage B remains blocked because AHCI has no device-visible DMA
mapping contract or verified VT-d/IOMMU state. The reported Intel `8086:06ED`
xHCI controller has no general AMD64 driver, so physical input after UEFI
handoff is unverified. See the [DM38-4 report](DISK_MANAGER_PHASE_DM38_4_BOOT_ISOLATION.md)
and [DM38 qualification history](DISK_MANAGER_PHASE_DM38_PHYSICAL_STORAGE_QUALIFICATION.md).
`NVME_WRITE_PROVEN=0` and `NVME_FLUSH_PROVEN=0` remain in force.

DM36 closeout was accepted at source revision
a2afa18a56c95b00491f9b1ca2a26acde7669567 on
DISK_MANAGER_IMPROVEMENTS. Its source-matched QEMU guest passed the remaining
lifecycle gates: dedicated Stop, active-check Close, removal/replacement, an
actual checker read error, unchanged read-only fixture images, and
mounted-target admission rejection. B1/B2 numeric findings were displayed
correctly; Previous/Next were activated on the single-finding guest fixture,
while existing production-linked host tests cover zero and multiple
findings. That closeout's phase marker recorded DM36 complete and DM37 next.
Full DM36 provenance, runtime captures, counters, hashes, regression counts,
and build logs are in the [DM36 phase report](DISK_MANAGER_PHASE_DM36_FAT32_INTEGRITY.md).
The accepted DM37 audit, API contract, regressions, qualification limits and
deferred work are in the [DM37 safe-dismount report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md).

Historical phase details are in the [DM1 audit](DISK_MANAGER_PHASE_DM1_AUDIT.md), [DM2 safety foundation report](DISK_MANAGER_PHASE_DM2_SAFETY_FOUNDATION.md), [DM3 initialization report](DISK_MANAGER_PHASE_DM3_INITIALIZE_DISK.md), [DM4 boot provenance and transport safety report](DISK_MANAGER_PHASE_DM4_BOOT_PROVENANCE.md), [DM5 UI and diagnostics report](DISK_MANAGER_PHASE_DM5_UI_AND_DIAGNOSTICS.md), [DM6 safe partition-creation report](DISK_MANAGER_PHASE_DM6_CREATE_PARTITION.md), [DM7 safe FAT32-formatting report](DISK_MANAGER_PHASE_DM7_FAT32_FORMAT.md), [DM8 partition-mounting report](DISK_MANAGER_PHASE_DM8_PARTITION_MOUNTING.md), [DM9 runtime/removable-device report](DISK_MANAGER_PHASE_DM9_RUNTIME_AND_REMOVABLE_HARDENING.md), [DM10 transport-reliability report](DISK_MANAGER_PHASE_DM10_TRANSPORT_RELIABILITY.md), [DM11 USB Mass Storage report](DISK_MANAGER_PHASE_DM11_USB_MASS_STORAGE.md), [DM12 UHCI runtime USB proof](DISK_MANAGER_PHASE_DM12_UHCI_RUNTIME_USB.md), [DM13 USB write/durability report](DISK_MANAGER_PHASE_DM13_USB_WRITE_DURABILITY.md), [DM14 USB hotplug hardening](DISK_MANAGER_PHASE_DM14_USB_HOTPLUG_HARDENING.md), [DM15 AHCI/SATA storage](DISK_MANAGER_PHASE_DM15_AHCI_STORAGE.md), [DM16 NVMe durability](DISK_MANAGER_PHASE_DM16_NVME_DURABILITY.md), [DM17 NVMe data integrity](DISK_MANAGER_PHASE_DM17_NVME_DATA_INTEGRITY.md), [DM18 NVMe production graduation](DISK_MANAGER_PHASE_DM18_NVME_PRODUCTION_GRADUATION.md), [DM19 USB regression recovery](DISK_MANAGER_PHASE_DM19_USB_REGRESSION_RECOVERY.md), [DM20 USB CSW timeout classification](DISK_MANAGER_PHASE_DM20_USB_CSW_CLASSIFICATION.md), [DM21 WRITE(10) CSW capture and root-cause report](DISK_MANAGER_PHASE_DM21_USB_WRITE_CSW_ROOT_CAUSE.md), the [DM22 FAT32 scalability report](DISK_MANAGER_PHASE_DM22_FAT32_SCALABILITY.md), the [DM23 blank-scan scalability report](DISK_MANAGER_PHASE_DM23_BLANK_MEDIA_SCAN_SCALABILITY.md), the [DM24 4Kn FAT32 report](DISK_MANAGER_PHASE_DM24_4KN_FAT32.md), [DM25 safe partition deletion](DISK_MANAGER_PHASE_DM25_PARTITION_DELETE.md), the [DM26 Quick Reformat report](DISK_MANAGER_PHASE_DM26_QUICK_REFORMAT.md), the [DM27 runtime report](DISK_MANAGER_PHASE_DM27_QUICK_REFORMAT_RUNTIME.md), the [DM28 recovery report](DISK_MANAGER_PHASE_DM28_QUICK_REFORMAT_RECOVERY.md), the [DM29 GPT repair report](DISK_MANAGER_PHASE_DM29_GPT_REPAIR.md), and the [DM30 operational polish report](DISK_MANAGER_PHASE_DM30_OPERATIONAL_POLISH.md).

**Current NVMe status (DM18):** Outcome C for the phase regression gate. The ordinary AMD64 build keeps the NVMe read callback and leaves write and Flush callbacks disabled (`NVME_WRITE_PROVEN=0`, `NVME_FLUSH_PROVEN=0`). Sparse raw/writeback repetitions passed guest reads before and after Flush but changed the host image after clean QEMU exit; the root cause is unresolved. The dense raw/writeback, `discard=ignore`, `detect-zeroes=off`, QEMU-default AIO profile remains a diagnostic profile, not production write approval. No NVMe graduation work was performed in DM21. The backing-store issue remains open; see the [DM18 report](DISK_MANAGER_PHASE_DM18_NVME_PRODUCTION_GRADUATION.md).

**Current blank-media scan status (DM23): Outcome A for the requested qualification gates.** Full-scan USB throughput is about 0.385 MiB/s in the tested QEMU UHCI path; the required three fresh writable lifecycle runs and an additional 600 MiB lifecycle completed full coverage and independent verification. ATA measured 5.109 MiB/s; AHCI measured 200–203 MiB/s. The historical DM21 WRITE(10)/CSW failure remains unclassified and was not affected by DM23. See the [DM23 report](DISK_MANAGER_PHASE_DM23_BLANK_MEDIA_SCAN_SCALABILITY.md).

**Current FAT32 geometry status (DM24): Outcome A for its requested qualification gates.** A final-source 4Kn QEMU USB lifecycle, cold-restart rediscovery, and independent host verification passed, along with 512-byte ATA and normal/10 GiB AHCI, USB writable/read-only/hotplug, and NVMe read-only regressions. The 640 MiB 4Kn scan covered 163,579 logical sectors in 639 reads and took about 27m55s of guest time. The default production NVMe callbacks remain read-only. See the [DM24 report](DISK_MANAGER_PHASE_DM24_4KN_FAT32.md). The QEMU IDE-backed AHCI test device rejects 4Kn logical blocks, so the 4Kn lifecycle used USB Mass Storage; 4Kn AHCI controller behavior remains unqualified.

**Current partition-deletion status (DM25): Outcome A for the requested gates.** GPT and primary-MBR deletion use exact selected-entry identity, an exclusive pinned operation lease, mount/root/boot checks, bounded metadata snapshots, required Flush and read-back verification, parser rescan, and identity-safe rollback. A fresh 512-byte AHCI QEMU lifecycle deleted one GPT partition, survived restart, and independently proved both GPT copies valid, unrelated bytes and the entire former partition data range unchanged. Deterministic 4Kn GPT and MBR cases cover full-sector updates and entries sharing an array sector. FAT32 Reformat remains deferred because its all-zero precondition intentionally rejects previously used data. See the [DM25 report](DISK_MANAGER_PHASE_DM25_PARTITION_DELETE.md).

**Current GPT repair status (DM30): Outcome B.** The safety model remains the DM29 model. The contextual Repair GPT action is shown only for diagnosable one-authority degraded GPT, is hidden for healthy/conflicting/unrecoverable copies, and is disabled when read-only/mounted preflight is blocked. Confirmation binds the exact target and source fingerprint; cancellation releases the lease with zero writes and zero Flushes. Create/Delete, FAT32 Format/Quick Reformat, and Mount remain blocked for degraded GPT; Initialize remains raw-only. Runtime QEMU repaired three-entry disks in both directions over 512-byte AHCI and 4Kn USB, with all nine canaries, GUIDs, attributes, names, gaps, authoritative copy, PMBR and whole-image differentials verified; all four repairs cold-restarted Healthy. The storage suite now has 978 checks / 0 failures. Fresh ATA, AHCI, writable/read-only USB, 100-cycle USB durability, hotplug, DM25, DM27, 10 GiB FAT32 and 4Kn FAT32 regressions passed. Outcome B remains because the actual graphical confirmation/cancel/confirm path was not clicked through. The full build still stops on the pre-existing unrelated PacMan audio references; the AMD64 production kernel and storage proof builds pass. See the [DM30 report](DISK_MANAGER_PHASE_DM30_OPERATIONAL_POLISH.md).

**Historical USB result (DM21): Outcome B — targeted historical timeout not reproduced; cause remains unknown.** Ten qualifying final-source writable lifecycle runs, the 10,000-command BOT stress, six 100-command buffer/descriptor/frame-list layouts, the 100-cycle private write/Sync Cache/read/restore proof, USB read-only reference, hotplug, ATA, and AHCI regressions passed. A traced tag `0x1BC` control completed with 512/512 OUT bytes and the expected CSW toggle, but cannot establish what happened in the historical DM20 failure. A separate exploratory run exited during READ(10), tag `0x869`; its QEMU exit cause also remains unknown. DM21 claims no historical root cause or fix. See the [DM21 report](DISK_MANAGER_PHASE_DM21_USB_WRITE_CSW_ROOT_CAUSE.md).

## Current behavior

The bare-metal Disk Manager enumerates registered block devices without adding a synthetic disk, parses normalized MBR/GPT state, and presents up to 128 validated partition entries plus bounded unallocated regions. The resizable view has a scrollable device pane, partition/unallocated list, proportional map, selected-object Properties, and Storage diagnostics. Disk, GPT/MBR partition, and gap selection follow stable identity across refresh. It offers **Initialize Disk...** only for raw eligible disks, defaults to GPT, and retains MBR as a compatibility choice. On a validated eligible unallocated region it exposes contextual **Create Partition...** for healthy GPT Basic Data or supported primary MBR FAT32-LBA partitions. The create flow supports integer-MiB or maximum sizing, a bounded GPT name, separate confirmation, and identity-based rescan. New partitions remain unformatted and unmounted.

For an eligible **Unformatted** or **Unknown filesystem** partition on a safe supported disk, the selected-partition action becomes **Format...**. FAT32 formatting accepts 512- or 4096-byte logical sectors and a fully zero-filled partition; other sector sizes remain unsupported. The dialog identifies the disk and partition, capacity, existing state, automatic FAT32 cluster size, and optional volume label. It requires explicit Format confirmation. On success Disk Manager rescans and selects the same partition by identity; Properties shows cached FAT32 metadata where available. Used/free space stays unknown. Formatting leaves the partition unmounted.

For a detected FAT32 partition, Disk Manager exposes an explicit **Mount...** action and **Unmount** for an existing mount. It proposes `/mnt/disk<device-index>-part<partition-number>` with deterministic numeric suffixes on collision. The mount dialog shows the disk, partition, FAT32 label, path, and read/write mode. FAT32 partition mounting supports matching 512- or 4096-byte logical-sector geometry and requires a valid, non-hybrid MBR or agreeing GPT table. The VFS mount record stores the parent registration ID, exact GPT unique GUID or MBR primary-entry tuple, bounds, view handle, path, filesystem type, and read-only state. Properties, partition rows, VFS mount enumeration, and File Explorer's Mounted drives pane expose the path. File Explorer can navigate to it through its existing VFS path handling.

For an eligible primary GPT or MBR partition, Disk Manager exposes **Delete Partition...** with a distinct confirmation naming the disk, partition number, size, filesystem/name when known, and mount state. Deletion removes the selected partition-table entry only; it does not wipe or securely erase former partition data. The user must unmount first. The dialog explains that the partition becomes inaccessible through normal mounting. Success refreshes the table and selects the resulting unallocated region by identity.

For an eligible parent-disk row, Disk Manager exposes a separate **Erase Entire Disk** action. It binds confirmation to the exact device registration, geometry, and stable serial, requires the user to type `ERASE <SERIAL>`, and requires a separate final activation. The operation writes bounded zero batches across every addressable sector, reports actual progress, and offers **Stop Erase** while Running. Stop uses the normal widget dispatcher and cooperative job path; the terminal result is shown only after required Flush and operation-ownership release. A stopped erase may leave partial data destruction and is not secure erase or sanitization.

## Blank-media scan and FAT32 formatter (DM23)

Formatting an eligible unformatted or unknown partition first verifies every partition sector is zero. The shared block request uses a fixed aligned 1 MiB static scan buffer, capped by the device's advertised `maxTransferBytes` and rounded down to complete logical sectors. The formatter accounts for every sector exactly once in increasing LBA order; the final partial batch is limited to the exact remaining range. The eight-byte-group zero test exits on the first nonzero data and reports its relative LBA and byte offset. Read failure, target loss, or nonzero data aborts before formatter writes.

The scan holds the exact storage-operation lease and registration pin. It checks lease and target identity for every read, then revalidates registration, partition identity and bounds, mount/boot state, write/persistence capabilities, and lease immediately after scan and before metadata I/O. A private one-use token binds verified coverage to that exact target, partition, geometry, and operation owner. The formatter consumes it once. DM22 metadata-sector zero rechecks and its 64-byte maximum rollback remain in place. The read-only probe and later confirmed format are separate calls, so Disk Manager scans twice across that interaction; one actual format transaction scans once.

USB advertises a 1 MiB common read cap, producing one READ(10)/(16) plus one CSW per full batch. The 1 MiB UHCI data phase has 16,385 TDs (64-byte maximum packets) across bounded 64-entry QH batches. Reads require exact expected bytes, zero residue, valid CSW, and endpoint toggles. AHCI advertises 128 KiB; NVMe advertises 128 KiB but remains read-only without proven write and Flush callbacks. ATA has no smaller common cap and issues one PIO command per sector within each shared read.

DM23 reports scan bytes, elapsed PIT ticks, MiB/s, request count and range, current absolute/relative LBA, and percentage in the operation result and proof serial output. The Disk Manager stays synchronous: there is no repaintable GUI progress or cancellation path during the scan, and the window may not respond until completion. The 862-check storage suite covers whole-volume coverage, final partial reads, nonzero/failure cases, replacement identity, mounts, token validity, and no-write-before-full-scan. See the [DM23 report](DISK_MANAGER_PHASE_DM23_BLANK_MEDIA_SCAN_SCALABILITY.md) for run evidence.

The hosted Windows viewer labels attached `.img` files as images and does not enumerate host physical disks. It previews validated 512-byte MBR ranges only; it does not parse GPT or classify remaining image space as unallocated. Image-backed RAM disks are read-only and volatile. Its current window remains fixed at 920×560. Host-image partition mounting is not supported.

When a USB parent disappears, UHCI root-port connection state and the connection-change latch are checked during active TD waits and BOT/block operations. The exact registration is marked offline before reuse, trusted Sync Cache state is revoked, and no new BOT command or destructive operation can start for that incarnation. Partition views reject I/O against a stale parent incarnation. VFS returns distinct removed, not-ready, timeout, unsupported, and I/O errors. Existing file and directory handles fail safely and can close; they keep unmount busy until closed. Once handles close, a stale mount can be explicitly cleaned up. Disk Manager Refresh/F5 clears stale selection and shows unavailable mounts; File Explorer checks stale mount backing before navigation and returns removal errors rather than redirecting to replacement media. Directory I/O errors remain distinct from EOF. Refresh remains manual because there is no block-registry notification mechanism. No safe-to-remove or eject action is presented.

For direct PIIX3 UHCI root-port devices, real QEMU hot-unplug/reinsert is proven while mounted (including open file and directory handles), during VFS write and multi-TD BOT data-out, and during Sync Cache before a valid CSW. Same-media and same-port different-media replacement receive new registration identities; old endpoints and handles remain stale. QEMU hub paths remain unsupported. USB serial/WWID boot identity can remain `Unknown` when no serial descriptor is available, while in-memory registration safety still uses fresh incarnation identity. See the DM14 report for exact stages and evidence.

Initialization creates an empty partition table and remains limited to confidently raw disks. DM6 partition creation writes only the selected table entry and required GPT checksums. DM7 writes FAT32 filesystem metadata only inside the selected partition; it does not modify the partition table or wipe all data clusters. DM8 mounts only after explicit user action and never formats or repairs on mount failure. DM25 removes one exact partition entry but does not erase its data. DM29–DM30 repairs only a missing or invalid GPT redundancy copy from its one valid peer; it does not resize, move, merge, convert, or otherwise edit a partition. Hosted `.img` viewing remains read-only.

## Destructive operation safety

Initialization, partition creation, FAT32 formatting/reformatting, deletion, and GPT repair use the shared exclusive storage-operation lease and target pinning. Each service keeps the lease through identity and registry-generation revalidation, writes, Flush, read-back verification, rescan, and cleanup. Operations with rollback snapshot their bounded metadata; GPT redundancy repair instead preserves its valid source and retries forward. Target registrations cannot be rebound while pinned. Forced removal marks the registration offline and prevents slot reuse until the pin is released. Registration IDs are monotonic and non-reused, and generation saturates instead of wrapping.

Destructive operations require current target identity and registry generation, valid geometry, read/write capability, trusted persistence, successful required Flush, unmounted/non-root state, definitely non-boot provenance, and the exclusive lease. Initialization accepts confidently raw metadata. Creation recomputes unallocated regions and derives a bounded partition entry. Formatting reparses the current table, matches the exact selected GPT GUID or MBR identity tuple, verifies its range and non-overlap, rejects mounted/root/boot-protected targets, and scans the entire partition. Delete reparses before and after confirmation, matches the selected partition identity, and changes only table metadata. GPT repair has its own authority and copy-state gates and never changes the valid source. Mounted partition views count as mounted parent disks for disk-wide operations. Only all-zero media is eligible for blank FAT32 format; recognized filesystems, unreadable media, and unknown nonzero data fail closed. Quick Reformat is a separate FAT32 operation, and there is no force-format or secure-erase option.

## Delete Partition transaction (DM25)

The delete service holds the shared exclusive storage-operation lease and pins the exact registration/incarnation through confirmation, execution, verification, rescan, and cleanup. Preparation reparses the authoritative table, checks partition identity and geometry, storage write/Flush capability, root/mount state, and boot provenance, then retains a bounded plan. After explicit confirmation it revalidates the target, parser state/fingerprint, mount/root/boot state, and metadata snapshot before mutation. GPT identity includes registration/incarnation, entry index, unique GUID, range, and parser/header/array fingerprints. MBR identity includes registration/incarnation, slot, type, start LBA, sector count, and table/disk-signature fingerprint. A stale selection is rejected; Disk Manager refreshes and requires reselection.

GPT deletion clears exactly the chosen entry bytes and recalculates both array CRCs and header CRCs. Other entries are not renumbered. The service snapshots only the selected entry's containing logical-sector span in both arrays plus the primary and backup header sectors. A selected entry fits within one array sector on supported 512-byte and 4Kn devices. Write order is: pre-write Flush and media recheck; backup array sector(s), backup header, Flush and copy verification; primary array sector(s), primary header, Flush and full two-copy verification; parser rescan and gap reconstruction. A GPT deletion therefore writes four metadata sectors. MBR deletion snapshots LBA0, clears only the selected 16-byte primary entry, writes the full logical LBA0 while preserving its other bytes and signature, Flushes, verifies, reparses, and reconstructs gaps. Extended/logical and hybrid MBR remain unsupported.

On a write, Flush, read-back, or rescan failure, rollback restores only snapshotted GPT array/header sectors or the saved MBR LBA0 sector. Rollback is allowed only while the original registration/incarnation, geometry, lease, and metadata identity remain valid; it then Flushes and verifies restoration. Removal or replacement produces an uncertain result and no rollback write is issued to replacement media. The delete path never writes the former filesystem/data range. Deleting and then creating a partition over the same range does not make its contents blank: the existing FAT32 formatter will reject those contents during its required zero scan.

Initialization, creation, and formatting attempt bounded restoration after write, flush, or verification failure. FAT32 formatting retains at most eight fixed-size rollback records (64 bytes maximum); each record stores a relative sector and its verified prior state. The full-partition zero scan remains mandatory, and every planned metadata sector is rechecked as zero before writes. A failure restores only those recorded sectors and rereads them. If target, lease, or partition identity cannot be revalidated, formatting stops and reports uncertain state rather than writing through an unverified partition mapping.

## GPT redundancy repair (DM29–DM30)

Repair is an explicit Disk Manager action with a second confirmation. The parser compares the complete primary and backup entry arrays after checking both copies independently. It preserves read-only partition inspection from the sole valid copy; conflict and no-authority cases do not expose a selected partition layout. Diagnostics show each copy state, redundancy state, protective-MBR status, and a specific repair blocker. Healthy, conflicting, and unrecoverable GPT do not offer a write action.

Preparation acquires the exclusive pinned storage lease and records the exact target, source GPT fingerprint, copy direction, usable range, disk GUID, and entry geometry. The confirmation names the target, capacity, logical sector size, damaged side, authority, fingerprint, partition count, and direction. Execution repeats the diagnosis and checks the registration, geometry, generation, operation owner, boot/mount policy, and source fingerprint after confirmation.

The repair writes only the damaged side: trusted pre-write Flush; complete padded entry array; byte-for-byte array verification; reconstructed location-dependent header written last; trusted post-write Flush; byte-for-byte verification of both copies, protective MBR, and the unchanged partition identity list; then ordinary parser rescan. The valid authoritative side is never rewritten. Repair is forward-only, not rollback-based: an interrupted damaged side remains eligible for a newly confirmed retry. Logical-sector size is limited to supported 512-byte and 4096-byte devices. All volumes must be unmounted. Root backing, boot backing, unknown boot provenance, read-only media, untrusted Flush, unreadable media, unsupported/bounds-invalid metadata, device-size mismatch, and both-invalid/conflicting tables fail closed.

The current-source deterministic suite covers both directions, bad signatures and CRCs, active and unused array bytes, split-brain arrays with valid CRCs, header-last ordering, two Flushes, interruptions/retry, stale source state, replacement media, mounted policy, boot provenance, read-only NVMe, and 4Kn. DM30 adds explicit three-entry 512-byte/4Kn QEMU fixtures and runtime write-range verification. Each runtime direction rewrites only the damaged array and header (33 sectors/16,896 bytes at 512 bytes; five sectors/20,480 bytes at 4Kn), performs two Flushes, leaves the authoritative copy, full LBA0/PMBR, nine data canaries and gap map unchanged, and passes cold restart plus independent whole-image verification. `scripts/verify-dm29-gpt.py` verifies CRCs, PMBR hash, normalized equality, partition identities, and exact changed LBA ranges. Cancellation tests prove zero writes and zero Flushes; source/model tests prove the Repair action gates. The actual graphical confirmation click-through remains unqualified. See the [DM29 design report](DISK_MANAGER_PHASE_DM29_GPT_REPAIR.md) and [DM30 qualification report](DISK_MANAGER_PHASE_DM30_OPERATIONAL_POLISH.md).

On degraded GPT, Initialize Disk remains unavailable because initialization accepts raw disks only. Create and Delete return a degraded-table blocker; FAT32 Format and Quick Reformat require a healthy pair; and VFS Mount accepts valid MBR or healthy agreeing GPT only. Repair is explicit and allowed only for one valid authority and a repairable peer when media is writable/durable, required Flush is trusted, partitions are unmounted, the disk is not root backing, and boot provenance is definitely not the target. No other operation silently repairs GPT.

## FAT compatibility and geometry

The existing FAT driver recognizes FAT16, FAT32, and exFAT for its existing direct-mount paths. DM8 adds an abstract block endpoint to FAT sector I/O. A partition endpoint exposes local sector 0 at the partition boot sector and bounds each request to the partition. The old MBR primary-partition compatibility probe also uses this bounded endpoint and records its identity. Explicit partition mounting advertises FAT32 only when the BPB sector size matches a supported 512- or 4096-byte device; FAT16, exFAT, ext, and UFS partition mounts remain restricted. The formatter supports 512- and 4096-byte sectors, power-of-two sectors-per-cluster with clusters no larger than 32 KiB, 65,525 through 0x0FFFFFEE data clusters, and BPB TotSec32 volumes through UINT32_MAX logical sectors (byte capacity depends on sector size). That is the formatter's representable geometry, not a claim that every transport or VFS operation has been tested at the maximum. The FAT32 BPB parser validates the same cluster-byte, cluster-count, root-cluster, volume-bound, and FAT-capacity constraints. FAT entries are read and updated on demand; the driver does not cache a whole FAT in memory. A valid FSInfo next-free value is used only as an allocation hint after the sector pointer and signatures pass checks; free-count values are ignored. FAT writes mirror to all copies and preserve the reserved high nibble. DM22 initializes only the first sector of each FAT, FSInfo sectors 1 and 7, backup boot sector 6, an optional root-label sector, and the primary boot sector last.

FAT32 formatting follows the standard 65,525-cluster minimum and reserves cluster IDs through 0x0FFFFFEF, allowing up to 0x0FFFFFEE data clusters. Sectors per cluster are selected deterministically from power-of-two values allowed by sector geometry, preferring the largest cluster size no greater than 32 KiB that leaves a valid FAT32 cluster count. BPB total sectors must fit 32 bits. Rollback memory is fixed-size and does not constrain FAT capacity. The formatter accepts large FAT32 partitions on 512- and 4096-byte-sector devices while retaining a full-partition zero scan; it does not zero or read back every FAT sector because untouched metadata was proven zero before writing. Its record array is capped at eight 8-byte entries (64 bytes total); current metadata consumes 48 bytes without a label and 56 bytes with one. Volume labels are padded to 11 FAT characters, may be blank, and remain independent of GPT partition names. Production volume IDs come from VirtIO RNG and must be nonzero; only storage tests can inject deterministic IDs.

## Boot provenance and transport capability

UEFI BootInfo v3 carries a bounded copy of the firmware loader source's Device Path plus resolved PCI segment/BDF where available. Legacy v2 or invalid metadata becomes `Unknown`. The kernel can match exact PCI plus NVMe namespace, supported legacy ATAPI channel/target, a direct USB storage path using controller BDF/root port/interface/optional class identity/LUN, or a direct SATA path using AHCI-controller BDF/port with PM `0xFFFF` and LUN zero. A match protects the entire parent disk, including when firmware names one partition. Different authoritative endpoints may be classified `DefinitelyNotBoot`; missing or unsupported identity stays `Unknown` and fails closed. USB WWID paths remain unknown because the USB core does not retain the serial string descriptor; VID/PID alone is insufficient. SATA port-multiplier and incomplete paths remain unknown with the current direct-port AHCI profile.

ATA PIO can satisfy boot provenance for supported legacy IDE/ATAPI paths and may pass destructive preflight when valid IDENTIFY flush support is present and all other safety gates pass. Standard-port fallback and unsupported ATA identity remain `Unknown`. AHCI registers direct SATA disks as `BDEV_AHCI` after IDENTIFY validates geometry and identity. It uses one polling command slot, bounded PRDT-backed DMA, shared reads/writes, and IDENTIFY-advertised ATA Flush commands; a QEMU ICH9 AHCI controller completed the full shared storage lifecycle and restart proof in DM15. AHCI uses UEFI SATA BDF/port provenance; the boot port is protected and the separately attached QEMU disk was authoritatively `DefinitelyNotBoot`. NCQ, port multipliers, ATAPI, non-AMD64 operation, and hotplug enumeration remain unsupported. See the [DM15 report](DISK_MANAGER_PHASE_DM15_AHCI_STORAGE.md) for implementation boundaries and evidence. NVMe uses serialized per-controller command ownership, strict completion matching, bounded one-page PRP transfers, validated command geometry, and a no-data Flush command. DM17's dense raw QEMU profile passed exact private write/read/restore checks, 100 Flush cycles, cold restart read-back, the shared write path, and five independent lifecycle images. The default build still registers NVMe as read-only: common write and Flush callbacks require explicit build switches, both disabled by default. See the [DM16 report](DISK_MANAGER_PHASE_DM16_NVME_DURABILITY.md) for the original failure and the [DM17 report](DISK_MANAGER_PHASE_DM17_NVME_DATA_INTEGRITY.md) for the reproduction, accepted configuration, traces, and limits. USB Mass Storage registers as BDEV_USB_MASS through production UHCI/BOT/SCSI in the common registry. Production WRITE(10)/(16), exact read-back, adjacent-sector preservation, and Sync Cache are implemented and covered by private-path and shared-block QEMU proof before the callback was enabled. The common USB write callback is installed only for a device that is not write protected; trusted Sync Cache is tracked separately. VFS mounts read/write and destructive operations are eligible only while persistence is trusted. A runtime failed or unsupported Sync Cache revokes trusted persistence until a successful retry. USB identity includes controller BDF, VID/PID, port, interface, LUN, SCSI model, and serial where available. SCSI INQUIRY RMB supplies removable state. See the DM13 report for full-lifecycle acceptance status and limitations. RAM and image-backed RAM disks are volatile and cannot satisfy durable destructive-operation policy.

## Persistence and geometry

Flush results distinguish supported successful flush, synchronous durable completion, unsupported or unknown semantics, and failure. Missing callbacks are not treated as durable. ATA uses E7h / EAh only when valid IDENTIFY word 83 bits advertise the corresponding command, then polls readiness and reports completion errors or timeouts. NVMe Flush uses the namespace-aware serialized I/O queue, exact command ownership, and completion validation. Its private durability and cold-restart gates passed in DM17. The default production build leaves the shared callback absent; the verified explicit profile may register it only together with the proven write callback.

The partition parser, initializer, and partition creator validate checked geometry for 512-byte and 4096-byte logical-sector devices. That does not imply every transport or filesystem supports 4Kn. FAT32 formatting and partition mounting now support matching 512-byte and 4096-byte logical-sector geometry; ext, UFS, FAT16, and exFAT remain outside 4Kn partition mounting.

## Verification and build status

The deterministic storage-manager, parser, initializer, partition-operation, FAT32 formatter and parser, Disk Manager model, ATA PIO state-machine seam, AHCI command/port/PRDT/result logic, partition-view, VFS mount, FAT VFS file-I/O, USB BOT/SCSI, UHCI, and NVMe command-logic suite passes **901 checks, 0 failures**, including **249 USB checks**; all **7 QEMU trace-classifier tests** pass. DM22 adds geometry and transition coverage, a large sparse fake partition with canaries and write/rollback accounting, high FAT-entry and mirrored-chain tests, and failure-injection coverage. DM24 adds 4Kn scan, formatter/parser, FAT, partition-view, VFS mount/file-I/O, rollback, and geometry-matrix tests. DM25 adds GPT/MBR deletion, CRC and byte-isolation checks, 4Kn entries sharing sectors, bounded rollback/failure injection, stale identity and removal handling, mount/root/boot protection, same-disk peer eligibility, gap reconstruction, data preservation, and delete/recreate behavior. DM26 and DM27 add Quick Reformat contract, metadata ordering, removal/read-failure injection, identity-bound retry-marker, durable-rescan-failure, and large sparse-volume coverage; DM27 also passes 512-byte AHCI and 4Kn USB runtime Quick Reformat with cold restart and independent image verification. The default-read-only NVMe descriptor fallback remains covered. The DM18 sparse raw host-image mismatch remains unresolved, so default NVMe write and Flush callbacks remain disabled. DM21's qualification passed 10/10 final-source lifecycles, 10,000 BOT commands, six 100-command layout profiles, 100 write/Sync Cache/read/restore cycles with exact image restoration, USB read-only reference, hotplug, and current-source ATA and AHCI lifecycle/restart/independent-verifier regressions. The historical DM20 WRITE(10)/CSW timeout was not reproduced; its layer and root cause remain unknown, so DM21 is Outcome B. A separate exploratory QEMU exit during READ(10), tag `0x869`, also remains unexplained. DM22 additionally passes an AHCI 10 GiB FAT32 lifecycle, high-cluster file allocation, remount and cold-restart persistence, and independent host verification. See the [DM18 report](DISK_MANAGER_PHASE_DM18_NVME_PRODUCTION_GRADUATION.md), [DM19 report](DISK_MANAGER_PHASE_DM19_USB_REGRESSION_RECOVERY.md), [DM20 report](DISK_MANAGER_PHASE_DM20_USB_CSW_CLASSIFICATION.md), [DM21 report](DISK_MANAGER_PHASE_DM21_USB_WRITE_CSW_ROOT_CAUSE.md), and [DM22 report](DISK_MANAGER_PHASE_DM22_FAT32_SCALABILITY.md).

The AMD64 production kernel and UEFI x64 Release bootloader build pass with repository-pinned Mbed TLS 4.1.0 and TF-PSA-Crypto 1.1.0 dependencies. DM10's preserved run passed **5/5** fresh ATA secondary-image lifecycles; DM15 reran the ATA regression on **5/5** fresh 600 MiB images with restart and independent GPT/FAT32 verification. DM11 passed **5/5** fresh-image ATA lifecycle regressions; see the [DM11 report](DISK_MANAGER_PHASE_DM11_USB_MASS_STORAGE.md). DM12 passes **5/5** fresh read-only USB registration, GPT parse, FAT32 mount, deterministic file read, and clean-unmount boots, plus a final production-layout proof. DM13 passed private and common-callback USB writes, exact read-back/canaries, 100 Sync Cache stress cycles, and QEMU write protection. Its full USB lifecycle passed on **3/3 fresh images**. DM14 reran that lifecycle on **3/3 fresh 68 MiB images**, including restart persistence, ten mount/write/read/unmount cycles, and independent GPT/FAT32 verification. DM15 passed a private AHCI write/flush/read/restore gate and **5/5** fresh QEMU AHCI full lifecycles with restart rediscovery and independent image verification. DM15 also reran the USB read-only reference-image proof, a fresh USB writable lifecycle with restart persistence and independent verification, and DM14's hot-unplug/reinsert, stale-handle, replacement, and interrupted-write proof against the current source. DM17 passed private NVMe data and Flush checks, 100 persistence cycles, cold restart read-back, common callback validation, and **5/5** fresh NVMe lifecycle images with independent verification. DM22 passes five ATA lifecycles on fresh 68 MiB images, a fresh 600 MiB AHCI lifecycle with extended deadline, a 10 GiB AHCI FAT32 lifecycle, a current-source USB read-only reference hash proof, and private/common USB write stress with 100 Sync Cache cycles. Two current-source writable USB QEMU attempts initialized GPT and created the partition but were stopped in the mandatory full blank scan because traced UHCI reads advanced too slowly; no USB error or complete writable FAT32 lifecycle was recorded. See the DM22 report for evidence and limits. No host physical disk was passed to QEMU or modified. DM24 additionally passes a current-source 4Kn USB lifecycle/restart and verifier; 512-byte AHCI 600 MiB, 10 GiB AHCI, and ATA lifecycles; a fresh USB writable lifecycle/restart; USB read-only and hotplug proofs; and a QEMU NVMe read-only registration/restore gate.

## Outcomes through DM25

DM12 reached **Outcome A for the read-only real-controller path**. DM13 reached **Outcome A** for disposable writable QEMU USB. DM14 reached **Outcome A for direct UHCI root-port hotplug containment**: unplug is detected during idle mounts/open handles, active data-out, VFS write, and Sync Cache; stale registrations and views are contained, and replacement devices get fresh identities. DM15 reaches **Outcome A for direct AHCI/SATA shared storage**: QEMU proved controller/port discovery, IDENTIFY, boot protection, shared reads/writes/Flush, common Disk Manager initialization/partition/FAT32 services, VFS persistence, restart rediscovery, and five fresh-image lifecycles with independent verification. DM16 recorded **Outcome C** for its initial sparse/raw NVMe proof. DM17 resolves that reproducible case with a dense raw/writeback QEMU proof profile and reaches **Outcome A for disposable NVMe integrity and the shared lifecycle**; the default production build stays read-only, with write and Flush callbacks requiring explicit build opt-in. DM18 records **Outcome C**: sparse host-image integrity remains unresolved with the revised proof ordering, and three writable USB regression runs timed out in UHCI bulk-IN/CSW. DM19 restores a green current-source retry gate with **5/5** writable lifecycle passes plus successful stress, read-only, hotplug, ATA, and AHCI regressions, but remains **Outcome C** because the DM18 BOT command and timeout cause are unrecovered. DM20 reproduced an active 13-byte CSW timeout in its current-source lifecycle cohort (4/5 pass) at WRITE(10)/tag `0x1BC`; the failed attempt lacked a QEMU trace, and the traced control completed successfully. That phase's failure layer and root cause remain unknown. DM21 achieves **Outcome B**: the targeted historical timeout did not recur in 10/10 current-source lifecycle runs or 10,000 BOT commands; automatic tracing/diagnostics and all current qualification gates passed, but neither that historic failure nor a separate exploratory READ(10)/tag `0x869` QEMU exit has a known cause. DM22 removes the formatter's old rollback-sized geometry cap and proves a 10 GiB AHCI FAT32 lifecycle with high-cluster allocation, restart rediscovery, independent verification, bounded metadata writes, and fixed rollback records, but records **Outcome B** because the then-current USB scan was stopped before a full lifecycle. DM23 reaches **Outcome A for its specified gates**: full scan semantics and bounded memory remain, 3/3 fresh writable USB lifecycles and the additional 600 MiB USB scan/lifecycle/restart verification passed, ATA and both normal and 10 GiB AHCI lifecycles passed, USB 100-cycle/read-only/hotplug proofs passed, and the default NVMe callbacks remain read-only. The tested QEMU UHCI USB rate is about 0.385 MiB/s, so much larger USB scans remain slow; the desktop does not repaint progress while its synchronous format handler runs. The historical DM21 CSW failure remains unknown. DM24 reaches Outcome A for its requested 4Kn FAT32, verification, and regression gates. The default production NVMe build remains read-only. USB hub traversal remains unsupported; AHCI remains limited to direct disks, polling, one command slot, and AMD64. ATA and USB retain their existing shared safety gates. FAT32 partition mounting supports matching 512- and 4096-byte geometry; free space is unknown; repair/recovery and asynchronous VFS are absent. Advanced partition operations remain out of scope. The [DM15 report](DISK_MANAGER_PHASE_DM15_AHCI_STORAGE.md), [DM16 report](DISK_MANAGER_PHASE_DM16_NVME_DURABILITY.md), [DM17 report](DISK_MANAGER_PHASE_DM17_NVME_DATA_INTEGRITY.md), [DM18 report](DISK_MANAGER_PHASE_DM18_NVME_PRODUCTION_GRADUATION.md), [DM19 report](DISK_MANAGER_PHASE_DM19_USB_REGRESSION_RECOVERY.md), [DM20 report](DISK_MANAGER_PHASE_DM20_USB_CSW_CLASSIFICATION.md), [DM21 report](DISK_MANAGER_PHASE_DM21_USB_WRITE_CSW_ROOT_CAUSE.md), [DM23 report](DISK_MANAGER_PHASE_DM23_BLANK_MEDIA_SCAN_SCALABILITY.md), and [DM24 report](DISK_MANAGER_PHASE_DM24_4KN_FAT32.md) record current transport boundaries.

DM25 reached **Outcome A for safe GPT and primary-MBR deletion**: exact identity and confirmation-bound leases, partition-level mount protection and boot disambiguation, bounded rollback, Flush/read-back/rescan, 512-byte AHCI restart persistence with an independent full-image byte diff, deterministic 4Kn GPT/MBR transactions, current-source ATA and USB regressions, and the DM22 10 GiB plus DM24 4Kn FAT32 regressions passed. DM26–DM28 later added the separate Quick Reformat contract and runtime recovery proof. The default production NVMe build remains read-only. The [DM25 report](DISK_MANAGER_PHASE_DM25_PARTITION_DELETE.md) contains the transaction, failure, UI, test, and evidence details.

## DM26 Quick Reformat

DM26 adds a separate, explicitly confirmed FAT32-to-FAT32 **Quick Reformat** contract. It requires supported FAT32 geometry, exact target/table/partition identity, a writable device with trusted Flush, and the existing root/boot/mount/handle protections. It invalidates and verifies both old FAT32 boot signatures before replacing metadata; initializes the full new reserved region, both complete FAT copies, and the full new root cluster; publishes the new primary BPB last; then Flushes, rereads, verifies, removes the retry marker, and rescans. Interrupted writes are reported as incomplete, with identity-bound retry available. Ordinary file-data sectors are deliberately preserved, so Quick Reformat is not secure erase and old content may remain recoverable. The existing blank-media formatter still requires a full zero scan and retains KnownZero rollback. DM26 closed with **Outcome B** while the runtime and broader failure-matrix gates awaited DM27. See the [DM26 report](DISK_MANAGER_PHASE_DM26_QUICK_REFORMAT.md).

## DM27 Quick Reformat runtime qualification

DM27 passes current-source 512-byte AHCI and 4Kn USB Quick Reformat lifecycles through the public production probe/reformat APIs and shared block transports. The 600 MiB AHCI QEMU fixture begins with a labeled FAT32 volume, an old directory, a small file and a deterministic 96 KiB multi-cluster file. Quick Reformat retains the GPT partition identity and extent, replaces the FAT volume ID, removes old paths, preserves both old file-data canaries, publishes a fresh volume label, and supports fresh file write/read plus unmount/remount. A clean QEMU cold restart rediscovers the fresh volume and exact file bytes. The independent host verifier checks GPT copies and CRCs, BPB and backup boot, FSInfo copies, reserved metadata, full mirrored FAT state, root contents, allowed changed sectors, preserved data canaries, and byte-identical post-reformat/cold-restart images. Runtime accounting records 162 reads, 19 writes, four Flushes, 642,560 metadata bytes, zero blank-scan requests, and 64 formatter ticks for this 600 MiB example. The 320 MiB 4Kn USB proof used 4096-byte sectors and reported 90 reads, 15 writes, four Flushes, 827,392 metadata bytes, zero scan requests, and 3,712 ticks; cold restart and independent verification passed with the GPT unchanged, two preserved data canaries, and 33 changed sectors limited to permitted metadata and fresh-file regions.

The formatter now distinguishes `DurableButRefreshFailed` when final metadata is flushed and verified but the runtime partition rescan fails. Current deterministic coverage adds seven removal points with fresh-incarnation retry, replacement-device write protection, preflight and post-commit verification read failures, forced durable-rescan failure, persisted identity-bound marker checks, and the existing corrupt-final-publication case. The 901-check storage suite includes 249 USB checks. Current-source ordinary AHCI and ATA lifecycles, USB writable callbacks, USB read-only, 100 write/Sync Cache/read/restore cycles, and a USB lifecycle with ten mount/write/read/unmount cycles pass. The AMD64 kernel and UEFI x64 Release builds pass; production NVMe write and Flush callbacks remain disabled. Scratch memory is fixed-size: the formatter uses a 1 MiB static scan buffer and two logical-sector buffers up to 4096 bytes each; Quick Reformat does not allocate FAT snapshots.

The interrupted-operation marker occupies one otherwise-unused sector in the partition's reserved region (sectors 8–31), binds to the exact partition/table identity, remains through verification, and is cleared only after the fresh filesystem is durable. Deterministic marker persistence across device re-registration and identity-mismatch rejection pass; cold restart with an actually interrupted marker was not tested. Current-source DM14-style USB hotplug regression passed, including mounted/open-handle detach, reinsertion with fresh incarnations, replacement media, interrupted data-out, and interrupted Sync Cache. The current-source DM25 AHCI deletion regression passed cold-restart GPT rediscovery and independent verification that former partition data and unrelated bytes were unchanged. All 7 USB trace-classifier tests pass. DM27 remains **Outcome B**: the 10 GiB Quick Reformat proof is deterministic only and has no runtime timing; real removal/reinsert during Quick Reformat, cold restart after an actually interrupted marker, and the Disk Manager UI/cache path remain unqualified. See the [DM27 report](DISK_MANAGER_PHASE_DM27_QUICK_REFORMAT_RUNTIME.md) for exact evidence and boundaries. Quick Reformat preserves ordinary data sectors and is not secure erase.

## DM28 Quick Reformat recovery and runtime closure

DM28 closes the 10 GiB runtime and real interrupted-restart gaps. On current-source 512-byte AHCI, a 10,754,195,456-byte FAT32 partition completed Quick Reformat in 1.16 seconds: 403 reads, 36 writes, 5 Flushes, 2,679,808 metadata bytes, and zero blank-scan requests. Both 1,312,768-byte FAT copies were fully cleared; the label and volume ID changed; old paths disappeared; old data canaries were preserved; fresh 96 KiB file I/O, remount, cold restart, and independent byte-level verification passed. A current-source KnownZero boot on the same capacity scanned the entire partition in 82,040 requests (up to 128 KiB), taking 57.24 seconds; blank Format and Quick Reformat remain separate operations with different security properties.

A current-source 4Kn USB QEMU device was removed at `QRF_FAT1_BEGIN` after durable invalidation. QMP acknowledged removal; the operation reported incomplete without claiming success, and a replacement registration received zero writes. The actually interrupted image retained `GXDM26RF` v2 in relative sector 31, with both old BPBs invalid and old FAT/root bytes still unchanged. A new boot rediscovered the marker from that image, prevented automount, exposed explicit Reformat retry, completed the retry and fresh file/remount checks, cleared the marker, and passed post-retry cold restart plus independent verification. Marker negatives now cover disk GUID, partition start/count and GUIDs, and GPT table fingerprint.

VFS file and directory references now use monotonic opaque tokens so a stale closed handle cannot alias a newly opened object after slot reuse. The deterministic 4Kn test rejects old file/directory references after reformat and remount. Disk Manager rescans and reparses the BPB after the service returns; the interrupted state is shown as `Reformat interrupted`, with Mount hidden and explicit retry still available. Action dispatch and confirmation cancellation were source-audited; no guest GUI click-through was run because the QEMU proof is headless and no click harness is configured.

The final-source suite passes **904 checks, 0 failures**, including 249 USB checks; all seven USB trace-classifier tests pass. Post-token production, AHCI QRF, 4Kn interruption, and DM14 hotplug kernels build. The DM14 QEMU hotplug lifecycle was rerun after token hardening and passed stale-handle, reinsertion, replacement, interrupted-write, and Sync Cache removal checks. DM28 reaches **Outcome A** for its specified gates. See the [DM28 report](DISK_MANAGER_PHASE_DM28_QUICK_REFORMAT_RECOVERY.md) for the full accounting, regression inventory, limits, and preserved `out/dm28-*` evidence.

## DM31 Disk Manager UX and operational polish

DM31 clarified destructive action names (`Delete Partition`, `Format FAT32`, `Quick Reformat`) and Initialize Disk confirmation consequences. A current-source guideXOS QEMU guest rendered a disposable degraded three-partition GPT disk in Disk Manager, showing Primary Valid / Backup ArrayCrcInvalid, available Repair GPT action, 512-byte logical sectors, and zero writes at capture. The GUI repair confirmation and Cancel/Confirm click-through could not be completed, so post-repair Healthy refresh, action disappearance, and selection retention remain visually unqualified. DM31 is Outcome B. Details, evidence paths, test/build results, and per-area limits are in the [DM31 report](DISK_MANAGER_PHASE_DM31_UX_OPERATIONAL_POLISH.md).

## DM32 Graphical Repair Qualification

DM32 reaches **Outcome A**. The current-source AHCI512 GUI run exercised Escape, actual Cancel, and actual Confirm; one repair transaction wrote 33 metadata sectors / 16,896 bytes with two Flushes. The same Disk Manager refreshed to Healthy, removed Repair GPT, retained the selected target and partition/gap layout, and remained Healthy after cold restart. Independent verification passed both GPT CRCs, PMBR/GUID/partition preservation, and all nine canaries. The production keyboard fix normalizes PS/2 Tab and Enter and routes Space through the existing widget path. The storage suite passed 978/978; AMD64, `build.bat`, and UEFI x64 Release passed. `build.ps1 -Arch amd64` retains the known unrelated PacMan link failure; three regenerated tracked objects were restored. Existing 4Kn and deterministic safety coverage remains applicable; NVMe writes and Flush remain gated. `.phase` advances to DM32→DM33. See the [DM32 report](DISK_MANAGER_PHASE_DM32_GRAPHICAL_REPAIR_CLOSURE.md) for runtime and build evidence.

### DM33 continuation — deterministic Format activation and Fixture B removal (2026-10-09)

The headless activation blocker was isolated to input delivery and pointer mapping. The guest exposes a relative PS/2 mouse; previous B clicks had not established that the cursor was over the Format control. A disposable launch-only smoke proved normal Disk Manager launch, selected USB Partition 1, real Format options, visible focus on Format FAT32, normal activation, production preflight, and cooperative scanning (4,120,064 read bytes, zero writes, startup Flush only). Fixture B `DM33USB02` then reached 4 MiB / 99 MiB of the real scan (4,775,424 read bytes, zero writes, one startup Flush) before QMP `device_del` removed `usbdisk`; QEMU emitted `DEVICE_DELETED`, the guest logged USB disconnect, and the block node disappeared. B and C remained pristine. The post-removal UI did not expose an explicit old-job terminal result, so B operation settlement and C replacement isolation remain unproven; C was not attached. DM33 remains open with `.phase` at DM32→DM33. See the chronological [DM33 report](DISK_MANAGER_PHASE_DM33_LONG_OPERATION_UX.md) and `out/dm33/continuation-20261009/` evidence.

## DM33 Cooperative Long Operation (prior checkpoint; see continuation below)

Blank FAT32 format now uses a bounded cooperative job advanced by Disk Manager's update loop. It retains exact target identity and the exclusive lease/pin, reports scan bytes and percent, and only permits cancellation before metadata commit. Current-source QEMU evidence proves real Format-widget activation, USB scan progress repaint at 58, 59, 60, 72, and 99 MiB of a 99 MiB partition, successful FAT32 formatting, and read/write mount at `/mnt/disk1-part1`. Independent image verification passes the FAT32 boot/backup/FSInfo structures, mirrored FATs and root cluster. The current-source storage suite passes 987/987; continuation regressions also pass the USB classifier, GPT verifier and DM30 GPT fixture tests.

The 2026-10-06 run passed same-boot VFS create/write/flush/close/reopen/read for `/mnt/disk1-part1/DM33.TXT` on a copy of the successful-format specimen and passed an independent read-only host FAT32 verifier. On 2026-10-07, a subsequent guideXOS boot mounted the same persistence image and read the exact 41-byte file through VFS; the independent verifier passed again. VFS persistence across restart is qualified. The guest was stopped with QMP `quit`; normal OS shutdown was not exercised and is not the reason DM33 remains open. Three fresh 100 MiB zero-partition MBR fixtures remain at the qualified LBA 2048 geometry. Fixture A reached the real production Format flow and cooperative scan; the running Cancel button was visibly keyboard-focusable, but Enter/Space did not activate it before or after the source dispatch change. This is an observed production UI defect. The source change builds in `kernel/core/kernel_apps.cpp`, but runtime activation remains broken. Fixture A remained byte-identical after QMP-quit scan attempts. Real Cancel acceptance and zero-publication-write/Flush proof, KnownZero retry, USB removal/replacement, and close-during-operation remain unqualified; deterministic service tests remain supporting evidence only. A foreign QEMU was detected and, despite the required stop, one additional DM33 QEMU run was launched before work ended; the foreign process was not contacted or terminated. The task-local isolated AMD64 build passed; `build.bat` and UEFI x64 Release results remain from the retained current-source build set; `build.ps1 -Arch amd64` retains the unrelated PacMan linker failure. `.phase` remains DM32→DM33. See the [DM33 report](DISK_MANAGER_PHASE_DM33_LONG_OPERATION_UX.md) and ignored `out/dm33/` evidence for details.

## DM33 continuation — running Format Cancel keyboard repair (2026-10-09)

The current DM33 continuation traced the previously failing running Cancel key path to an identity mismatch: rendering focus was based on a logical focus index, while the activation dispatcher received boolean `true` as a widget ID. The dynamically assigned Cancel ID therefore did not match, so Enter/Space never reached the existing click handler. The fix maps the focus index to the real button widget ID and dispatches Enter/Return/Space through shared visible/enabled Button activation and the ordinary `onWidgetClick` handler. Pointer behavior remains supported. No generic keyboard cancellation flag or proof-only hotkey was introduced.

Regression coverage in `tests/widget_activation_test.cpp` exercises the production dispatcher and focus mapping for Enter, Space, unfocused and disabled controls, single effective cancellation, modal button paths, nonbuttons and pointer textbox dispatch. The full storage suite passes 987/987. A final-source real QEMU Enter action canceled Fixture A's running scan at about 20/99 MiB; the UI reported cancellation before metadata publication. USB accounting was 302 reads / 27,328,000 read bytes, zero writes / zero write bytes, and one startup Flush only (publication Flush delta zero). The pristine disposable image hash was unchanged: `E9E0003823785D751166D45BD346F07A99AB9FB01EF0AAC8438A234FF1B55D01`. A retry visibly restarted at zero progress with new read I/O. Space canceled on the immediately preceding candidate; final-source deterministic Space coverage passes, but a final-candidate Space guest was not run.


The current-source AMD64 candidate and `build.bat` passed; UEFI x64 Release was retained as a kernel-only change. PowerShell AMD64 retains the unrelated PacMan link failure. Current-source runtime Fixture B removal and Fixture C replacement, separately captured commit cutoff, and final individual 4Kn/read-only/NVMe/GPT Repair/Delete inventory remain outstanding. NVMe destructive operations remain disabled (`NVME_WRITE_PROVEN=0`, `NVME_FLUSH_PROVEN=0`). The previous foreign-QEMU ownership breach is documented in the chronological DM33 report. `.phase` remains DM32→DM33 and DM33 is Outcome B pending the required runtime evidence. See [the DM33 continuation report](DISK_MANAGER_PHASE_DM33_LONG_OPERATION_UX.md) and `out/dm33/continuation-20261009/`.

DM33 continuation (2026-10-09): the required start gate was rechecked at `1f8c9f675ef20d5a526b409761a11506329fcf9f`, with a clean tracked tree and `.phase` still DM32→DM33. Final-source real Enter cancellation remains qualified from the preceding continuation, including zero writes, zero publication Flushes, unchanged Fixture A and retry from 0 MiB. Fixture B and C both rehashed to the pristine expected SHA-256. Fixture B booted in an owned QEMU guest and enumerated as a 100 MiB read-write USB MSC; QMP baseline was 36 reads / 30,720 bytes, zero writes and one startup Flush. The headless QMP GUI input path could not establish selected-target/preflight and no Format scan, removal, or replacement was attempted. The owned guest was closed with QMP `quit`; B/C remain unchanged. DM33 remains Outcome B pending B removal during an active scan and C same-capacity replacement isolation, plus remaining closure gates. Details and task-local logs are in [the DM33 continuation report](DISK_MANAGER_PHASE_DM33_LONG_OPERATION_UX.md) and `out/dm33/continuation-20261009/fixture-b-removal/`.

### DM33 — Removal Lifecycle Audit and Observability Preparation (host-only)

The production blank formatter has explicit `SCANNING`, `READY_TO_COMMIT`, `COMPLETED`, `FAILED`, and `CANCELED` states in `Fat32FormatJob`. USB removal marks the exact block registration offline; the cooperative step observes invalidation on the next step or when the current synchronous read returns. The job's lease/pin retains an offline tombstone until cleanup, and registry generation plus registration identity prevents a same-capacity replacement from satisfying the old target. `KnownZero` is private to the formatter and only follows complete scan coverage; cancellation/removal cannot publish partial-scan authorization. The prior B guest had no operation lifecycle serial record, so its disappeared progress UI did not prove terminal settlement.

DM33 adds one-time `[DM33-FORMAT]` serial records for active, invalidation, settled I/O failure, KnownZero publish/consume/invalidate, terminal result and actual ownership release. The formatter test seam now checks duplicate invalidation, a matching-geometry replacement, fresh replacement scanning and the Cancel cutoff at the first metadata write. Current host validation: **988/988 storage checks**, widget activation pass, seven USB trace tests, GPT verifier test and DM30 fixture test pass. Source details, lifecycle evidence matrix and exact remaining B/C guest proof are in the [DM33 continuation report](DISK_MANAGER_PHASE_DM33_LONG_OPERATION_UX.md). `.phase` remains DM32→DM33; DM33 Outcome A and DM34 remain gated on real Fixture B settlement and Fixture C replacement isolation.

### DM33 continuation — launcher smoke and Fixture B access gate (2026-10-09)

The deterministic headless launch smoke now passes using a temporary macro-guarded call to the existing `desktop::launch_app("DiskManager")` resolver after ordinary desktop initialization. Serial logs show the desktop event loop ready, typed resolver dispatch preserving normal behavior, Disk Manager initialization complete, and launch PASS. The actual app window and inventory rendered; QMP Home/Down and Tab/Home/Down selected a disposable USB Partition 1. The screenshot is `out/dm33/continuation-20261009/launch-smoke/selected-usb-partition-final.png`. The designated fixtures were not attached to this smoke guest, no Format dialog was opened, and the temporary launch code was removed from production source; `kernel/core/main.cpp` matches its HEAD blob.

The earlier B attempt's first divergence from successful Fixture A was after desktop readiness: B's host input sequence never called the ordinary app resolver, whereas A used the launch-only hook. This was a headless launch/navigation gap, not proof of a production resolver defect. A fresh Fixture B boot with the qualified hook selected USB Disk 1 / MBR Partition 1 (LBA 2048, 202,752 sectors, 99 MiB, unformatted). The real Format control remained visible, but QMP pointer click events did not open its dialog. No scan or removal was started. QEMU block statistics moved from 40 reads / 32,768 bytes to 46 reads / 35,840 bytes, with zero writes / zero write bytes and one startup Flush total. Fixture B's final SHA-256 remained the pristine expected value. Fixture C was not attached; A/B/C all remain byte-identical. See the appended DM33 continuation report for QMP ownership, screenshot, accidental short-lived duplicate-guest note, exact counter files, and the incomplete acceptance gates. `.phase` remains DM32→DM33 and DM33 remains Outcome B; no commit or push was made.

## DM33 final continuation — 2026-10-10

The application-level Close contract was audited and qualified on disposable Fixture D. Whole-window Close follows the compositor into KernelApp requestClose and DiskManagerApp shutdown. When a Format job is SCANNING or READY_TO_COMMIT, shutdown requests precommit cancellation synchronously. The job reaches Canceled, invalidates any applicable KnownZero token, and releases its exact registration pin before the close request is accepted; the app manager then destroys the terminated app. The Format dialog Escape path is distinct: it cancels and displays the result while keeping Disk Manager open.

The real guest used normal resolver launch and GUI input to start Format. While the cooperative scan was at 27%, Alt+F4 produced the real desktop close-request record. Format operation 0x5 / target 0x01 / registration 0x2 logged terminal Canceled / canceled-before-publication, then ownership release pin=unwound, then close accepted. There were no later job records; the window disappeared; QMP remained running and kernel heartbeat progressed. D block counters show no writes and no additional Flush; its final hash is unchanged. Complete logs and screenshots are under out/dm33/continuation-20261010/d-close-test/.

Fixture B removal is qualified from retained evidence: operation 0x5 / target 0x01 / registration 0x2 failed its synchronous read with BLOCK_ERR_NO_MEDIA, reached terminal Failed, and released its pin. No KnownZero was published and no old-job work followed release. Fixture C was registered in the same guest as usbdiskc / #block1323 / DM33USB03 with registration 5, distinct from B's 2; idle reads, writes, and Flush deltas were zero. B, C, and D hashes are unchanged.

The storage suite passes 989 checks / 0 failures after one focused read-only cooperative-admission regression. The retained exact-HEAD baseline before that test was 988/988. Named regressions for 4Kn, read-only, NVMe gated write/Flush, GPT Repair, Delete Partition, Quick Reformat, duplicate operation, immutable target, KnownZero invalidation, and cancellation cutoff are itemized in the final acceptance matrix. NVME_WRITE_PROVEN=0 and NVME_FLUSH_PROVEN=0.

Exact-HEAD AMD64 kernel (with isolated output), build.bat, and UEFI x64 Release builds all passed. Artifact hashes and logs are recorded in docs/DISK_MANAGER_PHASE_DM33_LONG_OPERATION_UX.md and out/dm33/continuation-20261010/. PowerShell AMD64 remains blocked by the separate PacMan Native ELF undefined symbols pacman_audio_load_resources and pacman_audio_submit; no PacMan changes were made. The copied B/C ESP build identity was stale, but QEMU argv, actual kernel hash, owner manifest and a 164-object comparison reconcile the runtime artifact to the HEAD-plus-resolver-hook candidate; only arch/boot.o, arch/native_elf_call.o and core/main.o differ from the clean exact-HEAD build, with formatter/app/block/USB objects identical.

The temporary resolver launch hook remained in isolated proof output only. kernel/core/main.cpp is byte-identical to its HEAD blob, and the production AMD64/UEFI artifacts were rebuilt without the hook. No production storage or USB code changed. DM33 is complete; .phase is advanced to DM33 / DM34. The historical entries above remain chronological and describe earlier pending states.

## DM34 continuation 1 — host-only partition wipe foundation

DM34 begins with a production cooperative zero-overwrite engine for one validated selected partition. It reuses immutable target identity, registration pinning, the shared destructive-operation lease, the validated MBR/GPT parser, partition mount and boot checks, checked block writes, and the transport Flush result. The new `PartitionWipeJob` writes one bounded batch per step, revalidates registration and partition-map identity before each batch, keeps progress below 100% until durability succeeds, and retains Stop/failure range details. NVMe and entire-device ranges are denied; no GUI or QEMU work is part of this host-only continuation. `KnownZero` remains private to FAT32 formatting and is not produced by wiping.

The source audit, exact transport allowlist, zero-overwrite terminology, boot/mount policy, partial Stop/failure semantics, future GUI confirmation wording, entire-disk boundary, and host qualification are in the [DM34 phase report](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md). The new implementation is `kernel/core/partition_wipe.cpp` and `kernel/core/include/kernel/partition_wipe.h`; deterministic cases use the existing in-memory `FakeDisk` harness in `tests/storage_manager_test.cpp` and are wired by `scripts/run-storage-manager-tests.ps1`.

The storage manager suite expands from the accepted DM33 baseline of 989 checks to **1006/1006** with 17 focused wipe checks. The focused MBR and GPT fixtures verify all bytes outside the chosen partition; the 512-byte and 4096-byte tests cover logical geometry and a shortened final batch. Read-only, NVMe, boot/system, busy mount, duplicate lease, Stop, write/Flush failure, removal, duplicate removal, and same-capacity replacement checks pass. The isolated AMD64 kernel, `build.bat`, and UEFI x64 Release builds pass. `build.ps1 -Arch amd64` stops at the known unrelated PacMan native ELF linker errors for `pacman_audio_load_resources` and `pacman_audio_submit`; generated PacMan objects were restored and no PacMan source was changed. See the [DM34 phase report](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md) for qualification details. `.phase` remains DM33→DM34; this continuation is Outcome B and does not close DM34.

DM34 continuation 2 integrates **Wipe Partition** into the existing Disk Manager modal and action widgets. It requires typing `WIPE` and explicit final activation, captures and revalidates the exact device registration plus partition and table identity, reports engine counters, routes Stop through the production job API, and keeps the app alive until a stopped job settles on close. Host UI/policy checks and widget-dispatch checks pass. Disposable MBR Stop and completion images plus a byte-level host verifier are prepared in ignored `out/dm34/partition-wipe/`; QEMU was not launched because the required prelaunch ownership check found a foreign QEMU process. The GUI continuation is Outcome B — evidence incomplete pending exclusive QEMU access, both guest runs, and actual post-image verification. Details and exact fixture hashes are in [the DM34 phase report](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md). `.phase` remains DM33→DM34; DM35 and entire-disk erase have not started.

DM34 continuation 3 performed the missing real-QEMU partition tests and host-side independent verification. The prior foreign QEMU owner was rechecked by current process information and left untouched; it did not occupy the lane during this run. Three guests ran sequentially on the exclusive lane using the accepted kernel SHA-256 `A210E38342740125F5A8895041DB2F6367EA18D7B9381C863D0AC1A569DFD111`, the ordinary production desktop and Disk Manager, and only disposable USB raw images. The normal UI showed and confirmed USB serial `DM34STOP01`, `DM34COMP01`, or the separate close-check `DM34CLOS01`, Partition 1, 256 MiB, LBA 2048–526335; exact typed `WIPE` and explicit final widget activation preceded every operation.

The Stop run ended through the real **Stop Wipe** control after 75,497,472 bytes had been written. It reported **Stopped**, 28%, successful Required Flush, and partial data loss. QMP recorded 576 writes, 75,497,472 bytes, two Flushes total and no failed/invalid I/O. The independent stopped-mode verifier found the same number of target bytes changed and all 8,044,544 out-of-range bytes unchanged; post-image SHA-256 `9a55a7b32e63054eb1b65642062ccbfab0a39470a1bba828ec246f68954984d0`.

The separate full-completion run reached **Completed**, 100%, and successful Required Flush. QMP recorded exactly 2,048 writes / 268,435,456 bytes and two Flushes total with no failed/invalid I/O. The independent complete-mode verifier found all 268,435,456 target bytes zero and preserved all 8,044,544 bytes outside the target, including the table, neighbor and guards; unexpected outside differences were zero. The final image SHA-256 is `52fcf2bfa1b56d51d320643be629c892f2ee0fee354d4a7b10975ca179827927`.

A third pristine disposable clone qualified the runtime close guard. Normal Alt+F4 during an active wipe left the app alive until Stop settled, reported 19,922,944 bytes / 7%, successful Flush and possible partial data loss, and showed no further writes over two seconds. A second Alt+F4 closed the terminal app window. Its independent stopped-mode verifier passed with all out-of-target bytes preserved. QEMU ownership manifests, progress records, screenshots, QMP counters and verifier outputs are retained under ignored `out/dm34/continuation-3/`; fixture images and pristine preimages are under ignored `out/dm34/partition-wipe/`.

No production source or launch hook changed. `kernel/core/main.cpp` matches its starting Git blob; exact-source host qualification remains **1,037/1,037**, widget activation PASS, USB 7/7, GPT 1/1, DM30 fixture 1/1, verifier self-tests 3/3, AMD64 kernel PASS, `build.bat` PASS and UEFI x64 Release PASS. PowerShell AMD64 retains only the previously known unrelated PacMan Native ELF link errors; PacMan is unchanged. NVMe write/Flush gates remain disabled. This is **Outcome B — `DM34_PARTITION_GUI_QUALIFIED`**; `.phase` remains DM33→DM34. Whole-disk erase remains outstanding; secure erasure and DM35 have not started. See the [continuation 3 phase report](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md#continuation-3--real-qemu-partition-wipe-gui-qualification) for exact process, UI, operation, and byte-verification evidence.

## DM34 continuation 4 — host-only whole-disk erase foundation

The new `kernel/core/whole_disk_erase.cpp` / `kernel/core/include/kernel/whole_disk_erase.h` API accepts only explicit all-addressable-sector scope; it does not accept arbitrary ranges. It validates a complete MBR/GPT map and fail-closed boot/root, mounted-child, transport, write and Flush policy before the first write. It revalidates the exact pinned registration and immutable capacity before every bounded batch, then deliberately stops consulting the partition map after any write attempt because LBA 0 and the GPT copies are part of the erase extent. The shared global destructive-operation lease conflicts with Partition Wipe, Format, Quick Reformat, Delete, GPT Repair, duplicate erase and mount creation. NVMe remains disabled; no GUI control or confirmation dialog was added.

The initial inactive-media policy protects MBR active flags and recognized GPT boot/system partitions, and denies ambiguous NTFS, generic Microsoft Basic Data, unknown map/type and system-labelled media. Whole-disk Stop, partial failure, removal/replacement, progress and durability state are observable through the production job result. Tests use only in-memory `FakeDisk` media and compare full MBR/GPT images, including unallocated sectors and the final LBA. Focused whole-device cases pass **34/34**; the full storage suite expands from 1,037 to **1,071/1,071 PASS**, while existing Partition Wipe cases remain at 17. AMD64 kernel, `build.bat`, and UEFI x64 Release pass. PowerShell AMD64 retains the known unrelated PacMan Native ELF link failure (`pacman_audio_load_resources`, `pacman_audio_submit`); PacMan was not changed. No QEMU or physical media was used. The future GUI confirmation and QEMU gates are recorded in the [DM34 phase report](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md). `.phase` remains DM33→DM34; DM35 has not started.

DM34 continuation 5 adds **Erase Entire Disk** as a separate Disk Manager action. Only a deliberately selected disk row can open it; partition and unallocated rows cannot imply parent-device consent. Protected disks remain visible with the production engine's eligibility reason. A read-only engine probe supplies eligibility using the same admission validator as the real begin path. The GUI further requires a unique stable printable serial, captures exact registration/provenance/capabilities/geometry and validated partition-layout fingerprint, then requires typing `ERASE <SERIAL>` and a separate final activation. The initial final button is disabled, Enter in the text field cannot start erase, and both keyboard and pointer final activation use ordinary widget dispatch. Fresh engine revalidation occurs immediately before the whole-device API admission.

The running modal is driven by actual engine counters and Flush state, exposes **Stop Erase**, and retains the accepted close guard until Stop/finalization/ownership release safely settle. It uses the immutable job target after LBA 0 or GPT metadata may have disappeared and refreshes inventory only after terminal settlement, without automatic initialization. New host checks cover 37 whole-disk UI/operation policy cases and 8 widget-dispatch assertion groups. The expanded suite passes **1,108/1,108**, including 34 whole-disk engine checks, 17 Partition Wipe engine checks, 31 existing wipe UI checks, and 37 new whole-disk UI/operation checks; widget activation, USB 7/7, GPT 1/1, and DM30 fixture 1/1 also pass. AMD64, `build.bat`, and UEFI x64 Release all pass with NVMe destructive proof flags disabled. The separate `build.ps1 -Arch amd64` path stops at its previously documented unrelated PacMan Native ELF undefined symbols `pacman_audio_load_resources` and `pacman_audio_submit`; three tracked generated PacMan object files it rewrote were restored to their clean-gate contents, with no PacMan source or package output changed. No QEMU or physical storage was used. `.phase` remains DM33→DM34. The guest plan recorded after continuation 5 is in the [DM34 phase report](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md#next-runtime-acceptance-plan-as-of-continuation-5); continuation 6's attempt and remaining gates are recorded below.

DM34 continuation 6 attempted the whole-disk GUI qualification on two sequential, exclusively owned QEMU 11.0.0 guests using the exact-HEAD AMD64 kernel SHA-256 `24ADB91B79B63B24657EB69AD5D1DBD120A0C63188033AA66667C9FF582C444D`, matching the candidate ESP kernel; UEFI x64 Release bootloader SHA-256 `B6DE6EBBC595E688E6CBBF207A005A7B5CB2F1AD3B9D89D3E8E6AECC135835B2`. NVMe proof flags remained zero, no launch hook was used, and only dedicated USB raw fixtures were attached. Six disposable images (each 307,200,000 bytes, 512-byte sectors, 600,000 sectors, last LBA 599,999) with distinct serials, inactive two-partition MBR layouts, nonzero metadata/partition/gap/tail/final-LBA patterns, and pristine preimages are recorded in ignored `out/dm34/whole-disk-erase/fixture-manifest.json`.

Both guests reached the desktop, but PS/2, QMP keyboard/pointer, tablet, HMP pointer, and explicit named-VGA QMP input attempts did not activate widgets. No Disk Manager window or confirmation dialog opened, and no erase was admitted. Target QMP counters showed zero writes; one boot-time target Flush occurred before the desktop baseline, with zero write/Flush deltas during the measured interval. After QEMU exit and image release, the `DM34SAFE01` test image remained byte-identical to its preimage, SHA-256 `c0db142bc92cf752922d0d82b5e0ce47983d216987632cb217612d93a8a20225`. This establishes no writes occurred in the attempted guest session; it does not establish GUI confirmation rejection or boot/system-media protection. Partial Stop, full erase and whole-image zero verification, post-erase inventory refresh, application Close, and device-loss/replacement identity remain unqualified. Exact PIDs, QMP endpoints, process/image ownership manifests, serial captures, screenshots, counters, and verifier output are retained in that ignored directory. The [DM34 phase report](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md#dm34-continuation-6--real-whole-disk-gui-acceptance-attempt) records the run and fixture hashes. This is **Outcome B** due to headless input failing to reach widgets without a demonstrated production defect; `.phase` remains DM33→DM34 and DM35 is not ready.

DM34 continuation 7 compared the retained working DM33 and DM34 Partition Wipe input traces with continuation 6. QEMU 11.0.0, the `pc` machine, UHCI/implicit PS/2 devices, standard VGA, headless display, and 1280×800 captures matched the successful DM34 run. Real artifact differences include explicit WHPX versus omitted acceleration in the DM33 argv, distinct firmware/bootloader/kernel hashes, and a temporary USB tablet attempt. The successful paths used HMP through QMP (`human-monitor-command`) with `mouse_set 2`, screenshot-guided relative `mouse_move dx dy`, and QMP qcode key-down/key-up pairs. The continuation-6 helper instead exposed HMP mouse movement arguments as `x/y`, although QEMU's captured HMP help specifies `dx dy`; this is a plausible coordinate mismatch, not a verified cause, because its invocation values and a successful follow-up were not obtained.

At the required prelaunch check, foreign QEMU PID `17980` from `D:\dev\guideXOSServerV1.1_DOTNET_SUPPORT` owned the lane at QMP `127.0.0.1:62980`. Work stopped without connecting to it or launching a DM34 guest. The `DM34SAFE01` image was rehashed after abort and still matched its pristine SHA-256; no device was attached and no erase was attempted. Continuation 7 is **Outcome B — `BLOCKED_BY_FOREIGN_QEMU`**. Pointer/keyboard activation, Disk Manager launch and selection, whole-disk confirmation/rejection, and guest-side no-write counters remain open; `.phase` remains DM33→DM34. See the [continuation 7 record](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md#dm34-continuation-7--qemu-desktop-input-recovery-blocked-by-foreign-owner) and ignored `out/dm34/whole-disk-erase/input-recovery/preflight-blocked-foreign-qemu.json`.

After the user confirmed the lane was clear, the retry used one owned QEMU 11.0.0 guest with `-accel whpx`, `pc,usb=off`, UHCI plus implicit PS/2 keyboard/mouse, and `-vga std -display none`. The actual retry confirmed a harness batching defect: combined relative X/Y input and batched text were acknowledged by QMP but did not reach the guest widgets reliably. Separate bounded relative-axis events and paced key/button down/up events visibly moved the pointer, opened Start, launched production Disk Manager, selected the actual `DM34SAFE01` parent disk, opened the whole-disk confirmation, and entered both empty, incorrect, and correct phrases without activating the final Erase button. The confirmation showed 292.9 MiB, 512-byte sectors, and LBA 0–599999. The target's measured QMP write, byte, and Flush deltas were all zero; the released image and pristine preimage both hash to `C0DB142BC92CF752922D0D82B5E0CE47983D216987632CB217612D93A8A20225`. No production input defect or temporary hook was found. The focused QMP helper tests pass 5/5 and image-verifier self-tests pass 3/3; the retained exact-source storage/build evidence remains 1,108/1,108 with AMD64, `build.bat`, and UEFI x64 Release passing. The tracked harness and detailed evidence are documented in the [DM34 phase report](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md#retry-after-the-lane-cleared--input-and-confirmation-smoke) and ignored `out/dm34/whole-disk-erase/input-recovery/retry-20261011-known-good-vga/`. This retry is **Outcome B — `DM34_GUI_INPUT_READY`**, a preparation milestone only; partial Stop, full erase and independent zero verification, active-erase Close, and any remaining bounded identity/removal gates remain for the next DM34 continuation. `.phase` remains DM33→DM34; DM35 has not started.

DM34 continuation 8 reused the paced QMP helper to launch Disk Manager, select the actual `DM34STOP01` USB disk, enter `ERASE DM34STOP01`, and separately activate the production whole-disk action. The UI reached a truthful **Stopped** result at 98% (`301,989,888` successful bytes / `589,824` sectors), with required Flush successful. QMP recorded 2,304 writes, a single finalization Flush delta, and no write/Flush failures. After QEMU exit and exclusive image release, independent full-image comparison found one changed LBA run from 0 through 589,823, `5,210,112` nonzero bytes remaining, and post-image SHA-256 `d6395a42e89f3b843f841e9284e5b2b1cda73fb94bccfc3212f7d84c8bcfb824`. The initiating stop event is ambiguous: pointer activation of **Stop Erase** was not visibly proven, and an Alt+F4 sample initially still showed Running. This run therefore does not qualify the dedicated Stop button or application-Close lifecycle. Before launching the separate FULL fixture, a foreign QEMU PID `27516` (`q35`, TCG, 128 MiB) appeared in the process census. It was not contacted; the FULL guest and subsequent Close/removal/replacement guests were not launched. The continuation is **Outcome B — `BLOCKED_BY_FOREIGN_QEMU`**; `.phase` remains DM33→DM34, DM35 is not ready, and no production correctness defect was demonstrated. Full details and evidence are in the [DM34 continuation 8 report](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md#dm34-continuation-8--partial-whole-disk-run-remaining-tests-blocked-by-foreign-qemu).

DM34 continuation 9 retried on the clear exclusive QEMU lane using the accepted kernel/ESP hashes and only manifest-verified disposable images. It qualified the real GUI full-device erase through all 600,000 sectors, successful required Flush, terminal Completed, responsive post-erase inventory, and exhaustive zero verification of all 307,200,000 bytes including LBA 0 and final LBA 599,999. Separate real Alt+F4 on `DM34CLOSE01` settled to Stopped with successful Flush before window closure; separate removal of `DM34REMOVE01` reached Failed before `DM34REPL01` was attached, with zero replacement writes and a passing unchanged-image verifier. A safe root-disk guest observation showed `This device backs the running root volume`, boot provenance protected, no confirmation dialog, and zero target write/Flush deltas. The separate STOP fixture had real progress and a successful partial terminal result/Flush, but the screenshot did not prove that the dedicated Stop Erase button caused settlement; Alt+F4 cleanup did. Therefore the continuation remains **Outcome B**, and `.phase` stays DM33→DM34. No production source changed, so exact-source **1,108/1,108** and the accepted AMD64, `build.bat`, and UEFI x64 Release results remain valid. Details, hashes, and independent verifiers are in the [DM34 phase report](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md) and ignored `out/dm34/whole-disk-erase/runtime-*-20261011-01/`, `runtime-removal-replacement-20261011-01/`, and `runtime-root-protection-20261011-01/` evidence directories.

## DM34 final acceptance — dedicated Stop Erase and phase closure

The final dedicated Stop attempt used a fresh STOP04 USB image and the normal Start Menu/Disk Manager flow. The user selected the parent disk, confirmed the complete LBA 0–599999 range with exact `ERASE DM34STOP04`, and separately activated the final Erase button. During real Running progress, Tab focused the Stop Erase widget (ID 12); Enter reached its normal focused-button dispatcher and handler, which logged an accepted engine Stop request. The job reached truthful terminal Stopped after 65,536 sectors / 33,554,432 bytes, completed required Flush, confirmed durability, and released operation ownership. The UI warned of partial data destruction and remained responsive.

The released image retained its original length and independently verified as partial: one changed run LBA 0–65,535, `273,645,568` nonzero bytes remaining, final SHA-256 `fe717690a17ce3e2536f4caf73b80336b0e8fa9eec3890d210465d75ff66c2fe`. The source fix closes the running Tab-navigation mismatch between the ordinary running dialog and the separate whole-erase running state, and gives keyboard focus visible feedback. STOP03 remains documented as an unsuccessful dedicated activation followed by Alt+F4 cleanup; it is not counted as acceptance.

Current-source verification passes **1,110/1,110** storage checks, including whole-disk engine **34/34**, whole-disk UI/operation **39/39**, and Partition Wipe **17** checks, plus widget activation, USB/GPT/DM30 checks. AMD64 kernel, `build.bat`, and UEFI x64 Release builds pass with NVMe write and Flush proof flags disabled. Detailed runtime and build provenance are in the [DM34 phase report](DISK_MANAGER_PHASE_DM34_WIPE_AND_ERASE.md#dm34-continuation-9--dedicated-stop-erase-activation-and-final-phase-closure) and its ignored `out/dm34/whole-disk-erase/dedicated-stop-20261011-03/` evidence directory. `.phase` now marks DM34 complete and DM35 next. Stop can leave partial data destruction; it is not restoration, secure erase, or sanitization.

## DM35 continuation 1 — read-only surface verification foundation

The accepted DM34 closeout and repository roadmaps did not assign a different DM35 objective, so the proposed scope was adopted after checking branch refs and registered worktrees. `kernel/core/surface_verification.cpp` and `kernel/core/include/kernel/surface_verification.h` add a cooperative bounded-range engine over `read_sectors_safe` → `block::read_sectors_checked` → the existing transport read callback. Admission captures immutable target identity and range, validates capacity/geometry/read capability, takes the shared storage-operation lease, and pins the exact registration. Every step performs at most one request; requests are capped at 128 KiB and ATA PIO uses one sector per step. There is no GUI or second scheduler/device manager.

The read-only device need not expose writes or Flush. The engine issues no write, Trim, Discard, Format, repair, erase, Flush, or `KnownZero` publication. It uses first-error fail-fast semantics with no retry: the exact failed request range, block status, and matching transport diagnostic are retained without calling every sector in a failed batch bad. Progress counts successful readable requests only. Stop settles the current synchronous read, starts no next batch, reports the unverified remainder, and releases ownership. Offline pinned tombstones and registry-generation/identity revalidation prevent an old job from continuing on replacement media. Existing destructive boot/root and mount protections remain unchanged; this read-only engine does not require writable or unmounted media and performs no automatic mount action.

The focused host scan suite passes **48/48** checks for 512-byte and 4Kn coverage, bounded partition extents, overflow/geometry, read-only admission, read errors, Stop, conflicts, ownership release, removal/replacement, no writes/Flush, and byte-identical fixtures. The full storage suite passes **1,158/1,158**; widget activation, USB trace classification **7/7**, GPT verifier **1/1**, and DM30 fixture verifier **1/1** pass. AMD64 kernel, `build.bat`, and UEFI x64 Release builds pass with `NVME_WRITE_PROVEN=0` and `NVME_FLUSH_PROVEN=0`. No QEMU or physical media was used. Continuation 2 now integrates **Verify Entire Disk / Verify Partition** into the production Disk Manager using immutable registration/range binding, real engine progress, Stop Scan widget ID 12, safe Close settlement, and distinct terminal results. Its 34 GUI checks and the expanded **1,192/1,192** full suite pass; AMD64 kernel, `build.bat`, UEFI x64 Release, USB trace 7/7, GPT 1/1, and DM30 fixture 1/1 pass. `build.ps1 -Arch amd64` still stops at the unrelated PacMan undefined symbols `pacman_audio_load_resources` and `pacman_audio_submit`; PacMan was not changed and its tracked generated outputs were restored. No QEMU or physical media was used. `.phase` remains `last_completed=DM34`, `next_expected=DM35`; real GUI transport scans and the A–G guest acceptance campaign remain for the next DM35 continuation. The full audit, source integration, exact evidence, and deferred QEMU contract are in the [DM35 surface verification report](DISK_MANAGER_PHASE_DM35_SURFACE_VERIFICATION.md).

## DM35 continuation 3 — guest campaign blocked before launch

The exact starting branch/HEAD and DM34→DM35 phase were verified, and an isolated AMD64 guest kernel was freshly built with NVMe write/Flush proof flags zero. The matching ESP, bootloader, and QEMU 11.0.0 hashes plus eight fresh 307,200,000-byte disposable fixtures are recorded in the [DM35 phase report](DISK_MANAGER_PHASE_DM35_SURFACE_VERIFICATION.md#continuation-3--exact-head-candidate-prepared-guest-lane-blocked) and ignored `out/dm35/surface-verification/`. Before the first guest launch, the mandatory QEMU census found foreign PID 25712 from `D:\dev\pacman` hosted-soak run `pacman-soak-76ecb7e9780b4c968dc43e1fcca9418c`, QMP `127.0.0.1:51917`. Its owner was confirmed from the command line and run manifests; it was left untouched. No DM35 guest launched and all eight fixture hashes still match their initial hashes. This is **Outcome B — `BLOCKED_BY_FOREIGN_QEMU`**; `.phase` remains `last_completed=DM34`, `next_expected=DM35`. The A–G guest gates, scan-specific QMP/LBA evidence, and runtime UI/input checks remain open. Accepted host evidence (48/48 engine, 34/34 GUI, 1,192/1,192 storage suite) was retained without rerunning it. Exact preflight ownership, candidate provenance, fixture manifest, and remaining gates are in the phase report.

## DM35 continuation 4 — A–D real-QEMU results and remaining guest gates

The next runtime campaign used QEMU 11.0.0 headless (`-display none`), WHPX, and the provenance-matched kernel/ESP. A (`DM35DISK01`) completed the real Start Menu whole-disk scan across LBA 0–599,999 with exact 600,000-sector READ(10) coverage and an unchanged image hash. B (`DM35PART01`) completed MBR Partition 1 over LBA 2,048–182,047 with 180,000-sector bounded coverage and an unchanged image hash. C (`DM35STOP01`) used Start Menu, focused Stop Scan widget 12, settled at 11,776/600,000 with the remainder explicitly unverified, released ownership, and showed no later read batch; its image hash remained unchanged. D (`DM35CLOSE01`) accepted Alt+F4 during active progress and safely settled before the window closed; its image remained unchanged, but Disk Manager was opened through a guest shell fallback, so the required Start Menu launch path remains a limitation for D. No source changed and accepted host regressions/builds were retained without rerun.

Two E attempts (`DM35REMOVE01`) did not reach a verification scan because paced PS/2 input could not reliably activate the intended Start Menu row; the same-capacity replacement was never attached. Both E fixtures were released with pristine hashes and QEMU/QMP fully exited. A foreign QEMU seen after D cleanup was left untouched; a later census showed the lane clear before the E attempts. Guest removal/replacement, read-error injection, and read-only admission (E–G) remain unqualified. This is **Outcome B — evidence incomplete**; `.phase` remains DM34→DM35 and DM36 has not started. Full PIDs, ranges, counters, hashes, screenshots, and limitations are in the [DM35 surface verification report](DISK_MANAGER_PHASE_DM35_SURFACE_VERIFICATION.md).

## DM35 final acceptance — read-only surface verification

DM35 reached **Outcome A — accepted** after Continuation 5 completed D launch/Close reconciliation, E active USB removal and same-capacity replacement isolation, F real guest read-error classification, and G a complete read-only USB scan. The earlier A/B/C results remain accepted. E proves the original job reached Failed and released ownership before a fresh `DM35REPL01` registration was scanned or used; no replacement scan was started. F shows a one-shot injected `BLOCK_ERR_IO` request without falsely identifying each sector in the failed batch. G completed 600,000/600,000 sectors on a QEMU block backend with `readonly=on`, zero scan-attributable writes, unmaps, or Flushes, and an unchanged image. The D shell launcher was reconciled to the exact shared Start Menu resolver, factory, app window, and deferred Close lifecycle, so no cosmetic retry was needed.

The focused 48/48 engine checks, 34/34 GUI checks, 1,192/1,192 storage suite, USB/GPT/DM30/widget checks, AMD64 kernel, `build.bat`, and UEFI x64 Release results remain valid because production source did not change. Full process/device/source provenance, QMP deltas, trace coverage, screenshots, image hashes, and the remaining known unrelated PacMan link issue are recorded in the [DM35 phase report](DISK_MANAGER_PHASE_DM35_SURFACE_VERIFICATION.md). `.phase` now records `last_completed=DM35` and `next_expected=DM36`; DM36 implementation has not started.

## DM36 continuation 1 — FAT32 metadata integrity foundation

The first DM36 continuation adds a cooperative, bounded, read-only FAT32 metadata checker for an explicit unmounted partition. It binds a parsed MBR/GPT selection and table identity to the exact registered device incarnation, registry generation, partition extent, and sector size; obtains the existing shared operation lease and exact-registration pin; performs at most one checked read request per step; caps FAT comparison chunks at 32 KiB; and releases ownership exactly once on terminal paths. It checks primary and backup boot metadata, BPB/layout arithmetic, FSInfo signatures and conservative hints, FAT reserved entries and copy consistency, and cluster/data-region bounds. It supports 512-byte and 4Kn volumes and records bounded findings with LBA/range and expected/observed data. There is no write, Flush, Trim, Discard, format, repair, mount/unmount, or KnownZero path.

The deterministic focused suite passed 80/80 and the full storage suite passed 1,272/1,272, including DM35 engine regressions, existing DM34 operations, GUI policy, widget activation, USB trace, GPT, and DM30 fixture verifiers. The AMD64 kernel build passed with `NVME_WRITE_PROVEN=0` and `NVME_FLUSH_PROVEN=0`. See [the DM36 phase report](DISK_MANAGER_PHASE_DM36_FAT32_INTEGRITY.md) for the authoritative-scope check, full audit, fixture coverage, remaining build results, and deferred work. This does not complete DM36: chain/allocation/directory analysis, Disk Manager GUI, and QEMU acceptance remain future work. `.phase` remains DM35→DM36.

## DM36 continuation 2 — bounded FAT32 structural integrity

The existing read-only FAT32 checker now follows cluster chains, walks root and subdirectories, validates VFAT entry sequence/checksum/type/cluster fields, checks directory references and file-size chain capacity, detects cycles and cross-links, and reports grouped orphan allocations after directory coverage completes. It follows the BPB-selected active FAT when mirroring is disabled. Fixed resource ceilings bound cluster ownership tracking, queued directories, depth, entries, file chains, structural reads, total read count, and total requested bytes; hitting a coverage ceiling returns an incomplete result. The job retains exact registration and partition binding, checked partition-contained reads, at most one read request per step, safe Stop handling, the existing operation lease, and zero write/Flush/Trim/Discard/format/repair/mount operations.

The focused DM36 suite passes **202/202** and the full storage suite passes **1,394/1,394**. AMD64 kernel, hosted `build.bat`, and UEFI x64 Release builds passed with NVMe write/Flush proof disabled. The requested top-level `build.ps1 -Arch amd64` remains blocked at the unrelated PacMan Native ELF undefined symbols `pacman_audio_load_resources` and `pacman_audio_submit`; PacMan source was not changed and its three rewritten tracked object files were restored. The UEFI run's tracked `ESP/build-identity.txt` was also restored. No QEMU or physical media was used. Disk Manager GUI integration and guest acceptance remain outstanding, and `.phase` remains DM35→DM36. See the [DM36 phase report](DISK_MANAGER_PHASE_DM36_FAT32_INTEGRITY.md) for limits, fixtures, exact build outcomes, and scope boundaries.

## DM36 continuation 3 — production FAT32 integrity GUI

The production Disk Manager now launches the existing read-only `fat32_integrity` engine from a selected supported MBR FAT32 or GPT Microsoft Basic Data partition. It presents an explicit captured-target confirmation, revalidates the exact registration, capabilities, parsed partition table, selected partition, mount state, and storage-operation lease before Start, and rejects mounted, busy, unreadable, invalid, or changed targets. Candidate selection is based on partition type so damaged boot metadata remains diagnosable. The UI never mounts, unmounts, repairs, or writes the filesystem.

The app advances one checker step per update and displays actual engine stage/counters, read errors, stored finding details, and finding-capacity overflow. Previous/Next finding controls, pointer and keyboard activation, Stop Check, and deferred Close settlement are integrated with production widget dispatch. Widget IDs are verified at initialization: Check FAT32 20, Start Check 11, Stop Check 12, Previous 21, Next Finding 22, Close 12. The engine remains bound to its captured device and partition through removal/replacement.

The expanded DM36 metadata/structural group passes **259/259**, including the previously accepted 202 checker cases; the new GUI group passes **31/31**. The complete storage suite passes **1,482/1,482** with zero failures, including 249 USB checks. The isolated AMD64 kernel build and UEFI x64 Release bootloader build passed; `build.bat` passed and its prior ignored executable was restored byte-for-byte. The separate `build.ps1 -Arch amd64` attempt still stops at the unrelated PacMan Native ELF undefined symbols `pacman_audio_load_resources` and `pacman_audio_submit`; all seven tracked generated PacMan files were restored. No QEMU or physical media was used. DM36 is **Outcome B — `DM36_GUI_READY`** for host integration and validation; guest/QEMU acceptance remains deferred. `.phase` is unchanged at `last_completed=DM35`, `next_expected=DM36`. See [the DM36 phase report](DISK_MANAGER_PHASE_DM36_FAT32_INTEGRITY.md) for detailed evidence and limits.

## DM36 continuation 4 — guest acceptance blocked by foreign QEMU

The repository remained at the expected DM36 GUI commit with a clean worktree and `.phase` at DM35→DM36. Before launching a guest, the repeated QEMU census found a WHPX guest owned by the sibling `D:\dev\guideXOSServer` project (PID 22092, QMP `127.0.0.1:58312`). Its endpoint was not contacted and the process was left untouched. No DM36 guest or fixture was launched or created. This continuation records **Outcome B — `BLOCKED_BY_FOREIGN_QEMU`** and retains the already accepted 259/259 checker checks, 31/31 GUI checks, 1,482/1,482 storage suite, and build results without rerunning them. The isolated DM36 kernel and UEFI Release bootloader hashes are recorded in the [DM36 report](DISK_MANAGER_PHASE_DM36_FAT32_INTEGRITY.md); the current workspace ESP still contains different kernel and bootloader files, so a matching candidate ESP must be assembled and verified before guest qualification. Gates A–H remain open and DM37 is not ready.

## DM36 continuation 5 — clean guest case passed; remaining gates blocked by foreign QEMU

The private ESP under `out/dm36/fat32-integrity/runtime/esp/` now matches the isolated AMD64 kernel (`96EC935C…9136C870`) and UEFI x64 Release bootloader (`30CAF50C…4238F7`) byte-for-byte. The clean disposable 600 MiB GPT/FAT32 fixture passed the real production Disk Manager check: the captured partition was LBA 2,048 for 1,226,719 sectors; all structural stages completed; the UI reported no inconsistencies, zero orphan clusters, no repairs, and released ownership. Operation-scoped QEMU trace tags 664–703 record the check's 925,184 bytes of reads, matching the UI; writes and unmaps were zero, and the pre-existing initialization Flush did not increase during the check. After QEMU exited, exclusive access succeeded and the fixture's full SHA-256 matched its initial value.

The fresh prelaunch census for Gate B found foreign WHPX QEMU PID 20084 from `D:\dev\guideXOSServer`, parent PID 22432, owning QMP `127.0.0.1:58413`. Its command line references the sibling project's guest-acceptance ESP. The loop fixture launch was refused before QEMU started; the foreign process was left untouched. Gates B–H therefore remain incomplete and this is **Outcome B — `BLOCKED_BY_FOREIGN_QEMU`**, not DM36 acceptance. The source revision, branch, and `.phase` remain unchanged; accepted host suites/builds are retained because production source did not change. See the [DM36 report](DISK_MANAGER_PHASE_DM36_FAT32_INTEGRITY.md#continuation-5--source-matched-guest-and-clean-fat32-pass-foreign-owner-blocks-remaining-gates) for runtime and fixture hashes, exact read attribution, screenshots, and the remaining gates. DM37 is not ready.

## DM36 continuation 7 — production GUI detects a FAT32 chain loop

The source-matched private ESP was verified against its saved manifest, and Gate B1 ran through the production Disk Manager against `DM36LOOP01`. The captured GPT partition was LBA 2,048 for 1,226,719 sectors. The GUI settled at **Structural inconsistency detected**, with one **Cluster-chain loop** finding, structure FAT, location LBA 3,310 / byte offset 0, expected 3, observed 4. The check reached all structural stages, performed no repair, and released storage ownership.

The UI reported 40 metadata reads and 925,184 bytes. QEMU trace tags 664–703 match those counters and stay within the selected partition. The full trace window includes startup and registration traffic, with zero writes, unmaps, or additional flushes. The disposable loop fixture SHA-256 remained unchanged after the owned guest exited. A new between-guest census found a foreign WHPX guest from `D:\dev\guideXOSServer`; it was left untouched, so B2 and C–H remain open. This is **Outcome B — evidence incomplete / guest lane blocked**, `.phase` remains DM35→DM36, and DM37 is not ready. Full provenance, I/O accounting, screenshots, fixture expectations, and remaining gates are in the [DM36 phase report](DISK_MANAGER_PHASE_DM36_FAT32_INTEGRITY.md#continuation-7--b1-loop-finding-passed-between-guest-census-blocks-b2-onward).


## DM36 continuation 7 retry — visible QEMU and orphan fixture result

After the earlier B1 run, the observed-number field was fixed and the full host suite, freestanding AMD64 build, `build.bat`, and UEFI x64 Release build passed. Visible GTK QEMU reruns completed production FAT32 checks for both the loop and orphan fixtures. Each showed structural inconsistency, one stored finding, complete cluster scanning, no repair, and released storage ownership. The checker produced 40 READ(10) requests / 925,184 bytes within partition LBAs 2048–3294, with no modifying I/O. Both fixture hashes matched their initial values after QEMU exited.

The compact result view omitted the detailed finding rows, so the LBA and expected/observed values still need a maximized GUI capture. Multi-finding navigation and lifecycle/read-failure/mounted-target gates C–H remain open. This is **Outcome C — production defect repaired; DM36 acceptance evidence incomplete**. The `.phase` marker remains at DM35→DM36. The [DM36 phase report](DISK_MANAGER_PHASE_DM36_FAT32_INTEGRITY.md) records hashes, traces, screenshots, and remaining gates. A separate visible QEMU guest is open in the foreground for the user.

## DM37 continuation 2 — safe dismount GUI and host qualification

The production Disk Manager now exposes **Dismount Volume** for exactly one
mounted partition identity. It snapshots active mounts coherently through the
VFS metadata lock, captures the exact `MountIdentity`, registration, partition
extent, partition-view generation, sector geometry, and mount path, then
revalidates those bindings and rereads the partition table immediately before
the explicit confirmation invokes `vfs::dismount(capturedIdentity)`. Changed
or duplicate partition entries and removed registrations are rejected. VFS
remains authoritative for protection, busy references, quiescence, and
durability; no forced dismount, duplicate Flush, or asynchronous job was
introduced.

The confirmation starts with Cancel focused, reports exact target details,
busy counters, and durability capability, and uses standard pointer and
keyboard widget dispatch. Runtime widget IDs are Mount 5, Dismount Volume 6,
Confirm Dismount 11, and Cancel/result dismissal 12. DM36 Check FAT32 remains
independently enabled only after its ordinary admission becomes READY. Success
refreshes actual mount state and reports that dismount does not eject the
still-registered block device. Explicit Mount remains available. No automatic
check, repair, format, remount, wipe, or erase runs.

Continuation 2 host evidence: storage suite **1,491/1,491**, widget activation
PASS, USB trace classifier **7/7**, GPT verifier **1/1**, and DM30 fixture
verifier **1/1**. DM36 metadata/structural and GUI groups pass **259/259** and
**31/31**; DM35 scan/GUI groups pass **48/48** and **34/34**. `build.bat` and
UEFI x64 Release pass; freestanding AMD64 kernel build uses
`NVME_WRITE_PROVEN=0` and `NVME_FLUSH_PROVEN=0`. No QEMU or physical media was
used. Full implementation evidence and any remaining build qualification are
in the [DM37 safe-dismount phase report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md).
`.phase` remains DM36→DM37; guest acceptance is a later DM37 continuation.

## DM37 continuation 3 — mounted guest reached; input and foreign-QEMU gate
remain open

The exact `c40efd34eb67aa71b23e4f48f5243d8f18d11771` source built into a
private AMD64 kernel and UEFI x64 Release bootloader. A private ESP and seven
600 MiB FAT32 raw USB fixtures were prepared under
`out/dm37/dismount-guest/`; NVMe write and Flush proof flags stayed zero. The
owned QEMU guest booted normally, Disk Manager launched through Start Menu,
and the `DM37IDLE01` partition mounted at `/mnt/disk1-part1`. Its Dismount
Volume button did not activate despite verified hover and paced input, so no
confirmation, VFS dismount, Unmounted state, or dismount I/O result was
observed. The idle image retained its pristine SHA-256 after the owned guest
exited and QMP closed. The six unattached fixtures and preserved sources also
remain byte-identical.

A process census found another project's active QEMU during the guest run; a
later census identified its replacement process. No foreign QMP endpoint or
media was contacted. Only the owned DM37 guest was shut down, and no additional
guest was launched. QMP showed zero target writes and no Flush increase during
the input attempts; accumulated reads cannot be scoped to a dismount. Thus
this is **Outcome B — `DM37_GUEST_EVIDENCE_INCOMPLETE`**. Gate A stops before
confirmation; Gates B–H remain open in the guest, and Gate I is only partially
verified. Existing 1,491/1,491 host qualification and prior build evidence are
retained because production source did not change. `.phase` remains
DM36→DM37; DM38 has not started. See the [DM37 phase report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md)
for runtime and fixture hashes, ownership censuses, screenshots, counters, and
the full gate-by-gate reconciliation.

## DM37 continuation 4 — activation boundary reviewed; QEMU lane occupied

Host-side review confirmed that mount refresh preserves the selected partition
and that the visible Dismount button is enabled by the same predicate requiring
one valid mounted identity. The saved guest screenshot shows the selected
partition, one mounted volume, and pointer hover on Dismount. Recorded clicks
left the status unchanged, so the confirmation capture path did not run. The
available trace narrows the first failure to the handoff from pointer
press/release to the production confirmation handler; it cannot tell whether
the guest missed the activation event or the compositor failed to dispatch it.
The previous guest used `-display none`, and its Tab-only keyboard evidence
left the first action focused; no Dismount arrow-navigation plus Enter/Space
sequence was captured. No VFS dismount or confirmation/Cancel behavior was
observed.

A fresh census found three foreign QEMU guests, including an active sibling
`guideXOSServerV1.1_DOTNET_SUPPORT` guest. No foreign endpoint or media was
contacted, and no new guest was launched. This continuation is **Outcome B —
`BLOCKED_BY_FOREIGN_QEMU`**. The existing source-matched fixture remains
byte-identical at SHA-256
`C2E22CEA70DE015E6E551CBC31CAE918135B0EEAC526AD411DEE7EE5392A30F2`.
Source, `.phase`, and host qualification are unchanged; the 1,491/1,491
storage baseline and prior builds remain retained. The exact input/dispatch
boundary, Gate A, the DM36 Check/Remount workflow, and remaining DM37 guest
gates still require a clear owned QEMU lane. See the [DM37 phase report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md)
for process identities, source paths, input evidence, runtime hashes, target
identity, I/O counters, and remaining gates.

## DM37 continuation 5 — visible QEMU Gate A verified

The visible, source-matched GTK QEMU run resolved the prior activation
qualification gap. Keyboard focus followed the actual pane order—Disks,
Partitions, Actions, Details—and Left/Right moved among enabled actions once
Actions was selected. Normal production Mount selected USB serial
DM37IDLE01 at /mnt/disk1-part1; after mount refresh, Dismount Volume opened
the production confirmation for GPT partition 1, LBA 2048–1,228,766. Escape
first closed the confirmation while leaving the mount intact. Reopening it,
Tab focused the green Dismount button and Enter was sent through the ordinary
focused-button path. The production result showed VFS success and refreshed
the GUI to Unmounted with the partition still available. The block device
remained registered; no automatic check or remount ran.

The QEMU-owned fixture backend was read-only. The full 629,145,600-byte
DM37IDLE01 image matched its original SHA-256 after dismount and after QEMU
exited. Cumulative QMP counters show zero writes and no Flush increase; QEMU
marked its accounting metadata invalid, so reads cannot be isolated to
individual calls. The owned process and QMP port closed, the final QEMU
census was empty, and exclusive host access to the fixture succeeded.

No production source changed. The accepted 1,491/1,491 storage result and
AMD64 kernel, build.bat, and UEFI x64 Release build results remain retained.
Gate A is verified; the busy, protection, durability, DM36
Check/Remount, removal/replacement, and failure-injection guest gates remain
open. .phase remains DM36→DM37, and DM38 has not started. Exact provenance,
identity, activation/cancel evidence, screenshots, counters, hashes, and
ownership shutdown are in the [DM37 continuation 5 report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md)
and ignored run folder out/dm37/dismount-guest/runs/A-idle-dismount-cont5-20261019-visible/.

## DM37 continuation 6 — workflow attempt blocked by foreign QEMU

Gate A remains accepted. The new workflow run booted `DM37WORKFLOW01.raw` in
a read-only QAC acceptance guest but did not reach target identification or
any storage operation. QAC granted exclusive acceptance reservation
`3e8f7054c5a94cdba2fa112764ade7f9`, then logged that its exclusivity was
compromised by one unmanaged QEMU. A post-run census identified PID 2464 from
`guideXOSServerV0.5_DEVELOPER_STUDIO`; we did not contact its QMP endpoint,
inspect media, or stop it. Our child exited code 0 and QAC released its lease
through `qac run`. The fixture remained byte-identical; cumulative counters
showed zero fixture writes and one boot-time Flush. Start-menu Enter opened
File Explorer while Disk Manager was highlighted, leaving the activation
path uncertain. No production source changed and no new host tests or builds
were run.

**Outcome B — `BLOCKED_BY_FOREIGN_QEMU`.** The complete primary
Mount → explicit Dismount → Check FAT32 → explicit Remount workflow remains
unqualified. Busy, protected, durability, removal/replacement, fault
injection, and remaining GUI input/Close cases remain open. `.phase` stays
DM36→DM37, and DM38 has not started. The [DM37 continuation 6 report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-6--workflow-attempt-blocked-by-foreign-qemu)
contains the full launch record, fixture identity, runtime provenance,
counters, shutdown details, and evidence paths.

## DM37 continuation 7 — retry under clear QAC census

The retry ran in QAC exclusive acceptance reservation
`2f7a382acfad442db1975cc3069af0e4` with QAC online. A fresh census showed one
managed QEMU and zero foreign. The read-only `DM37WORKFLOW01` FAT32 target
mounted at `/mnt/disk1-part1`; `DM9/PROOF.BIN` was read through the guest VFS.
The Dismount confirmation could not be opened despite further guest input
attempts, so the workflow did not reach dismount, check, or remount. QAC
released the lease through `qac run` after its child exited. The fixture's
final SHA-256 matched its starting hash. This is partial guest evidence, not
Gate E or DM37 acceptance; `.phase` remains DM36→DM37. See the [DM37
continuation 7 report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-7--retry-with-clear-qac-census-partial-guest-evidence)
and `out/dm37/dismount-guest/runs/E-workflow-qac-20261020-r5/`.

## DM37 Continuation 8 — prelaunch ownership block

The current source-matched runtime and clean fixture hashes were independently
verified, but no guest was launched. QAC 2.0.0 showed a reservation from the
sibling `guideXOSServer_FONT_SUPPORT` workspace, which exited naturally; a
fresh prelaunch census then found a different verified acceptance reservation
whose QEMU command line used the sibling `D:\dev\guideXOServer` workspace and
PacMan release ISO. QAC labeled the session `guideXOSServer` and reported no
foreign guest, but the changing workloads left the lane unavailable for safe
DM37 use. Gate A remains accepted and Gate E remains
incomplete after the prior read-only mount and VFS file-read evidence. The
saved screenshots narrow the visible failure to Dismount activation, but do
not trace input through PS/2 and the guest queue to the widget handler. Full
preflight, hashes, QAC reservation details, I/O limitations, and remaining
gates are in the [DM37 continuation 8 report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-8--preflight-blocked-by-conflicting-active-qac-ownership).

## DM37 Continuation 8 follow-up — QAC input trace and partial Gate E

QAC 2.0.0's documented `run` path queued the `guideXOSServer` acceptance
request and launched the direct QEMU child after admission. The source-matched
guest reached the Dismount handler and confirmation, completed a successful
read-only VFS Dismount, completed the DM36 FAT32 checker with zero findings,
and explicitly remounted the same partition. The remounted screen shows
`/mnt/disk1-part1` Mounted with a new partition-view generation. The final
proof-file read was not verified because the Shell remained inactive after
the Disk Manager Close and relative mouse X calibration was unreliable.
Gate E remains incomplete; no DM37 acceptance or DM38 start is recorded.
QAC logged a degraded warning during the run because its QEMU process census
was incomplete; final child exit and reservation release were verified, but
continuous census health is not claimed.

Bounded `DM37-IN` traces identify keyboard dispatch through PS/2, queue,
desktop/compositor focus, Disk Manager action/widget, handler, and
confirmation. The 512-record cap was reached before the final remount input
chain completed logging; the later screenshot still proves the resulting
mounted state. A focus-reset helper and delayed-activation regression cover
the stale action-focus case found in the preceding run. The guest's actual
post-remount VFS read and delayed-key stress remain open. Run3 runtime hashes,
QAC lease/release, full fixture integrity, cumulative QMP I/O limitations,
host validation, and the untouched protected Git state are recorded in the
[DM37 phase report follow-up](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-8-follow-up--qac-input-trace-and-partial-gate-e).

## DM37 Continuation 9 — Shell focus handoff diagnosed

Run4 used a source-matched, read-only QAC guest and reproduced the initial
29-byte VFS read, but did not complete Dismount, FAT32 check, remount, or the
post-remount read. After Disk Manager closed, the visible Shell ignored typed
characters while inactive. The existing Escape/Grave recovery restored
visible Shell input; `help` was typed, submitted, and rendered. Source routing
confirms that desktop keys go to a focused compositor window before the Shell,
and Shell input is processed only when the Shell is active. QAC logged a
temporary degraded census warning; a later supported inspection showed the
owned reservation healthy, and normal Shell shutdown released it. The
read-only fixture hash was unchanged. `.phase` remains DM36→DM37 and Gate E
remains incomplete pending a fresh post-remount VFS open/read/close. See the
[DM37 continuation 9 report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-9--shell-focus-handoff-diagnosed-gate-e-remains-open)
for runtime hashes, QAC evidence, screenshots, cleanup, validation, and the
remaining gates.

## DM37 Continuation 10 — ordered read-only FAT32 workflow verified

Run6 rebuilt the AMD64 kernel with a bounded PS/2 legacy-queue correction and
completed the ordered read-only workflow in one QAC-managed guest. The
production `get_key()` path now returns the oldest queued key-down rather than
a shared value that a later IRQ could overwrite; a focused regression covers
Escape/Enter FIFO delivery and releases. Disk Manager's ordinary action-pane
navigation reached Dismount widget 6, opened confirmation, canceled safely,
then reopened and confirmed through widget 11. The diagnostic chain records
PS/2 receipt through production widget dispatch and handler entry. A 512-record
append-only trace cap overflowed before final Shell events, so the report does
not treat missing later trace rows as absent operations.

Run6 retained a preliminary Dismount/Check/Remount before the first captured
proof read. The qualifying sequence then began at that explicit Remount, read
`DM9/PROOF.BIN` through Shell `vfscat` (29 bytes), Dismounted the same
read-only GPT/FAT32 partition with zero references, completed FAT32 Check
with zero stored findings and no repair, explicitly Remounted, and performed
a fresh path-based read of the same 29-byte payload. The production command
closes each VFS handle. The internal numeric VFS mount generation is not
shown in retained guest diagnostics; the visible partition-view generation
was 3, and the production mount/dismount lifecycle plus the fresh post-remount
open establish the new path read without reusing the earlier file handle.

QAC 2.0.0 reservation `783b379e44c94f0790d6b8912d7d38d6` owned child PID
32672/QMP 59142. Temporary incomplete-census and unmanaged-QEMU warnings were
reconciled by contemporaneous supported QAC snapshots showing the child
managed and zero foreign sessions; continuous census health is not claimed.
The guest used read-only fixture `DM37WORKFLOW01` and normal Shell shutdown;
QAC observed exit code 0 and released the reservation. The fixture's starting
and ending SHA-256 matched
`C2E22CEA70DE015E6E551CBC31CAE918135B0EEAC526AD411DEE7EE5392A30F2`.
QMP accounting remained invalid and cumulative only (zero writes, one Flush).

The full storage suite passed 1,491/1,491 checks, including focused DM37
input/focus/Shell regressions, the new PS/2 queue regression, widget
activation, and USB/GPT/DM30 verifiers. The freestanding AMD64 kernel,
`build.bat`, and UEFI x64 Release builds passed. Gate A remains accepted;
Gate E's ordered workflow is evidenced, while the remaining DM37
busy/protected, writable durability,
removal/replacement, failure-injection, and delayed-key/Close campaigns remain
open. `.phase` remains DM36→DM37; DM38 has not started. See the [DM37
continuation 10 report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-10--reliable-action-pane-activation-and-ordered-fat32-workflow)
for the exact source/runtime hashes, checker result, input evidence, QAC
reconciliation, artifact paths, and validation record.

## DM37 Continuation 11 — writable save, Dismount still open

A QAC-managed guest wrote the expected 57-byte `DM9/PROOF.BIN` payload to the
disposable USB BOT FAT32 image through the production VFS path. The save-path
Flush returned success, and the read-only image verifier confirmed the exact
payload and valid GPT/FAT32 structures after normal Shell shutdown. All byte
changes were confined to the authorized FAT32 partition; the source fixture
remained unchanged. Disk Manager's Dismount confirmation did not open, so no
final Dismount Flush, Unmounted result, guest Remount, or fresh guest reread is
claimed. DM37 remains active and `.phase` stays DM36→DM37. See the [DM37
continuation 11 report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-11--writable-save-verified-dismount-incomplete)
for the hashes, QAC release, media-verification outputs, and remaining gates.

## DM37 Continuation 12 — writable mounted state, input boundary identified

The accepted 57-byte writable FAT32 save image was cloned unchanged for a
fresh QAC-managed guest. Disk Manager mounted the selected `DM37DURABLE01`
partition read/write at `/mnt/disk1-part1`, and showed Dismount Volume widget
6. In the follow-up, Disk 1 and the `DM9 QEMU Proof` partition were selected
again, and the Dismount Volume control remained visible. The user reports
mouse movement can take about 20 seconds. Paced QMP keyboard input eventually
moved the visible focus through Refresh, Properties, Diagnostics, and Verify
Partition, but later pane cycling did not leave a stable focus highlight. The
boot-enabled input trace was already at its 512-record cap, so missing later
`DM37-IN` rows do not prove that an event was absent. The confirmation did not
open and no widget activation is claimed.

No VFS Dismount, final Flush, Unmounted state, explicit Remount, or fresh
post-remount read is claimed. QEMU remains running under QAC reservation
`57af6efd1913425899e6fe3c853736e0`; normal Shell shutdown, QAC release, and
final offline verification are outstanding. The current outcome is **Outcome
B — `DM37_PARTIAL_GUEST_ACCEPTANCE`**. `.phase` remains DM36→DM37; DM38 has not
started. See the [DM37 Continuation 12 report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-12-follow-up--delayed-input-dismount-still-unactivated)
for the additional QMP screenshots, input latency, retained fixture identity,
QAC ownership, and remaining Gate D steps.

## DM37 continuation 13 — selected-partition render path performance fix

Continuation 13 traced the reported mounted-FAT32 input delay to Disk Manager’s synchronous render-time admission preview. `updateInitializeControls()` ran during drawing and selection changes; the selected mounted-partition branch used `query_mount_protection()`, which validated each matching mount by reparsing the full GPT through `find_current_partition()`. A valid 128-entry GPT validation performs 131 block reads. The new UI-only `query_mount_presence()` checks the exact live device registration around a bounded VFS mount-metadata scan and performs no media reads. It does not prove partition identity and is not used to authorize Dismount or another lifecycle operation; exact target and mount validation remain in the authoritative operation path.

The new host regression benchmark ran 64 deep protection checks at 16,768 block reads / 39,377 microseconds and 64 live presence previews at 0 reads / 16 microseconds using a memory-backed GPT fixture. These host timings do not predict USB or guest latency. The storage suite passed 1,492/1,492 checks, including 249 USB Mass Storage checks. Widget activation, DM37 input diagnostics, DM37 input focus, PS/2 legacy keyboard queue, DM37 Shell focus, compositor pointer buttons, seven USB trace classifier tests, the GPT verifier, and the DM30 fixture verifier passed.

The bounded DM37 input trace now arms at first partition selection, records the transition, counts newest-record loss after its 512-record capacity, and emits bounded loss summaries. Historical Continuation 12 guest evidence recorded up to approximately 20 seconds of input delay but used source HEAD `c9a2b717f0c7e39180b5df8de22b0e60549027d6`; it is symptom evidence, not post-fix guest validation. No QEMU was launched in Continuation 13. Read-only QAC dashboard observation showed zero managed/foreign QEMU, no queued or blocked reservations, and an available acceptance lane; an independent process inventory also found no QEMU system process. See the [DM37 phase report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md) for diagnosis, evidence limits, remaining gates, and the read-only ownership snapshot.

The freestanding AMD64 kernel, isolated `build.bat` desktop build, and UEFI x64 Release bootloader were built into `out/dm37/continuation13/` with both NVMe proof flags zero. The root `guideXOSServer.exe` and existing build outputs were preserved. Kernel and bootloader hashes and the desktop build result are listed in the continuation 13 validation record. `.phase` remains DM36→DM37; Gate D durability remains incomplete and DM38 has not started.

### Continuation 13 build hashes

- AMD64 freestanding kernel: `out/dm37/continuation13/kernel-build/bin/kernel.elf`, 3,179,720 bytes, SHA-256 `18D6E2AD8EF5DD89FCF22973288219930EA1873BF7A8D4B4D8D9718A6871F59B`.
- Native desktop build: `out/dm37/continuation13/build-bat/guideXOSServer.exe`, 7,891,254 bytes, SHA-256 `FC67E30DE26A2AF71DF6CE92DDC148A8821DFC86A4E62E042F99368D594E36C6`.
- UEFI x64 Release bootloader: `out/dm37/continuation13/uefi-x64-release/bin/guideXOSBootLoader.exe`, 59,904 bytes, SHA-256 `FBC2978BB2D3AE24B81CFAA273061F628C97262AE35BEE4D4EAB06BE7845B3A0`.

All three builds completed successfully with `NVME_WRITE_PROVEN=0` and `NVME_FLUSH_PROVEN=0`. Their logs and the isolated host test outputs are under `out/dm37/continuation13/`. The pre-existing root `guideXOSServer.exe` retained its original timestamp and size.

## DM37 Continuation 14 — guest responsiveness evidence

Two sequential QAC-managed, source-matched guests mounted the FAT32 test partition read-only and read/write. The selected mounted read/write partition remained visible through refresh and keyboard navigation, and an observed interval exceeding 20 seconds did not reproduce the reported multi-second stall. Host-side QMP input-to-screenshot bounds were 180–216 ms, not guest-latency measurements. Bounded serial input traces reached compositor and Disk Manager dispatch. RW USB QMP counters were invalid for attribution, so zero GPT reads per rendered preview are not established. No writable Dismount lifecycle was attempted. QAC released both guests; the RO guest has a production Shell shutdown record, while the RW guest exited without a final Shell shutdown marker. Both fixture hashes matched their starting values. The responsiveness and Gate D durability acceptances remain open; `.phase` stays DM36→DM37. See the [DM37 Continuation 14 report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-14--mounted-readwrite-guest-responsiveness-sample) and the retained `out/dm37/continuation14/runs/` evidence.

## DM37 Continuation 15 — guest input boundary; writable Dismount pending

**Outcome B — `BLOCKED_BY_QAC_OR_INPUT_AUTOMATION`.** Starting HEAD was `b81c5dcef1a31ccb0104e062ec3bf53d72a8ce5e` on `DISK_MANAGER_IMPROVEMENTS`; production source remained `349e85a836a0c3735f84bac5a0cf827e4f2a60c7`, with `.phase` at DM36→DM37. A separate C15 disposable FAT32 image passed its initial offline verifier and was mounted read/write by the QAC-managed guest. Computer Use and paced QMP injections did not yield a stable, attributable guest input path to qualify responsiveness or proceed with the controlled save and production Dismount.

At the original live-boundary snapshot, QAC reservation `21bf0822b1b34a43831659693e04c65b` was `Running` for owner PID `29648` and QEMU child PID `30576`, QMP `127.0.0.1:59307`; the dashboard showed owner verified, one managed session, and no foreign QEMU, queued reservation, or blocked reservation. One final screenshot-backed click aimed at the Shell Shut Down button landed in the File Explorer list; the Start menu stayed open, and the next QMP snapshot reported `running`. The guest was live under QAC ownership at that observation. No authorized proof-file save, final Dismount Flush, Unmounted transition, Remount, fresh read, normal Shell shutdown, final image hash, or offline image verification was claimed at that time. Two incidental `/.startmenu_recent` VFS writes were rejected as `FAT_FILE_WRITE_INVALID_NAME` with block status `0x00`; they do not establish proof-file data writes. Invalid QMP USB cumulative counters remain unusable for operation attribution.

Runtime and image provenance, the input boundary, and pending gates are recorded in the [DM37 Continuation 15 report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-15--qac-guest-preserved-at-input-automation-boundary) and `E:\CodexArtifacts\guideXOSServer_DiskManagerImprovements\out\dm37\continuation15\runs\guest-writable-dismount-20261101-r1\`.

## DM37 Continuation 15 recovery closeout

QAC 2.0.0 `status`, `list`, and `inspect` confirmed reservation `21bf0822b1b34a43831659693e04c65b` released after child PID `30576` exited; owner PID `29648` also exited. QAC reported zero reservations/sessions and zero QEMU processes, and QMP port `59307` was closed. No forced stop or QMP reconnect was used. The serial log contains no production Shell shutdown marker, so the session is classified as an unclean exit.

The final guest screenshot shows File Explorer in front of Disk Manager with the Start menu still open. The pointer is over a File Explorer row while Shell Shut Down is elsewhere in the menu. QEMU reports a relative PS/2 mouse (`absolute=false`), and the available QMP input records contain relative deltas; the final snapshot metadata does not record the attempted click event or coordinates. The target mismatch is visible, but screenshot mapping, focus, or delivery is not conclusively isolated.

After an exclusive `FileShare.None` open probe, `DM37DURABLE01.cont15.raw` verified at 629,145,600 bytes and SHA-256 `D4975D8F20ABE5E8B8A221408E79CEB151B3E8C15C7A04A16556A54CAB6AA3DF`, identical to its initial value. The read-only verifier passed GPT and FAT32 structures, canary gap, FAT mirror, and the existing `DM9/PROOF.BIN` 57-byte payload. That file was present before C15 and was not saved by this run. The two rejected `/.startmenu_recent` writes remain invalid-name failures, unrelated to Dismount. The original FSInfo hint/actual free-cluster difference (76,592/76,590) remains unchanged.

The accepted 1,493/1,493 storage baseline is retained without rerun because the production source revision is unchanged; the diff from C15 source `349e85a836a0c3735f84bac5a0cf827e4f2a60c7` through the recovery starting HEAD is documentation-only. `NVME_WRITE_PROVEN=0`, `NVME_FLUSH_PROVEN=0`, and `.phase` DM36→DM37 remain unchanged. Gate D still requires a reliable harmless input route followed by production save, Dismount confirmation, final Flush, Unmounted state, explicit Remount, and a fresh read using a fresh disposable fixture. See the [DM37 C15 recovery closeout](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-15-recovery-closeout) and retained `out/dm37/continuation15/` evidence. No production source or build changed in this recovery.

## DM37 Continuation 15R2 — writable Dismount lifecycle verified

C15R2 completed the production writable Gate D lifecycle on a new disposable USB BOT FAT32 fixture. Notepad saved the 36-byte `DM9/R2TEST.txt` payload through production VFS and received a successful save-path Flush. Disk Manager's normal Dismount flow then completed a separate required final Flush (`status=0x00`) and reported `Unmounted`; the same partition was explicitly remounted read/write and a fresh Notepad VFS open displayed the exact payload. Normal Shell `shutdown` produced `[SHUTDOWN] final reason=system-shutdown exitCode=0`; QAC released reservation `a3b93e2f144c4dc5ae60d4c6ead83e60` and reported zero remaining QEMU processes or sessions.

The final 629,145,600-byte fixture SHA-256 is `C56D2B07EDC4DCFC936EF7F2C66AFEA265F5E5B47D0CA1347345B559A954B231`. Independent offline verification passed GPT/FAT32 integrity, mirrored FATs, the preserved 57-byte `PROOF.BIN`, and the exact new file bytes. Comparison to the preserved initial image found only four changed sectors (FAT copies, DM9 directory, and R2TEST data), all inside partition 1; no outside-partition bytes changed. The pre-existing FSInfo free-count hint remains unrepaired. Runtime hashes, the input observation limits, QAC lifecycle, serial line references, and verification artifacts are in the [DM37 phase report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-15r2--writable-dismount-lifecycle-verified) and the C15R2 evidence directory on E:.

**Outcome B — `DM37_WRITABLE_DISMOUNT_VERIFIED` for this USB BOT scenario.** Gate B busy-volume, Gate C protected-volume, Gate F removal/replacement, Gate G I/O/Flush failure, Gate H delayed-input/Close, and remaining Gate I scenario qualifications stay open. Production source is unchanged; retain the accepted 1,493/1,493 baseline without rerunning tests or builds. `NVME_WRITE_PROVEN=0`, `NVME_FLUSH_PROVEN=0`, and `.phase` DM36→DM37 remain unchanged; DM38 has not started.

## DM37 Continuation 16 — busy-volume and protected-mount qualification

**Outcome B — `DM37_BUSY_REFERENCE_GUEST_UNAVAILABLE`.** The production-linked storage suite passed 1,503/1,503 checks, including simultaneous file and directory references, active reads/writes/enumeration, close settlement, failed/invalid close behavior, ordinary retry after ownership is released, and a protection change between confirmation capture and final activation. Busy attempts preserve the mounted lifecycle and issue no Dismount-attributable Flush. Protected and stale requests fail closed through production final admission, including boot/unknown provenance, aliases, changed partition identity, stale mount generations, and same-capacity replacement. The render preview remains separate from authoritative identity, protection, and ownership checks.

No safe production workflow keeps a real VFS file or directory reference alive while the user opens Disk Manager. Gate B guest qualification remains unavailable; no hidden command or fabricated reference was introduced. A safe QAC-managed guest observation showed Disk 0 backing the running root volume with boot provenance protected. No Dismount control was visible for its selected partition, and no confirmation or final VFS attempt was made. This is an inventory observation, not a guest engine-rejection result. QAC reservation `0f690ad12b6242cd83eb7f9ea02cc02a` exited normally and released; the read-only data fixture hash matched before and after. QEMU/input details, ESP `NvVars` isolation, exact test coverage, and artifact paths are in the [Continuation 16 phase report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-16--busy-volume-and-protected-mount-qualification).

The C16 host regression captured a mounted ATA target while its boot provenance resolved to a different device, then changed only the UEFI boot-source descriptor to identify that same registration as boot backing. The saved target/mount binding remained valid, but fresh GUI admission and final VFS admission both rejected Dismount as protected; the mount remained live and no write or Flush occurred.

Production source remains at `349e85a836a0c3735f84bac5a0cf827e4f2a60c7`; only host tests and documentation changed. No production builds were run or claimed. Gates A, D (USB BOT), and E remain accepted; Gate B guest evidence and authoritative protected-target guest rejection remain outstanding. No Gate F/G campaign was started. `NVME_WRITE_PROVEN=0`, `NVME_FLUSH_PROVEN=0`, `.phase` remains DM36→DM37, and DM38 has not started.

## DM37 Continuation 17R1 — Gate F input blocker

Gate F host evidence remains covered by the retained 1,503/1,503 production-linked storage baseline, including stale VFS handles after removal, mount invalidation, captured Dismount identity, same-capacity replacement rejection without replacement I/O, registry-slot generation changes, and DM14 removal during active USB operations. No test or production source changed after that baseline, so this continuation added no duplicate test and did not rerun tests or builds.

A fresh QAC-owned guest used two independently verified, read-only 68 MiB USB fixtures with matching geometry and distinct identities/proof contents. Disk Manager launched normally and showed the original device, selected partition, and read-only Mount confirmation. QMP acknowledged the visible Mount activation and a single Return attempt, but no production mount transition or guest input receipt followed. The run therefore stopped before any removal, stale-mount check, replacement attachment, enumeration, or remount; classify it as **Outcome B — `BLOCKED_BY_QAC_OR_INPUT_AUTOMATION`**, not a storage defect or Gate F pass. QMP `quit` ended the owned guest after the input blocker; normal Shell shutdown is not claimed. QAC released the reservation and returned to zero sessions/processes. Both images remained byte-identical, and `NVME_WRITE_PROVEN=0`, `NVME_FLUSH_PROVEN=0` remain in force. Full Gate F identities, runtime provenance, QAC lifecycle, input boundary, and artifact paths are in the [Continuation 17R1 phase report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-17r1--gate-f-stopped-at-mount-input-dispatch).

Gate F remains open. Preserve the accepted A/D/E results and existing B/C classifications, keep `.phase` at DM36→DM37, and do not start DM38. Establish reliable guest input dispatch before resuming F1 mounted-idle removal and F2/F3 stale-confirmation and same-capacity replacement checks. Gate G remains the separate controlled I/O/Flush fault-injection campaign.

## DM37 Continuation 17R2 — Gate F removal/replacement verified

C17R2 traced real QEMU keyboard/mouse input through guest PS/2 receipt, queue, compositor focus, Mount modal/button dispatch, handler entry, and VFS success. Disk Manager first canceled the read-only Mount confirmation on its default Cancel focus, then mounted the original USB partition with Tab/Enter. The original was removed through the supported QEMU hotplug path; guest disconnect and F5 selection invalidation were observed. After the detach settled, a same-capacity replacement enumerated as a new read-only, unmounted registration with distinct GPT identity. The production Mount flow created `/mnt/disk1-part1-2`, and Shell VFS read its distinct 39-byte proof contents. The old `/mnt/disk1-part1/DM13/PROOF.BIN` path remained invalid after replacement.

Normal Shell `shutdown` produced a guest `[SHUTDOWN]` marker with exit code 0. QEMU exited under QAC ownership; QMP closed and QAC returned to zero reservations/processes. Both read-only fixture hashes and GPT/FAT32/proof checks passed after exit. Full production-linked storage qualification passed 1,503/1,503 checks; the diagnostic AMD64 kernel, `build.bat`, and UEFI x64 Release builds succeeded. Exact input transitions, registration/generation identities, hotplug and shutdown evidence, final hashes, host regressions, runtime hashes, and remaining gates are in the [DM37 C17R2 report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-17r2--input-dispatch-and-gate-f-removalreplacement-verified) and `E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm37/gatef-input-dispatch-20261102/`.

**Outcome B — `DM37_REMOVAL_REPLACEMENT_VERIFIED` for the prepared read-only USB scenario.** Gate F's controlled removal/replacement transition is verified. Preserve the accepted A/D/E results and existing B/C classifications; Gate G, Gate H, and remaining Gate I scenarios remain open. `NVME_WRITE_PROVEN=0`, `NVME_FLUSH_PROVEN=0`, `.phase` stays at DM36→DM37, and DM38 has not started.

## DM37 Continuation 18 — controlled I/O and Flush failures

The production-linked hosted Gate G suite passed **11/11 focused checks** within a full **1,514/1,514 storage-suite** pass. It reuses the existing fake block-device callbacks and production block registry, FAT32, VFS, and ordinary Dismount path. A single exact-LBA one-shot read selector was added to the host fake device.

The tests prove that a directory metadata read fault returns `VFS_ERR_IO` through `vfs::stat`; failed file reads preserve the caller buffer; FAT-chain errors may return the valid copied prefix; selected writes fail truthfully before or after a sector reaches the backing image; and failed file-size metadata publication leaves the prior size authoritative while preserving the earlier data write. A required final Dismount Flush fault returns `VFS_ERR_IO`, attempts exactly one Flush, and restores `MOUNTED` only while the captured registration and partition identity still validate. The operation lease, active-operation count, and references settle to zero. Clearing the transient fault permits ordinary Dismount, explicit Remount, and a fresh VFS read. Existing DM14/DM37 tests continue to cover device loss during Flush and same-capacity replacement without later I/O to the replacement.

Production UI admission now surfaces partition-table read failures as storage I/O errors. Failed Dismount result text reports synchronization/Flush failure; a missing mount after failure is shown as unavailable with durability unconfirmed, never as successfully Unmounted. The C18 hosted test captures the Dismount target and checks the shared error-state helpers. It does not claim a live guest error-dialog observation.

QAC 2.0.0 preflight was clear (zero QEMU processes, sessions, reservations, queued, or blocked work). QEMU/qemu-io 11.0.0 loaded the documented `blkdebug` read fault, but on the tested Windows raw-file graph `flush_to_disk` did not fail an explicit Flush and `flush_to_os` failed the write operation. No isolated final guest Flush fault was established, so C18 launched no guest and left no guest-media or shutdown claims. The host-only fault harness has no physical media and does not prove physical durability: preceding accepted writes can remain visible after a failed Flush.

Freestanding AMD64 kernel, isolated `build.bat` desktop, and UEFI x64 Release builds succeeded with `NVME_WRITE_PROVEN=0` and `NVME_FLUSH_PROVEN=0`. Binary hashes, source hashes, QEMU preflight, and build logs are recorded in the [DM37 Continuation 18 phase report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-18--gate-g-controlled-io-and-flush-failure-qualification) and `E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm37/gateg-host-20261102-c18/`.

**Outcome B — `DM37_FAILURE_ROLLBACK_HOST_VERIFIED`.** The hosted error-propagation, valid-backing rollback, device-loss invalidation, and retry paths pass. Guest final-Flush injection remains unqualified; Gate G guest evidence, Gate H, remaining Gate I scenarios, and final B/C acceptance review remain open. Preserve accepted Gates A, D (USB BOT), E, and F; keep `.phase` at DM36→DM37 and do not start DM38.

## DM37 Continuation 19 — final-Dismount Flush fault target not established

Offline QEMU 11.0.0 testing corrected the C18 smoke-test cache mismatch: `qemu-io` defaults to writethrough, while the DM37 writable guest uses `cache=writeback`. With `-t writeback`, blkdebug faults on `flush_to_os` and `flush_to_disk` correctly leave the write command successful and make the following explicit Flush fail. However, production FAT32 save and write-handle close issue successful Flushes before Dismount. QEMU skips its disk-flush callback on an already-flushed generation, and state rules did not make the subsequent clean Dismount Flush fail. A delayed `flush_to_os` rule fired only on a later dirty Flush after another write. The final-Dismount fault prerequisite is therefore still missing; C19 stopped before guest/QAC work and makes no guest rollback or durability claim.

The reproducible scratch-only matrix, QEMU hashes, graph placement, rule configs, and before/after image hashes are retained at `E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm37/gateg-host-20261103-c19/`. C19 changed documentation only; it did not rerun the accepted C18 1,514/1,514 storage qualification or builds. See the [C19 phase report](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-19--qemu-final-dismount-flush-targeting-investigation) for the detailed observations and open gates. Keep `.phase` at DM36→DM37, preserve `NVME_WRITE_PROVEN=0` and `NVME_FLUSH_PROVEN=0`, and do not start DM38.

### DM37 C20: delayed input and Close lifetime

C20 adds generation-tagged legacy keyboard events, explicit PS/2 repeat metadata, and compositor widget press capture keyed by window/widget/button/context. Focus changes, modal creation/dismissal, and application shutdown retire prior input contexts; stale queued keys and stale pointer releases are rejected before widget dispatch. Mount/Dismount still use captured target identities plus fresh final admission. Dismount remains synchronous in the desktop event loop; a reentrant Close is deferred until the production VFS result and ownership settlement return. No forced Dismount, silent retry, or durability rollback is added.

The final-source hosted storage suite passes **1,521/1,521**, Gate H input/pointer **24/24**, PS/2 FIFO **9/9**, and compositor pointer-button, widget activation, focus/diagnostic/Shell, USB trace **7/7**, GPT **1/1**, and DM30 fixture **1/1**. Production VFS fake-device coverage pauses final Flush, requests Close, verifies failed Flush truthfully leaves the valid mount Mounted with zero active operations, verifies closing the terminal error result makes no retry or extra write/Flush, then permits one explicit retry to reach Unmounted. A QAC-owned read-only USB guest confirmed default-Cancel Enter for Mount and Dismount, deliberate focused Mount/Dismount, normal app Close, working Shell, ordinary Shell shutdown, released QAC ownership, and unchanged data-media hash. The guest did not qualify a controlled delayed/double race, writable final Flush, or Close during active I/O.

The host harness uses production queue/context/focus/widget helpers and production VFS but does not link the full `DiskManagerApp` handler/window-destruction path. Therefore host Close-during-final-Flush proves VFS settlement and the shared defer policy, not an actual app-class callback in the fake I/O thread. The C20 phase report records this coupling limit, the guest/runtime source distinction introduced by the final pointer-capture follow-up, QAC/media provenance, Gate I inventory, and remaining Gate B/C/G/H review items. Outcome is `DM37_INPUT_CLOSE_HOST_VERIFIED`; `.phase` remains DM36→DM37 and DM38 remains blocked.

## DM37 Continuation 21 — Formal acceptance review

C21 audited from full HEAD `9175c218edde960119a2e3b8bcc75de51656091c` on `DISK_MANAGER_IMPROVEMENTS`, with a clean starting tree and `.phase` at DM36→DM37. The review recommends `DM37_ACCEPTANCE_RECOMMENDED` (Outcome A) subject to explicit owner sign-off of B/C/G/H and Gate I qualification limits. It does not approve the phase closeout, modify `.phase`, or start DM38.

The original production safety invariants have production-linked host coverage; Gates A, D (USB BOT), E, and F have real guest evidence. Gate B is host-qualified because no supported guest workflow retains a VFS reference while Disk Manager is used. Gate C combines authoritative host rejection with safe root inventory; no root Dismount was attempted. Gate G is host-verified with no isolated guest final-Flush failure; C19 records why QEMU 11.0.0 could not target it. Gate H is host-verified with an ordinary read-only guest modal workflow; no controlled guest race or Close during active I/O is claimed. The C20 guest predates the final `kernel_compositor.cpp` pointer-release guard; current hosted tests and the final build include it.

The authoritative final-source storage log is `E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm37/gateh-host-20261104-c20/source-change-rerun/storage-suite-after-error-close.log` (1,521 checks, 0 failures, Gate H 24/24, PS/2 FIFO 9/9). Earlier C20 logs record 1,520 before the terminal-error-close check and 1,518 at the initial snapshot; the later 1,521 log is the final saved run. C21 retained these results without rerun because production source did not change.

Gate I confirms exact initial/final hashes and independent GPT/FAT32 verification for the accepted data fixtures. Gate D changed four sectors only, all inside partition 1; its final Dismount Flush is distinct from Notepad's save/close Flushes. Gates F and H retained unchanged 71,303,168-byte read-only images with different original/replacement identities. C5 used directly owned visible QEMU with QMP closure and pre/post process census rather than QAC; this is disclosed as an ownership qualification. The C20 private ESP NvVars change is separate from its unchanged data fixture.

The full A–I matrix, guest provenance, QAC/shutdown classifications, B/C/G/H decisions, residual risk register, source/build baseline, and owner sign-off items are in the [C21 phase review](DISK_MANAGER_PHASE_DM37_SAFE_DISMOUNT.md#dm37-continuation-21--formal-acceptance-review-gate-i-evidence-audit-and-remaining-risk-decision). No production change, test/build rerun, QEMU launch, fixture modification, or `.phase` update was made during C21.

## DM38-6 requester-bound DMA safety

The [DM38-6 report](DISK_MANAGER_PHASE_DM38_6_REQUESTER_BOUND_DMA_SAFETY.md)
records the bounded kernel contract and its hosted qualification. Hardware
mapping and controller drain remain unproven. The production gate denies
admission, and physical xHCI remains unauthorized. DM38 stays active.

## DM38-6R1 follow-up

[DMA mapping and revocation](DISK_MANAGER_PHASE_DM38_6R1_PRODUCTION_DMA_MAPPING.md)
records the bounded ownership pool, software stop sequence and remaining
hardware enforcement gates. Physical xHCI and storage remain unauthorized.
DM38 stays active.

## DM38-6R2 VT-d translation and controller fencing

The [VT-d qualification report](DISK_MANAGER_PHASE_DM38_6R2_VTD_ENFORCEMENT.md)
records the firmware handoff, boot-time requester routing and bounded
translation engine. Hardware enforcement and controller drain remain
unqualified. Physical xHCI and storage operations remain unauthorized.
DM38 stays active.

## DM38-6R3 xHCI ownership

[The ownership and DMA fencing report](DISK_MANAGER_PHASE_DM38_6R3_XHCI_OWNERSHIP_AND_DMA_FENCING.md)
records the bounded register protocol and the remaining platform fencing
requirements. Virtual enforcement and physical xHCI remain unqualified.
DM38 stays active.

## DM38-6R4 serialized xHCI ownership

The [DM38-6R4 report](DISK_MANAGER_PHASE_DM38_6R4_SERIALIZED_XHCI_DMA_FENCING.md)
records hosted ownership and DMA workspace integration. Live transport,
platform fencing and virtual enforcement remain unqualified. DM38 stays active.

## DM38-6R4R1 bounded xHCI transport

The [live transport report](DISK_MANAGER_PHASE_DM38_6R4R1_LIVE_XHCI_DMA_ENFORCEMENT.md)
records the controller session, registry-backed ring operations and remaining
platform fencing requirements. The session has no boot-time platform provider.
Virtual enforcement and physical operation remain unqualified. DM38 stays active.
