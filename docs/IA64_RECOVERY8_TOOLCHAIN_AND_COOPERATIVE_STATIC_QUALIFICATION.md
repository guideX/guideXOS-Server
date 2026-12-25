# IA64-RECOVERY8 toolchain and cooperative static qualification

**Outcome C — `IA64_RECOVERY8_WSL_REGRESSION`.** Ubuntu-24.04 root `/bin/true` did not return within the 15-second host timeout. The health sequence stopped at that first Linux executable probe. No IA-64 build, toolchain qualification, static suite, or guest execution was attempted.

## Repository preflight

- Repository: `D:\dev\guideXOSServer_IA64`.
- Branch: `IA64_SUPPORT`.
- Starting HEAD: `f3b37434ef76f4407007d5f8bac479001ea0c0f5`, matching the requested starting commit.
- Upstream: `origin/IA64_SUPPORT`, ahead/behind `0/0`.
- Initial tracked worktree: clean.
- Initial untracked content: `docs/IA64_REPOSITORY_RESTORATION_RECOVERY1.md`; preserved and not staged by this phase.
- `git status --short --ignored --untracked-files=all` showed no ignored entries.
- `git fsck --full --no-reflogs` returned no diagnostics.
- RECOVERY1 through RECOVERY7 and the surviving IA64-5AR11/5AR12 reports were reviewed. Their historical results are not counted as RECOVERY8 execution.

The ending source/worktree HEAD before this report and support index were written was still the starting HEAD. The local documentation closeout commit is available with `git rev-parse HEAD` after commit.

## Bounded WSL health sequence

The host-enforced timeout for each basic probe was 15 seconds. Probes were sequential. Times are UTC.

| Step | Exact command | Identity | Start UTC | End UTC | Duration | Result |
|---|---|---|---|---|---:|---|
| WSL management status | `wsl.exe --status` | Windows host | `2026-12-25T00:24:26.4150452Z` | `2026-12-25T00:24:26.8663579Z` | 426 ms | Exit 0. Default distribution `Ubuntu-24.04`; default version 2. WSL1 unsupported notice. |
| Direct root executable | `wsl.exe --distribution Ubuntu-24.04 --user root --exec /bin/true` | Ubuntu-24.04 root | `2026-12-25T00:24:50.6256854Z` | `2026-12-25T00:25:05.8729345Z` | 15,183 ms including timeout cleanup | Host wait reached 15,000 ms; timed out. Stdout and stderr empty. No Linux exit status returned. |

The extra 183 ms is host-side termination and reap time after the 15-second wait expired. Only the timed-out `wsl.exe` client was stopped. No automatic retry was made. The sequence stopped immediately after this timeout; root observable output, development-user probes, non-interactive shell, Windows-mounted repository access, and Linux-native toolchain-directory access were not attempted. The distribution was not terminated or restarted.

RECOVERY7's successful bounded root journal request (5.5043503 seconds on December 22) remains historical evidence for that one request and boot. This new timeout means that success did not establish sustained WSL launch reliability. It does not identify whether the current stall is in WSL request handling, guest initialization, or process launch.

## Toolchain and candidate status

No current Linux toolchain path, version, dependency, or binary hash was inspected in RECOVERY8. The following required identities therefore remain unverified for the current environment: IA-64 GCC 13.5.0, IA-64 Binutils 2.41, Ski 1.5.1 at `/home/guidex/opt/ski-dfc2902`, Ski revision `dfc2902ea1423d9b32543a5daf8026213f2b37a1`, and the expected Ski SHA-256 `ff6b19cb87dbf2db39cda4478d0e49995c9a5ec9ddd05aac83191f4ba1e40b45`. Historical reports record the GCC and Ski identities, but they do not establish present availability. No substitute was used.

No candidate named `IA64-RECOVERY8-COOP-R1` was built. No ELF, manifest, provenance, disassembly, ELF validation, marker-oracle evidence, fresh static regression result, or candidate-resolved debugger plan exists. The historical IA64-5AR12 r5 r2 ELF and manifest were reported missing during RECOVERY1; they were not reconstructed or relabeled. The historical A marker interval `[0x124010,0x124020)` is a selected 16-byte check within stack `[0x115010,0x125010)`, not evidence for preservation of the entire stack.

## Static checks and runtime plan

No Windows or WSL static suite ran in this phase. Fresh pass/fail/skip counts are **Windows: 0/0/0 tests executed** and **WSL: 0/0/0 tests executed**; the Linux health command timed out before qualification. Historical suite counts in RECOVERY1 through RECOVERY7 and IA64-5AR11/5AR12 remain historical only.

The six-breakpoint runtime plan was not resolved against a new ELF, and its addresses, instruction slots, command file, and capacity were not freshly checked. No PTY setup, Ski process, instruction limit, CPU limit, wall limit, or cleanup path was exercised. No Ski guest or guideXOS kernel was launched.

## Scope and next phase

No source changes, package changes, WSL termination or shutdown, service restart, Windows reboot, disk operation, ETW recording, toolchain reinstall, Git history movement, or push occurred. This report and the RECOVERY8 index entry are the only intended changes.

Next, diagnose and restore bounded Ubuntu-24.04 process-launch responsiveness without interrupting unrelated workloads. Then rerun the complete sequential health sequence, verify the pinned tools and dependencies, audit the surviving cooperative source and independent marker tests, and only then consider a fresh static candidate. Any renewed Linux timeout should again stop the sequence. Ski execution still requires separate approval after candidate-specific static qualification.

If those gates pass in a later phase, recommend **IA64-5AR13 — Recovered Cooperative Runtime Qualification**, with one explicitly identified candidate and the bounded A → B → A → B → A → intentional SSC exit plan.
