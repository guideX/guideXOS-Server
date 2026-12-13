# SECURITY3G-R10R1 RFLAGS Guest Acceptance

**Outcome: `SECURITY3G_R10R1_QAC_DEFERRED`**

**Date:** 2026-12-13 (Pacific)

**Source branch/HEAD at preflight:** `SECURITY_SETTINGS` / `0024a2a9da6aa46915eef56646d05957b58d9b90`

## Result

The frozen R10 candidate passed the recorded artifact and source-provenance checks. No guest was launched because the fresh authoritative QAC preflight found one unmanaged/foreign QEMU process and explicitly blocked acceptance reservations. No reservation or admission request was submitted. The candidate remains preserved under `out/validation/security3g-r10/candidates/rflags-loop-32-pass/`.

This is a QAC deferral, not a guest pass or a guest failure. R10R1 has no fresh guest measurements for RFLAGS, PIT switches, resumptions, CPU state, workload checksum, lifecycle, desktop/service progress, or unsupported-CPU behavior.

## Repository and source provenance

- Repository: `D:\dev\guideXOSServer_SECURITY_SETTINGS`
- Branch: `SECURITY_SETTINGS`
- Source HEAD: `0024a2a9da6aa46915eef56646d05957b58d9b90`
- GitHub `SECURITY_SETTINGS` compared identical to that commit (`ahead_by=0`, `behind_by=0`).
- The R10 source base `97daf28f710dc53708a1c4d5d5e6ab41029ca0ad` is an ancestor. The commit changes consist of the seven files hashed by the R10 source manifest and the R10 report. All seven source-file SHA-256 values match the candidate's recorded build inputs.
- `git fsck --full --no-reflogs` completed with exit code 0 and no missing/corrupt-object errors; it reported dangling objects, which were left untouched. The working tree was clean before this report was added. Candidate and run evidence under `out/` is ignored by Git.

The candidate source manifest retains its original base commit. It was not rewritten: the current committed source was matched by per-file SHA-256, and the 175 recorded kernel link inputs, link response, kernel PE/ELF, and pilot ELF were independently checked against their recorded hashes.

## Frozen candidate verification

Candidate manifest SHA-256: `1c056ee067d75bdfff5ac9963c1e78aa79ec17c4425f5092ca3488688b8e6ae5`.

| Artifact | Verified SHA-256 |
| --- | --- |
| Kernel ELF | `3c8f269c26aebbf0de415c7df6b6818bf7977975ba437941e13da18baef0fd25` |
| Pilot ELF | `cae267ad0db1ec2a258eeb7c7ba34785594726e2abb35791f8da3d270decd91f` |
| 52-file ESP tree | `6b37484af18ed4c71718d52c06dc11d348663b9df65a9e8f4179d787b2f89bd6` |
| UEFI bootloader | `b80db0395234b037c881a0a80bb9a12d9581ed8f112486c4c85dbfaa2c43f0ea` |
| Ramdisk | `8abc0482c83c2c00d55377506bde6c64f245bcfc2943788271ca64f7f18195fb` |
| OVMF VARS template | `5d2ac383371b408398accee7ec27c8c09ea5b74a0de0ceea6513388b15be5d1e` |
| QEMU 11.0.0 executable | `a930e028f93d0fa47e4d58bdad2432f7466dc2b6af0ae376f77ef7a298ffdd02` |
| OVMF x86_64 CODE | `33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a` |

The installed VARS template has the same hash as the candidate template. The candidate identifies the production Native ELF pilot and the proof-only timer-preemption flags. The pilot ELF retains 4 KiB load alignment and the expected 32-byte `.rodata` alignment. The measured code bytes at `0x202e41` are `E2 FE 9C`: the flag-neutral `LOOP` followed immediately by `PUSHFQ`.

All 25 candidate integrity checks passed, including all 175 recorded kernel link-input hashes. Detailed results are in `out/validation/security3g-r10r1/candidate-preflight.json`.

## QAC admission gate

QAC is installed under `D:\dev\QAC`. Its CLI and coordinator were verified from the current QAC source checkout at `1ea193258690f9e7b39390b101a117166ef8bbdd`; the coordinator reported version `2.0.0`. The current CLI SHA-256 is `1b0911d84d9adb833e003e72fb373f0770a93fe3e1a5d197e0e090717c50d7ec`. This differs from the R10 historical CLI hash because the installed QAC build has since changed; the current source revision and executable product version agree.

The fresh preflight at `2026-12-13T07:29:03-08:00` reported:

- Coordinator online, PID `24008`, owned by the current Windows account.
- Managed reservations: `0`; managed sessions: `0`; queue: `0`.
- One foreign process: `qemu-system-sparc.exe`, PID `31008`, parent PID `32968`, under `C:\Program Files\QEMU\qemu-system-sparc.exe`.
- QAC marked the process unmanaged/foreign and stated that acceptance reservations are blocked. Exclusive acceptance eligibility was false.

An earlier read-only status query had seen no QEMU processes; the later pre-admission snapshot above is the state used for the gate decision. No guest was launched while that blocker was present. There is no R10R1 reservation ID, managed QEMU child PID, or QMP endpoint. No other owner's process was contacted, stopped, or modified.

The exact status/list/queue snapshot is `out/validation/security3g-r10r1/qac-preflight-positive.json`. Current CLI and coordinator executable identities are in `qac-installation-identity.json`.

## Guest qualification status

| Requirement | R10R1 evidence |
| --- | --- |
| Positive AMD64 guest boot and pilot | Not run; QAC admission blocked |
| Pattern 1 (`0x255`, mask `0xAD5`) and in-loop preemption | Not measured |
| Pattern 2 (`0xA90`, mask `0xAD5`) and in-loop preemption | Not measured |
| Per-pattern PIT IRQs, timer switches, and resumptions | Not measured |
| GPR/SIMD/XSAVE preservation and checksum `0xE9B4358A6BD589A0` | Not measured in R10R1 |
| Service and desktop progress, input observations | Not measured in R10R1 |
| Application completion and stack/resource cleanup | Not measured in R10R1 |
| `qemu64` unsupported-CPU negative qualification | Not run; positive guest did not pass its gate |
| QAC guest shutdown and reservation release | Not applicable; no reservation was created |

R9 remains historical evidence of 135 authentic timer-driven switches/resumptions, CPU-state checks, the workload checksum, service/render progress, lifecycle cleanup, and safe `qemu64` rejection on the R9 kernel. R10 remains offline evidence for the bounded probe and its focused regressions. Neither is counted as fresh R10R1 guest evidence.

SECURITY3G is not formally accepted. Resume R10R1 only after a fresh QAC preflight reports exclusive acceptance eligibility; run the positive candidate first and consider the negative CPU run only after the positive guest meets its essential gates. Do not start SECURITY3H automatically.

## Git delivery

This report is the only tracked change from R10R1 and is committed locally. The GitHub branch was checked at the source HEAD `0024a2a9da6aa46915eef56646d05957b58d9b90`; a normal fast-forward push was attempted and rejected with `Permission denied (publickey)`. The report commit is preserved locally, leaving `SECURITY_SETTINGS` one commit ahead of `origin/SECURITY_SETTINGS`. No force push or connector-assisted ref update was used.

## Evidence files

- `out/validation/security3g-r10r1/candidate-preflight.json`
- `out/validation/security3g-r10r1/qac-preflight-positive.json`
- `out/validation/security3g-r10r1/qac-installation-identity.json`
- `out/validation/security3g-r10r1/r10r1-result.json`
