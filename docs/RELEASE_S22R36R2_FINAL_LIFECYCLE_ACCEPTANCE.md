# S22R36R2 final lifecycle acceptance

**DIAGNOSTIC — NOT PUBLIC RELEASE.**

## Provenance

Starting checkout `codex/s22r36r1` at `7eca1c4c1d033e0ffd6b86b93ce52c7e3e1f953d`. The existing remote development branch is `origin/codex/s22r36`. Live SSH verification returned main `f7e298ef2d0e66f3e83ff88de980f18adea5f9b9` and development `7eca1c4c1d033e0ffd6b86b93ce52c7e3e1f953d`. The starting branch was 15 ahead and zero behind. Merge `d4e90c7e` retains PHYSICAL1 changes to main.cpp, pit.cpp and its report. S22R35 and S22R36 are ancestors. The primary checkout and original S22R36 checkout were left unchanged.

## Builds

The unchanged R1 ISO `D:\CodexArtifacts\S22R36R1\diagnostic-6.iso` matched SHA-256 `c2a5d25e5f32d25a9e491ba37c034358afd371591c850441dabaaf8f4e7d27a6`, built from `88b09d937385e20101abaf88151870f5bb2da4e8`. Gates A–D passed historically in the R1 managed FXSAVE guest.

The unchanged image lacks the compile-time persistence probe. Commit `5e185f74` adds an opt-in R2 probe using the existing VFS create, close/flush and readback contract. It creates /Documents/R36R2.TXT exclusively on the selected GXOS-DATA-V1 device. Expected UTF-8 content is `S22R36R2 guest persistence probe v1\n` with a final newline, 36 bytes, SHA-256 `c181fea4bca5f9d8732320552b3932b3a8646734d95ab63eb53b90300fe5d11a`. The diagnostic ISO SHA-256 is `dad8c753a4339fe060898af7c595098c7ef9a98a8b45436e8eff2aae84e762bd`. It remains under D:\CodexArtifacts\S22R36R2. No syscall ABI, task authority or stack transition was changed.

Clean Public Preview default-off build passed. Kernel SHA-256 `4b8514aeb335237240615c97c579b624e9516d43dfc8a0b34da8c681f13f8552` matches R1. Symbol search found no protected resource service, payload or persistence probe. No release markers or signing state were changed.

## Hosted regressions

Protected syscall and task contracts, memory foundation, scheduler, termination, exception recovery, timer, context switch, extended state, Native ELF security, FAT persistence and mount diagnostics, VFS read and mount integrity, Settings runtime and presentation, user-data policy, RAMDISK integrity and assembly stack tests passed. Initial test invocations omitted mandatory output arguments and were rerun successfully. Logs are under D:\CodexArtifacts\S22R36R2.

## Guest evidence

The unchanged R1 image ran through QAC 2.0 acceptance reservation f25ce7d986054768bbc654a26b7ed3ac for a different project run, which blocked the first R2 admission. The R1 run at D:\CodexArtifacts\S22R36R2\guest-run\S22R36-20261218T141542Z-6f675fa4 used one vCPU, TCG qemu64,-xsave,-avx, no network, read-only boot media and a disposable data copy. Its screenshots show mouse movement, Start and Settings. The shutdown dialog was confirmed through guest input. Serial recorded the shutdown path and QMP recorded guest=true, reason=guest-shutdown before host quit cleaned up the -no-shutdown process. The two power-off port writes prevent attribution to a single port. QAC released the session. The source image remained unchanged.

The R1 screenshot sequence did not conclusively establish the post-Settings PacMan regression. Historical R1 qualification includes keyboard PacMan launch and return. R2 guest and offline persistence evidence follow below.

## R2 guest disposition

Pending.

## Integration

No merge into main is authorized in this phase. Verify live ancestry and branch cleanliness before the owner performs a reviewed fast-forward. Preserve the Public Preview policy and trusted CPL0 PacMan path. Physical xHCI, DMA/IOMMU admission, physical input, and XSAVE/AVX hardware qualification remain separate. A successful flush and readback do not establish sudden-power-loss durability. S22R37 requires reviewed acceptance and a separately designed application execution boundary.
