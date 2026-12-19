# IA64-RECOVERY3 WSL and static qualification

**Outcome D — `IA64_RECOVERY3_WSL_BLOCKED`.** The owner approved one targeted termination. Termination succeeded, but the subsequent bounded startup timed out. No guest was launched.

## Repository and host evidence

Starting HEAD `1b74921e7301772a4b8266c68dbd8f08f0a2bdc9`, branch `IA64_SUPPORT`, tracking `origin/IA64_SUPPORT`, locally 0 ahead and 0 behind. Origin is `git@github.com:guideX/guideXOS-Server.git`; no fetch was performed. The tracked tree was initially clean; the pre-existing untracked `docs/IA64_REPOSITORY_RESTORATION_RECOVERY1.md` remains untouched. Initial ignored-file status listed no ignored paths. Historical reports and cooperative probe source and host tests are available. RECOVERY2 records the source audit and missing historical candidate; those findings are historical, not fresh target qualification. Git integrity inspection did not complete within the available bounded window; it remains unverified in this phase.

WSL 2.7.11.0 reports kernel 6.18.33.2-2 on Windows 10.0.26300.10253. Initial `wsl --list --verbose` reported the sole registered distribution Ubuntu-24.04 stopped, version 2. `wsl --version`, `--status`, and list succeeded in approximately 0.06 seconds each. WSLService and vmcompute were running. A single minimal `wsl -d Ubuntu-24.04 --exec /bin/true` startup timed out after 20.03 seconds with no stdout or stderr; only the timed-out client was stopped. A subsequent list reported Ubuntu-24.04 running. This distinguishes responsive host management commands from a failed minimal distribution command, but does not establish the underlying fault or rule out a shared service problem. No other distribution was listed as running. Windows process inspection showed WSL clients and service; it cannot inventory Linux processes. No matching errors were returned in the sampled System error events from the preceding seven days; the WSL log-name query returned none.

The registered ext4.vhdx exists and was 12,939,427,840 bytes. Windows reported approximately 67.8 GB free on C:, 626.6 GB on D:, and 5,259.7 GB on E:. Free space inside Ubuntu is unverified. No disk operation was performed.

## Workload impact and gate

Ubuntu now reports running, but the timed-out minimal command prevents verifying its active workloads or filesystem state. Termination can interrupt compiler and linker jobs, other guideXOS architecture builds, background scripts, services, shells, other processes in this distribution, and unflushed writes. The initial stopped state does not prove the present distribution is quiescent. No backup or successful Linux workload inventory was verified.

## Approved recovery attempt

The owner explicitly approved `wsl --terminate Ubuntu-24.04` once. Immediately before the action, the distribution reported Running. The command exited 0 in 0.44 seconds and the next listing reported Stopped. One bounded startup using Bash without profiles attempted identity, filesystem and disk checks. It timed out after 30.03 seconds with empty stdout and stderr. The subsequent listing reported Running. The timed-out client was stopped by the timeout handler. Linux health and workload state remain unverified.

No further startup or termination was attempted. No global shutdown, service restart, disk operation, unregister or reboot occurred. The targeted operation could have interrupted workloads or unflushed writes as described above. No evidence establishes whether such interruption occurred.

Starting HEAD for this recovery attempt was `d03c04c10ccacee4d602442748ea5c36961389f6`. The final local commit records this update. Resolve its full identity with `git rev-parse HEAD`.

## Validation and blockers

Fresh Windows host `python -B -m unittest discover -s tests -p 'ia64*test.py'`: 216 tests, 208 passed, 8 skipped, 0 failed; negative fixture diagnostics are expected. `git diff --check` passed before documentation changes. Pinned compiler, binutils, Ski hash and Linux dependencies remain unverified. No new ELF, manifest, disassembly, marker evidence or candidate-specific breakpoint plan exists. ELF and target disassembly checks, readelf lint, FP codegen and Mbed TLS verification remain blocked; no guest acceptance is implied. No Ski guest, kernel build/execution, QEMU or QAC was run and nothing was pushed.

Next: investigate Windows-side WSL startup diagnostics and event traces without disrupting the distribution. Any broader recovery action requires separate authorization. Once Linux responds, verify the pinned tools and dependencies before building a new static-only candidate. No target qualification or runtime plan can be certified yet.
