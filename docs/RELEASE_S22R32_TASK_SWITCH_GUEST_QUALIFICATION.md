# S22R32 Task-Switch Guest Qualification

## Candidate and outcome

The isolated diagnostic candidate is:

`D:\CodexArtifacts\S22R32\candidate-diagnostic-s22r32-multitask-20261130`

Its ISO is labeled **DIAGNOSTIC — NOT PUBLIC RELEASE**. The candidate uses the accepted S22R31 ESP contents, bootloader, and read-only RAMDISK as its base, with a separately built S22R32 diagnostic kernel. The S22R31 ISO and the accepted data image were not modified. Exact source commit/tree, kernel and loader hashes, RAMDISK and ESP identities, build flags, dependency revisions, ISO hash, and verification reports are in the candidate's `artifacts/build-identity.txt` and `manifests`.

**Outcome D — `QAC_UNAVAILABLE`.** The local QAC CLI and `GUIDEXOS_QAC_CLI` configuration were absent, and no managed QAC tool was exposed. Live reservation, queue, and ownership state could not be read. No guest was started, no data-volume copy was attached, and no attempt was made to clear or restart QAC. This is an availability/evidence limit; it is not a guest failure or an Outcome A scheduling acceptance.

## Offline results

- New queue/context contract and 19 related hosted regressions: PASS.
- Default diagnostic-off AMD64 freestanding build with the Public Preview security profile: PASS.
- S22R32 diagnostic-on AMD64 freestanding build with the Public Preview security profile and S22R31 FAT/RAMDISK diagnostics: PASS; S22R32 is opt-in and requires S22R31 termination support.
- Diagnostic stack-usage/call-graph build: PASS; targeted frames and kernel-wide caveats are recorded in [the implementation note](RELEASE_S22R32_RUNNABLE_QUEUE_IMPLEMENTATION.md).
- ELF/PE symbol audits: PASS; no relocations or dynamic imports/dependencies remained in either pair.
- New UEFI El Torito ISO creation and independent structural verification: PASS.
- Guest boot, actual timer-driven A/B switching, A/B progress/checksums, post-switch normal CPL3 task, desktop/storage regression, shutdown, and persistence: NOT RUN.

The current logs and binaries prove build and hosted contracts only. They do not prove that either protected task entered CPL3 in a guest.

## Expected guest contract

The kernel runs the established startup and S22R31 gates first: trusted root and `/Apps`, the `GXOS-DATA-V1`-backed `/Documents` and `/AppData`, package discovery, three normal CPL3 result-42 cycles, S22R30 timer preemption, S22R31 termination/reaping, and a fresh result-42 task. S22R32 starts only if those gates pass.

Task A (`0x523300`) computes XOR of `1..100000000`, expected `100000000`. Task B (`0x523301`) computes the sum, expected `5000000050000000`. Each has a unique generation, CR3 root, and private code/data/stack frames. Neither yields. The scheduler must observe the actual initial task-identity sequence `A,B,A,B`, at least three identity changes, progress and a saved/resumed context for each, both completion markers and checksums, two off-stack reaps, empty queue, baseline frame accounting, intact stack canaries, and a subsequent normal result-42 task.

Expected log families include `[S22R32-SWITCH]`, `[S22R32-COMPLETE]`, `[S22R32-RESULT]`, `[S22R32-SEQUENCE]`, `[S22R32-REAP]`, `[S22R32] status=PASS`, and `[S22R32] post-task result-42=PASS`. No such guest markers were observed in this qualification run.

When an exclusive managed session is available, use the exact candidate ISO read-only, network disabled, and a fresh disposable copy of the qualified data image attached as `ide-hd` with label `GXOS-DATA-V1`. Prefer one vCPU because the scheduler has no SMP synchronization or CPU-owner assertion. Capture the configured CPU count, QAC owner/reservation, full serial log, QMP/device evidence, exit event, and QAC release. Stop at the first missing prerequisite gate, invalid context, wrong sequence, checksum mismatch, cleanup failure, or unsafe behavior. Do not run the multi-task fault/cancellation scenarios: they are not implemented. Host QMP stop is cleanup and is not guest shutdown or a scheduling result.

## Unqualified guest gates

No evidence is available for Gate A boot/storage readiness, Gate B genuine switching, Gate C guest cleanup, Gate D fault/cancel isolation, or Gate E desktop/input/settings behavior. Hosted checks passed for RAMDISK/FAT/VFS, UserDataVolume policy, 44 FAT-persistence checks on an isolated image copy, Native ELF policy, Settings inventory/presentation/runtime (including 908 runtime checks), and compositor pointer/resize/window interaction contracts. They do not replace guest checks. Normal shutdown, QEMU exit, QAC release, live desktop response, and offline guest user-data readback were not observed.

## Next milestone

First run this exact candidate under an exclusive, bounded, managed single-vCPU guest session and record the actual sequence and cleanup. If A/B scheduling passes, S22R33 should define per-task fault/termination ownership and continuation rules, then qualify one task faulting or terminating while the other remains runnable. General Native ELF scheduling, per-task kernel entry stacks/RSP0, blocking and wakeup, extended CPU state, and SMP synchronization remain separate prerequisites.
