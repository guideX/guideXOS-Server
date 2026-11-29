# S22R31 Non-Cooperative Termination Guest Qualification

Outcome: **QAC_UNAVAILABLE**
Guest qualification status: **NOT RUN; all S22R31 guest gates pending**

## Candidate identity

- Source branch: main
- Source implementation commit: 6ff44ff2ec4c69e491ae8e784f2f59c400cabed0
- Source tree: a5d31e53cb14d850d973c61ff92e6b75bd4e333a
- Candidate ISO: E:\CodexArtifacts\S22R31\candidate-diagnostic-6ff44ff2\artifacts\guideXOS-S22R31-CPL3-TERMINATION-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso
- ISO size / SHA-256: 90,245,120 bytes / 321660b3c96fd1e476d7676af8b2669fba068cc78448481baa85b0c1ab9a5ec3
- Embedded ESP SHA-256: acf7d587a33c45410b6516ce516f16a3572e81dbda34460b2220d32de8a518bc
- Kernel ELF SHA-256: 78a38ee890e754719b0b18221afa2343a9f3d586871bb63b37233f73fbedd3ff
- RAMDISK SHA-256: ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05
- Loader SHA-256: ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d
- Classification: DIAGNOSTIC — NOT PUBLIC RELEASE
- ESP packaging and verification: PASS; 17 files, FAT32, 90,177,536 bytes.
- ISO packaging and independent raw verification: PASS; UEFI El Torito, no-emulation boot image.

The accepted S22R30 ISO remains unchanged at SHA-256 4ac47c8276950ffa36d3cf5d49228e8c100ae9e0aed2c57279371bbd6f2ebf9c. The accepted source user-data image remains unchanged at SHA-256 3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148. No S22R31 guest was given a writable data image.

## Offline evidence

The default-off and S22R31 opt-in AMD64 kernel profiles built from the implementation commit. Both symbol audits pass with no imports or relocations. The S22R31 hosted lifecycle/eligibility contracts pass, as do the memory/frame-ownership, normal exit, #PF/#UD/#GP recovery, timer frame and context-switch ABI regressions. FAT/VFS/UserDataVolume, RAMDISK, Native ELF security, and Settings/desktop model/runtime regressions passed as summarized in RELEASE_S22R31_CANCELLATION_AND_REAPING_IMPLEMENTATION.md.

These results establish offline implementation and packaging only. They are not evidence of hardware IRQ delivery, CPL3 task termination, continuation execution, frame reclamation in a guest, desktop operation after termination, shutdown, or durable post-termination writes.

## QAC preflight and stop decision

Read-only QAC status/list/queue inspection reported:

- Coordinator online: guideXOS QAC 2.0.0.
- One managed QEMU process, zero foreign QEMU processes.
- One running managed acceptance reservation for guideXOSServer, reservation a0923d437e114c5b9faa13f142aa4b3c, held by another owner.
- One other acceptance request was queued (01e57a4b03264d35ab86570b454fd6e1); blocked: 0.
- An earlier snapshot showed a different active reservation (8123c8b07e474b859352460b8c022d0a) and an empty queue.

The exclusive acceptance lane was not available. Therefore no S22R31 reservation was requested and no QEMU guest was started. No host-side QMP command was issued, and no active owner's process, reservation or coordinator was changed. A final read-only census still showed a managed acceptance reservation e33a66c5932d4beb855f5f2ff8021c75 with child QEMU PID 16252, queue 0, blocked 0, and zero foreign QEMU processes. The guest stop conditions were enforced before workload launch. This is Outcome D, not a successful termination result.

## Gate matrix

| Gate | Required evidence | S22R31 status |
| --- | --- | --- |
| A — baseline | BootInfo v3, RAMDISK/root/Apps, GXOS-DATA-V1, Documents/AppData, desktop, three bounded CPL3 result-42 cycles and frame baseline | Pending; no guest boot |
| B — cancellation | Live CPL3 integer loop, IRQ0, three prior scheduler resumes, kernel-owned request, terminal transition, no task resume/exit, kernel continuation and CR3, resources reaped, frames baseline | Pending; no guest execution |
| C — continued operation | Fresh task 0x523200, vector 0x80, result 42, cleanup, timer/kernel progress and desktop responsiveness | Pending; no guest execution |
| D — regression and persistence | #PF recovery, another protected task, input/settings, /Apps/Documents/AppData, PacMan CPL0, guest shutdown and offline data verification | Pending; no guest execution |

No task reached a S22R31 guest execution interval. In particular, there are no [S22R31-CANCEL] request, [S22R31-CANCEL] acknowledged, [S22R31-REAP] result=PASS, or [S22R31] status=PASS guest serial markers to report. The ISO's embedded expected-marker description is a test plan, not observed evidence.

## Bounded follow-up plan

Before admission, recheck QAC status, reservation ownership, queue, foreign processes, and coordinator health. Proceed only when the acceptance lane is exclusive and owned by this run. Verify the exact ISO and a fresh disposable GXOS-DATA-V1 copy; attach the ISO read-only and keep network disabled. Start QEMU only through the QAC acceptance CLI with a bounded external deadline and paused/QMP-controlled launch. Require Gate A before allowing the S22R31 non-cooperative task. Keep the first serial/QEMU/QMP evidence on any failure and stop further non-cooperative attempts if cancellation fails.

For Gate B, require the kernel request and acknowledgement markers, the same nonzero private-data progress at request and continuation, zero voluntary-exit dispatches, a matching task generation, kernel CR3, inactive task descriptor, off-stack reaping, and baseline frame accounting. Require the fresh Gate C task and desktop operation after reaping. Run the fault, application, input and storage checks only after those gates pass.

Ask the guest to shut down normally after the regressions and verify guest shutdown, QEMU child exit and QAC reservation release. Inspect only the disposable data image offline; compare a known test document if one was saved. Record host QMP quit separately from guest shutdown. If any gate is not completed, report it as pending; do not infer success from a heartbeat, a host stop, or an ISO build.

## Acceptance result

S22R31 provides an opt-in kernel-owned termination implementation and passing hosted and freestanding evidence. It does not yet demonstrate termination in an AMD64 guest. Outcome A is not established. Guest-requested shutdown and durable post-termination writes are also unqualified. The precise missing property is an exclusive authorized QAC acceptance interval for the built S22R31 candidate.
