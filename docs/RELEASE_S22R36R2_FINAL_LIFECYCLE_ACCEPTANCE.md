# S22R36R2 final lifecycle acceptance

**Outcome `S22R36_FINAL_GUEST_ACCEPTED`.** Diagnostic only. **NOT PUBLIC RELEASE.** The branch is ready for a reviewed fast-forward decision within the tested one-vCPU scope.

## Provenance

The reconciled checkout began at `7eca1c4c1d033e0ffd6b86b93ce52c7e3e1f953d` on local `codex/s22r36r1`, tracking `origin/codex/s22r36`. Live SSH returned main `f7e298ef2d0e66f3e83ff88de980f18adea5f9b9` and development `7eca1c4c1d033e0ffd6b86b93ce52c7e3e1f953d`. The starting branch was 15 ahead and zero behind. The tested source is `acbf7ddad18b2dd71a6a7706087a2b44fcb5a8ee`. Subsequent closeout changes are documentation only.

The S22R35 commits and S22R36 resource commits remain ancestors. Merge `d4e90c7e` retains the PHYSICAL1 changes to main.cpp, pit.cpp and its report. The primary main checkout and original S22R36 checkout were preserved. The branch diff contains source, tests and documentation, with no disk images, release packages or signing material.

## Builds and scope

The unchanged R1 image `D:\CodexArtifacts\S22R36R1\diagnostic-6.iso` matched SHA-256 `c2a5d25e5f32d25a9e491ba37c034358afd371591c850441dabaaf8f4e7d27a6` from source `88b09d937385e20101abaf88151870f5bb2da4e8`. Its historical A–D qualification remains valid for that image. R2 also used it for desktop and shutdown exploration.

The R1 image lacks an enabled new persistence probe. Commit `5e185f74` adds an opt-in probe using the existing VFS exclusive create, close with FAT flush, reopen and byte comparison. The selected device must have stable ID GXOS-DATA-V1. No write operation was added to the protected syscall ABI.

The first R2 candidate passed once and then rejected recovery during the fault test. The composite survivor readiness check requires observed workload progress. The diagnostic could fault before that observation. Commits `ec945ed4` and `acbf7dda` add a bounded user diagnostic wait for the kernel to publish observed survivor progress to the live fault task. The recovery checks remain in force. Four subsequent managed boots passed the service gates. The failure and earlier candidates remain in the evidence directory.

The synchronized image `D:\CodexArtifacts\S22R36R2\diagnostic-synchronized.iso` has SHA-256 `15d228c39d8d2239cf93daeabf2832cdb8ea96884e993e7d186f4ad2a9332bee`. The clean build used Public Preview security, S22R36 diagnostic and R2 persistence flags. Build receipts are `diagnostic-synchronized.manifest.json` and `default-off.manifest.json` in the R2 artifact directory.

The fresh clean default-off kernel has SHA-256 `4b8514aeb335237240615c97c579b624e9516d43dfc8a0b34da8c681f13f8552`, matching R1. Symbol search found no protected resource service, payload or persistence probe. No release markers or signing state were changed.

## Managed guest evidence

All paths below are relative to `D:\CodexArtifacts\S22R36R2\r2-guest-run`. Each run retains its manifest, serial, QMP transcript, summary and disposable image.

* `S22R36R2-20261218T145725Z-ffd1f304` is the full lifecycle run. QAC 2.0 reservation `6a74c41202f24eab8f40a47303a4bf40` was owned by the verified guideXOSServer CLI process PID 11468, QEMU PID 9992. Paused QMP confirmed one vCPU, TCG qemu64,-xsave,-avx, no network, read-only ISO and firmware, and writable disposable data.
* Gate A passed the baseline mounts, processor-state and scheduler checks. Gates B and C passed real CPL3 open/read/EOF/close, 956 bytes per task and cross-owner rejection. Gate D passed fault and cancellation cleanup, survivor read after reaping, stale EBADF and result 42. The service reported zero open handles and baseline frames. Task generation and RSP0 ownership checks remained active.
* Gate E1 passed mouse movement, Start, Settings launch and close. See `start-sync.ppm`, `settings-sync.png` and `closed-sync.ppm`. PIT and desktop processing continued. F12 launched the trusted CPL0 PacMan and Escape returned to the desktop. See `native-key-sync.png`, `native-key-exit-sync.png` and the serial PASS marker.
* Gate E2 passed guest create, close/flush and readback of /Documents/R36R2.TXT. The predetermined UTF-8 content is `S22R36R2 guest persistence probe v1` followed by a newline. It is 36 bytes, SHA-256 `c181fea4bca5f9d8732320552b3932b3a8646734d95ab63eb53b90300fe5d11a`. Read-only PyFatFS inspection found /R36R2.TXT with that size and hash. The inventory differs only by the probe and firmware /NvVars. See `offline-inventory.json` in the full lifecycle run and `probe-expected.json` in the artifact root. The original source image remained unchanged at `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`. Sudden-power-loss durability remains untested.
* Gate E3 passed the guest shutdown confirmation, captured in `shutdown-sync.ppm`. Serial recorded system-shutdown and both S5 and Bochs port writes. QMP recorded guest=true, reason=guest-shutdown and shutdown status before host quit cleaned up the no-shutdown process. QAC exit code was zero. QMP cannot identify which port write triggered shutdown.
* Repeat service boots `S22R36R2-20261218T150044Z-ef0fd89e`, `S22R36R2-20261218T150105Z-273b5245` and `S22R36R2-20261218T150125Z-5c014d43` passed and used host quit for cleanup. They provide service repetition evidence only.

The initial admission was blocked by another QAC owner. The earlier candidate failure is preserved in `S22R36R2-20261218T144850Z-1ab01d90`. An earlier desktop run ended with host quit. Final QAC state was online with zero sessions, reservations, queued work and QEMU processes.

## Hosted tests and stack review

Protected syscall and task contracts, memory foundation, scheduler, termination, exception recovery, timer, context switch, extended state, Native ELF security, FAT persistence and mount diagnostics, VFS read and mount integrity, Settings runtime and presentation, user-data policy, RAMDISK integrity and the assembly stack test passed. The protected contract, scheduler and assembly tests were rerun after the final diagnostic source changes. Initial invocations missing required output arguments were corrected.

The new diagnostic wait uses registers and the task-private data page. It leaves the interrupt entry and return assembly, syscall ABI and task stack layout unchanged. The R1 report retains individual compiler stack measurements. No new whole-kernel nested stack bound was established.

## Integration recommendation

Live main remained `f7e298ef2d0e66f3e83ff88de980f18adea5f9b9` at closeout and is an ancestor of this branch. The development branch is eligible for an ordinary reviewed fast-forward. Verify live refs and a clean primary checkout again before integration. The owner can then run the following in the primary checkout after review.

    git fetch origin
    git switch main
    git merge --ff-only origin/main
    git merge --ff-only origin/codex/s22r36
    git push origin main

No merge or push to main was performed in this phase. The existing development branch is published separately.

Physical xHCI input, DMA/IOMMU admission and physical Modern Input remain unqualified. The managed run used FXSAVE. XSAVE/AVX hardware qualification remains separate. S22R37 should begin only after reviewed integration and a design for the next protected application boundary. Trusted PacMan remains CPL0. General Native ELF CPL3 execution remains outside scope.
