# REXX RECOVERY3 — Baseline and Ownership

**Assessment date:** 2026-11-29 (America/Los_Angeles)

**Integration checkout:** E:/dev/guideXOSServer_REXX_INTEGRATION
**Integration branch:** integration/rexx-recovery3

## Synchronization and ownership

- Recovered REXX checkout E:/dev/guideXOSServer is on REXX_SUPPORT at f2877f322dc391eb5677e5ec80c8653b1b3542cd. A GitHub commit comparison confirmed the live REXX_SUPPORT ref is identical. The local branch, index, and tracked source were clean before qualification; the pre-existing untracked RX37/RX38 evidence and recovery refs were preserved. The merge parents 8081e019c48dbb45a3874310bab4a9266f7cb23b and f873a105103ecb0fe45e6b5119f1acef140633c8 retain both RECOVERY2 sibling commits.
- The RECOVERY1 reconciliation, RECOVERY2 RX38 qualification, reconstruction plan, Mainline compatibility review, lost-integration inventory, and RECOVERY2 scorecard were read. They confirm that RX39/RX40 Server source objects were not recovered, RX38 is the authoritative interpreter tree, production source did not change from RX37 to RX38, and the old QAC result applies only to an unavailable historical artifact.
- Both checkouts use git@github.com:guideX/guideXOS-Server.git. Git fetch over SSH and HTTPS did not complete in this environment, so GitHub API comparisons were used to verify refs and commit ancestry.
- Active Mainline E:/dev/guideXOSServer was left unchanged. Its local main and origin/main refs are both 7df44761eeaf7bbc93662b21a82fb651e63bcf12. The worktree was clean at the initial ownership check, then later showed uncommitted S22R31 task-termination work in kernel/Makefile, kernel/arch/amd64/protected_task.asm, kernel/core/include/kernel/amd64_protected_task_contract.h, and kernel/core/protected_task.cpp, plus untracked kernel/core/include/kernel/amd64_task_termination_contract.h, scripts/test-amd64-task-termination-contract.ps1, and tests/amd64_task_termination_contract_test.cpp. No agent is active in this Codex task; the owner of those external edits is unknown. RECOVERY3 did not touch or import them. This branch stays on its exact committed baseline and must be reconciled with that work before any future mainline merge. The two QAC launcher paths flagged by RECOVERY2 were clean at inspection.
- The RECOVERY2 source checkout's hosted and sanitizer runners created fresh ignored outputs and updated its tracked sanitizer-run metadata. The updated metadata was copied into RECOVERY3 evidence, then the runner-generated tracked-file change was restored. Existing untracked qualification evidence remains preserved.

## Selected Mainline baseline

The selected committed baseline is 7df44761eeaf7bbc93662b21a82fb651e63bcf12, the current GitHub main head. It is one fast-forward commit beyond b22803be86146bd0517c50a7bbaecfe68d76265a. GitHub comparison shows that the only changed path is docs/RELEASE_S22R30_PREEMPTION_GUEST_QUALIFICATION.md, with four additions and two deletions; there are no kernel or build changes. The prior comparison from S22R29 head a367dae4de5810524d87f77237648039e7521f1d to b228 includes the S22R30 diagnostic source change at 1135bbb70510b98478b2e6d88bc0bc652e2c6c22 and the report commit. The integration build leaves S22R30_TIMER_PREEMPTION_DIAGNOSTIC off.

S22R30 adds a 16 KiB timer IRQ IST stack and a separate 16 KiB scheduler stack only when its diagnostic flag is enabled. Its committed reports describe a finite integer-only CPL3 task that was interrupted, resumed, completed, and reaped. General scheduling, forced termination, SIMD state, asynchronous destruction, and broader preemption remain outside that evidence.

The committed S22R29 report docs/RELEASE_S22R29R1R3_CPL3_FAULT_TASK_OWNERSHIP_RECOVERY.md records guest mounts of /, /Apps, /Documents, and /AppData; three normal CPL3 tasks; processor-delivered #PF, #UD, #GP, and repeated #PF; task ownership checks and kernel continuation; cleanup and frame accounting returned to baseline; continued desktop/PIT operation; clean guest shutdown and QAC release. Current source retains the tested ownership and recovery paths. These results qualify only that diagnostic candidate and those fault classes. Durable post-fault writes, arbitrary vectors, SMP, and timer preemption are outside the S22R29 acceptance.

The current exception and optional S22R30 timer contracts both assert a 176-byte AMD64 frame. Vector, error, RIP, CS, RFLAGS, RSP, and SS offsets are 120, 128, 136, 144, 152, 160, and 168. RECOVERY3 did not modify interrupt, TSS, protected-task, Native ELF, or frame-ownership production source.

## Independent integration clone

The proposed target did not exist before this task. It was cloned independently with --no-hardlinks, its own object database, no .git/objects/info/alternates, and the verified guideX/guideXOS-Server remote. It began clean at the then-current a367dae4... snapshot, advanced first to b22803be..., then to 7df44761... after GitHub exposed the newer docs-only commit. No Mainline uncommitted files were copied. The import manifest and implementation changes are new to this clone.
