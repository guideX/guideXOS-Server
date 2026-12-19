# IA64-RECOVERY4 Windows-side WSL diagnostics

**Outcome C — `IA64_RECOVERY4_MORE_EVIDENCE_REQUIRED`.** Host management responds. A direct root executable also timed out, so login-shell profiles alone cannot explain this attempt. Available evidence cannot distinguish a WSL service request stall, VM initialization, or Linux initialization. No disk corruption is established.

## Repository and scope

Path `D:\dev\guideXOSServer_IA64`, branch `IA64_SUPPORT`. Starting HEAD `7b631010b322f79aeb2212c0559d232d8c19c0cd`; HEAD remained the same through diagnostics and before the report commit. The report commit is the ending HEAD, obtainable with `git rev-parse HEAD`. The pre-existing untracked `docs/IA64_REPOSITORY_RESTORATION_RECOVERY1.md` was preserved. No history movement, cleanup, push, or implementation changes occurred.

## Host observations

| Item | Observation |
|---|---|
| Windows | Windows 11 Pro, 26H2, build 26300.10253 |
| WSL | 2.7.11.0, kernel 6.18.33.2-2; status defaults to Ubuntu-24.04 and WSL 2 |
| Distribution | `wsl --list --verbose` reported Ubuntu-24.04 Stopped, version 2, before the probe. No post-probe listing was requested. |
| Services | WSLService, vmcompute and hns Running. No LxssManager was returned. Service status does not establish request completion. |
| Virtual Machine Platform | Win32_OptionalFeature InstallState 1 (enabled); HypervisorPresent true. DISM feature query required elevation. |
| Resources | Approximately 65,311 MiB visible RAM and 39,984 MiB free initially. CPU samples were 14%, 3% and later 91%; these do not establish sustained saturation. Initial physical-disk queue lengths were zero, with C: about 1.2 MB/s. No historical resource counters were available for RECOVERY3. |
| Processes | Before the probe, wslservice and vmcompute were present, with a separate vmmem process around 927 MB. Afterward vmmemWSL was about 1.27 GB, wslrelay and wslservice were present. CPU fields for protected processes were unavailable. No Linux workload inventory was obtained. |

The management commands `wsl --version`, `--status` and `--list --verbose` exited 0 in 0.062, 0.063 and 0.047 seconds. Host CPU and disk readings are short samples taken during this phase. They cannot establish conditions during the previous failure. Other development workloads were left alone.

## Storage metadata

Read-only registration inspection found the Ubuntu-24.04 WSL 2 base under `%LOCALAPPDATA%\wsl\{e5c586a6-69f8-4aec-b3f3-5eccf6d00270}`. `ext4.vhdx` exists there, length 12,939,427,840 bytes, created 2026-11-05 08:21:38 and modified 2026-12-19 08:14:32, local time UTC−08:00. File timestamps do not establish filesystem integrity. C:, D: and E: reported 67,231,072,256, 594,941,472,768 and 5,223,961,481,216 bytes free respectively. Win32_DiskDrive reported OK for all three devices; this is a coarse status. Guest free space is unknown. No image was mounted, copied, repaired or modified.

## Event evidence

Channel and provider discovery found Hyper-V Compute, Hypervisor and Worker Admin, Operational and Analytic channels. No Lxss or WSL named event channel was returned. Queries of the six dedicated Admin/Operational channels were denied to the current account. Analytic channels were not enabled or queried. Provider discovery is distinct from the Windows ETW providers described in Microsoft's debugging guide.

The RECOVERY3 report gives durations but no exact startup timestamp. The bounded historical window was 2026-12-18 15:45–21:30 local, spanning the approval and closeout commits at 16:10:56 and 21:12:17. System events from Microsoft-Windows-Hyper-V-VmSwitch included WSL port creation and connection at 16:09:22 (IDs 67, 232) and deletion at 21:13:04 (IDs 71, 69, 233, 234). These are network lifecycle information, with no verified link to the precise failed command. The historical error/warning search found Windows Terminal and Your Phone update failures, a taskmgr/ExplorerPatcher crash, and a DistributedCOM warning. None identifies WSL or storage failure.

For the new probe, System events at 09:37:06 on December 19 included Hyper-V-VmSwitch IDs 67, 232 and 102, reporting creation, connection and driver negotiation on the WSL firewall switch. No System or Application warning/error was returned in the 09:35–09:39 window. This shows networking activity, not successful Linux initialization. Event queries were capped at 3,000 per channel and 5,000 for the separate severity-filtered searches. The dedicated channel access failures leave a material gap.

Original selected event XML and command records remain local under `%LOCALAPPDATA%\guideXOS-diagnostics\IA64-RECOVERY4-20261219` in `event-xml` and `probe-event-xml`. JSON records include command, start, duration, timeout, exit code, stdout and stderr. The collector scripts are in the same directory. No diagnostic archive was published. Existing WslLogs directories were not found in the user profile or temporary directory; the checked WSL install-log paths were absent.

## Single health probe

Exactly **one** additional health probe ran at 2026-12-19 09:37:04 UTC−08:00.

```powershell
wsl.exe --distribution Ubuntu-24.04 --user root --exec /bin/true
```

The host waited 20 seconds, killed only the timed-out client and bounded the final output collection. Elapsed time was 20.172 seconds, stdout and stderr were empty, and the killed client returned 1. No further WSL command was run. The timeout does not prove that service-side work stopped. No distro termination, service restart or other recovery was attempted.

## Attribution and next step

| Hypothesis | Assessment |
|---|---|
| A · Client | Management requests work; the execution request can still stall in the client or its IPC. |
| B · Service | WSLService is running; completion of the execution request remains unverified. |
| C · VM | Networking progressed, but VM boot and guest communication remain unverified. |
| D · Linux initialization | Possible. No Linux initialization output was observed. |
| E · Shell/session | A login profile alone cannot explain the direct `/bin/true` timeout. Other session setup remains possible. |
| F · Storage/resources | No measured sustained host pressure or relevant accessible storage errors. Guest I/O and earlier pressure remain unknown. |

First request authorized read-only access to the dedicated Hyper-V Admin/Operational logs for the recorded windows. If those logs cannot localize the stall, seek owner approval for one separately bounded WSL ETW reproduction. Microsoft documents the `WSL` WPR profile and VM lifetime and message events. Assess existing WPR sessions first. If clear, use `wpr -start wsl.wprp!WSL -filemode`, one bounded reproduction, then `wpr -stop <local-path>\logs.etl` in a guaranteed cleanup path. Cap capture duration, monitor disk space, and stop only the session started for this capture. File-mode tracing adds I/O and can contain sensitive paths and messages. Coordinate elevation and any existing trace with its owner. This phase did not start a trace.

Microsoft's collection script requires administrator rights, invokes WSL even in its default collection path, and may cancel an existing WPR session when starting fails. Its networking mode performs additional WSL operations, and `-RestartWslReproMode` and `-Dump` add disruptive or sensitive collection. It was reviewed and not run. No recovery operation is justified yet. Any disruptive action needs fresh owner approval and workload and preservation review.

References consulted

- [Microsoft WSL troubleshooting guide](https://learn.microsoft.com/windows/wsl/troubleshooting-guide)
- [Microsoft WSL debugging guide](https://github.com/microsoft/WSL/blob/master/doc/docs/debugging.md)
- [Microsoft log collection script](https://github.com/microsoft/WSL/blob/master/diagnostics/collect-wsl-logs.ps1)

No IA-64 build, ELF, simulator or kernel execution occurred. Target tools remain unverified. No Windows features, registry settings or WSL configuration were changed.
