# S22R35 Guest Lifecycle Qualification

**Gate D — SETTINGS_MOUSE_GUEST_VERIFIED**
**Gate E — KNOWN_CONTENT_PERSISTENCE_VERIFIED**
**Gate F — GUEST_SHUTDOWN_VERIFIED**

These are independent managed-guest results. A lifecycle gate does not imply general Native ELF readiness.

## Guest runs and preservation

All QEMU sessions were owned by the authorized QAC 2.0 coordinator. The final lifecycle run was S22R35-FXSAVE-LIFECYCLE-20261208T010424Z-5e46a971, reservation c0f7e55f386d48efab39d0e7b08ba908. It used QEMU TCG, one vCPU, UEFI, no networking, the read-only S22R35 diagnostic ISO, and a disposable 128 MiB FAT32 user-data image. QAC reported QEMU exit code 0, no foreign QEMU processes, no remaining sessions, reservations, or queued work.

The run sequence and limitations are retained:
- WHPX run 003933Z-0e8980ce exposed XSAVE/AVX; it is an XSAVE regression run and was rejected as FXSAVE evidence.
- TCG run 004408Z-7cf075e7 completed the guest probe, but the old output parser failed to accept an unprefixed byte count and the bounded interaction window ended before UI qualification. Treat it as incomplete, not a lifecycle failure.
- TCG run 005732Z-f91951b0 verified pointer input and Settings open/close. Its interaction window ended before the guest shutdown confirmation was clicked. An initial offline comparison also treated firmware-mutated /NVVARS as user-data divergence.
- Final TCG run 010424Z-5e46a971 completed guest persistence and guest-originated shutdown. The runner was corrected to accept the guest's byte-count form and the offline comparator now excludes the probe file and UEFI /NVVARS; unchanged source-image hash is checked separately.

No unmanaged QEMU session was used.

## Mouse and Settings — PASS

Run 005732Z-f91951b0 accepted QMP/HMP mouse movement and button events. Guest PS/2 traces and screenshots show the pointer moving to the Start control and Settings row; the guest dispatched the native Settings launch. Settings acquired focus and rendered. A mouse click on the Settings close control shut the window down, returned focus to the desktop, and PIT heartbeat continued. A subsequent F12 launch and Escape return exercised keyboard dispatch after closing Settings.

Evidence is in D:\CodexArtifacts\S22R35\guest-run\S22R35-FXSAVE-LIFECYCLE-20261208T005732Z-f91951b0\output\screenshots\, including start-menu-open.png, settings-open.png, desktop-after-settings.png, and desktop-after-pacman.png, with the matching serial and QMP transcripts beside them.

This proves QEMU guest pointer/button handling and this Settings interaction path. It does not qualify physical xHCI, DMA/IOMMU admission, or physical desktop input. Those remain separate PHYSICAL1/Modern Input work.

## Known-content persistence — PASS

The final guest wrote and read back 40 bytes at /Documents/S22R35.TXT on the stable volume ID GXOS-DATA-V1. The guest emitted:

    [S22R35-PERSISTENCE] status=PASS stableId=GXOS-DATA-V1 path=/Documents/S22R35.TXT bytes=00000028 guest-write=PASS guest-read=PASS content-match=PASS

The known-content SHA-256 is 326cc53d7d212f574430c25c7a66c1e65e4c06f6fc771bab4af553a55ef51724. After QEMU exited, a read-only PyFatFS inventory found /S22R35.TXT, 40 bytes, with the same hash. The offline comparison matched the original file/directory inventory when excluding the new probe and UEFI's mutable /NVVARS file.

The accepted source user-data image was E:\CodexArtifacts\S22R22\persistent-data\guidexos-user-data.img, SHA-256 3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148; its hash remained unchanged. Guest writes were made to a disposable copy. The disposable image changed from the source-copy hash to 9242deb3c6af8b9cc38d3fa5bcdb0a55527c01325240214e6043d51eb8c4ebdc; the complete hashes and file inventory are preserved in D:\CodexArtifacts\S22R35\guest-run\S22R35-FXSAVE-LIFECYCLE-20261208T010424Z-5e46a971\execution-summary.json.

Hosted persistence regressions also passed: FAT persistence 44/44, VFS hosted read 4/4, VFS mount-table integrity 19/19, and user-data volume policy 9/9.

## Guest-originated shutdown — PASS, with scope

In run 010424Z-5e46a971, the Start menu Shutdown action opened the confirmation dialog; a mouse click selected Yes. Serial output recorded [SHUTDOWN] final reason=system-shutdown, followed by the S5 request to I/O port 0x0604 with value 0x3400 and the Bochs fallback request to 0xB004 with value 0x2000. QMP observed SHUTDOWN guest=true reason=guest-shutdown, then query-status reported shutdown and running=false.

The QEMU machine was launched without an isa-debug-exit device. After guest shutdown was observed, the harness used QMP host quit to finish the -no-shutdown process; the later guest=false reason=host-qmp-quit event is host cleanup, not the guest shutdown evidence. The guest event and stopped status were recorded first.

The UI-driven guest shutdown path is verified. The generic QMP event cannot identify which of the two sequential port writes triggered QEMU power-off. Current code uses the fixed S5 port path and does not discover the FADT-described ACPI PM control block. There is no dedicated ACPI hosted contract test; those are follow-up compatibility items, not reasons to relabel this observed guest event as host cleanup.

## Artifacts and status

The diagnostic ISO SHA-256 is 8ff7ee1a0589d273e32be360beccc13729964821210bde91b976f1067976d33a. The accepted S22R34 ISO hash and source user-data image hash remain unchanged. Raw logs, QMP transcripts, coordinator preflight/final status, screenshots, and the machine-readable execution summary are kept outside the repository under D:\CodexArtifacts\S22R35\guest-run\.

Final QAC state: coordinator online; 0 QEMU processes (0 foreign); 0 managed sessions; 0 reservations; 0 queued reservations.