# IA64-RECOVERY5 elevated WSL event diagnostics

**Outcome C — `IA64_RECOVERY5_ETW_AUTHORIZATION_REQUIRED`.** Elevated records show successful VM startup and attachment of the registered Ubuntu disk. They do not establish why the requested Linux executable failed to return. No corrective action is justified yet.

## Repository and scope

Branch `IA64_SUPPORT`, starting HEAD `01cc26fdc9e78d8f112edb8d78a6f8e435eefa06`. The local tracking reference `origin/IA64_SUPPORT` matched, with 0 ahead and 0 behind. No fetch was performed. The tracked tree was initially clean. The pre-existing untracked recovery report and all other untracked and ignored files were preserved. Final HEAD is the local commit adding this report and the support update. Resolve it with `git rev-parse HEAD`.

The original PowerShell token was not elevated. Read access to the dedicated Hyper-V channels had previously been denied. Two normal Windows UAC launches ran read-only inspection and selected event export with an administrator token. No ACL, policy, feature or service settings were changed.

## Timing and evidence limits

All times below use local Pacific standard time, UTC−08:00. Event timestamps retain their original precision in the local XML and JSON.

| Action | Recorded time and outcome |
|---|---|
| RECOVERY3 targeted termination | `wsl --terminate Ubuntu-24.04` exited 0 after 0.44 s. A subsequent listing showed Stopped. Exact start time was not retained in the available report. |
| RECOVERY3 startup and health check | One bounded Bash startup without profiles attempted identity, filesystem and disk checks. It timed out after 30.03 s with empty stdout and stderr. Only the timed-out client was stopped. Subsequent listing showed Running. The full argument string and exact start time are not available in the report. |
| RECOVERY4 direct root probe | `wsl.exe --distribution Ubuntu-24.04 --user root --exec /bin/true` started 2026-12-19 09:37:04.321669, timed out after 20.172 s, exit 1 after client termination, empty stdout and stderr. The local RECOVERY4 command record supplies this timestamp. |

The RECOVERY3 approval and closeout commits are timestamped December 18 16:10:56 and 21:12:17. They bound the documented phase, and do not establish the precise termination or command times. The historical query window was December 18 15:45–21:30. The RECOVERY4 window was December 19 09:35–09:39. No new WSL command was run in RECOVERY5.

## Channels and collection

Elevated discovery found enabled Admin and Operational channels for Hyper-V Compute, Hypervisor and Worker. All six were readable. In both windows Compute Admin and Hypervisor Admin had no matching events, as did Worker Operational. Compute Operational, Hypervisor Operational and Worker Admin returned records. No WSL or Lxss named channel, Host Compute named channel, or VMMS channel was returned by channel-name discovery. Hyper-V analytic channels were present, including Compute, Hypervisor, Worker and Worker VDev. Analytic channels were not enabled or queried. Sampled analytic metadata reported disabled channels. No Security log was queried.

The dedicated queries used a cap of 300 records per channel per window. None reached the cap. The initial bounded collection included unrelated VM records in the local evidence; they are excluded from attribution below. System and Application severity queries used a cap of 5,000 per window and found no matching WSL, Hyper-V or storage errors in the selected records. No such severity records were returned in the second window. These results cannot exclude unlogged failures.

Local evidence is under `%LOCALAPPDATA%\guideXOS-diagnostics\IA64-RECOVERY5-20261220`. It includes channel metadata, query status, event JSON and XML, and selected raw Compute Operational and Worker Admin EVTX exports. The prior RECOVERY4 capture remains under its original directory. Detailed records remain local.

## Correlation

| Time | Evidence and interpretation |
|---|---|
| Dec 18 16:09:19 | Compute Operational 2014, 2000 and 2001 refer to VM `007AB6C2-1D94-481A-BAFB-D3261513E283`. Worker Admin 18500 at 16:09:19.8263794 reports successful start. |
| Dec 18 16:09:25.5365139 | Compute Operational 2007 reports successful addition of the registered `{e5c586a6-69f8-4aec-b3f3-5eccf6d00270}\ext4.vhdx`, result `0x00000000`. This links the VM to the Ubuntu disk. The event precedes the approval commit, so its relationship to the reported termination and subsequent startup remains unverified. |
| Dec 18 21:13:05.3279817 | Worker Admin 18508 reports guest shutdown of that VM. This follows the closeout commit. The cause of shutdown and relation to the approved termination are unverified. |
| RECOVERY3 failed check | The report establishes Running and a 30.03 s client timeout. No matching process result or exact command-start timestamp was retained. Association of the earlier VM events with this particular attempt remains unverified. |
| Dec 19 09:37:04.3954789 | Compute Operational 2014 records creation of VM `D382AA44-27E8-4686-9B48-308BDE4ADC6E` immediately after the direct-root command began. Worker Admin 18500 at 09:37:04.7216968 reports successful VM start. |
| Dec 19 09:37:06–08 | System Hyper-V-VmSwitch 67, 232 and 102 show WSL firewall switch activity. Compute Operational 2007 at 09:37:08.1170624 reports successful attachment of the same registered disk, result `0x00000000`. |
| Dec 19 09:37:24.493669 | Approximate end of the 20.172 s wait. The client was stopped. Service-side cancellation is unverified. |
| Dec 19 09:38:40.1484793 | Worker Admin 18508 reports guest shutdown for the correlated VM. This later event does not establish why the command timed out. |

Compute 2000 and 2001 report `0xC0370103` on create/start. [Microsoft’s HCS implementation](https://github.com/microsoft/hcsshim/blob/main/internal/vmcompute/vmcompute.go) identifies this as operation pending. Subsequent successful worker startup and attachment show why the pending value alone is not a failure diagnosis. Compute 2008 and 2009 contain successful notification queries and queued notifications. The correlated records do not identify a failed process request. The separate `cowork-vm-b5125825` create/start events are unrelated and excluded.

The December 19 Compute Operational record IDs are 23099, 23100, 23105 and 23140 for creation, create request, start request and disk attachment respectively. Worker Admin records 11980 and 11999 report start and shutdown. The event emitter PIDs are 8428 for Compute and 4248 for these Worker records. These are Windows event emitters, not Linux process IDs.

## Attribution

| Transition | Assessment |
|---|---|
| VM creation and start | Verified for the RECOVERY4 VM through Worker 18500 and the disk association. |
| Linux kernel startup | Guest device activity is consistent with guest progress. Kernel entry and boot completion remain unverified. |
| Guest initialization messages | Unverified. No WSL guest log stream was available in these channels. |
| Userspace initialization | Unverified. Running status and VM startup do not establish it. |
| Requested Linux process launch | Unverified. No correlated process-launch evidence was found. |
| Command result | No result returned before the client timeout. |
| Host/guest communication | A stall remains possible. The records do not prove where it occurred. |

No specific virtualization, storage, memory or I/O failure is established. The successful disk attachment does not verify guest filesystem health. There is no evidence of filesystem corruption. A WSL process-launch stall, Linux initialization stall, or host/guest response stall remains possible. A login profile alone cannot explain the direct `/bin/true` timeout.

## Proposed trace for separate owner approval

The installed `C:\Windows\System32\wpr.exe` is version 10.0.26100.10068. Its help supports named instances and file mode. Read-only `wpr -status` reported no recording during inspection. Recheck before any capture. Use the general `WSL` profile from [Microsoft's wsl.wprp at commit 99a6660](https://github.com/microsoft/WSL/blob/99a666031543363a9147557cf961933567b3cf65/diagnostics/wsl.wprp). Review and stage that exact profile locally only after approval. The [debugging guide](https://github.com/microsoft/WSL/blob/master/doc/docs/debugging.md) identifies `Microsoft.Windows.Lxss.Manager`, including `CreateVmBegin`, `CreateVmEnd`, `GuestLog` and `Error`. The profile supplies the accompanying providers. Do not substitute a storage or networking profile without new evidence.

The pinned profile is `WSL.Verbose.File`. Its providers include `wslapi`, `wslclient`, `wslc`, `wsl_devicehost`, `lxcore_service`, `lxcore_kernel`, `lxcore_user`, `vmcompute`, `vmcompute_dll` and `vmwp`. The profile also includes storage and other system providers. The older `Microsoft.Windows.Lxss.Manager` name is described in the guide and is not explicitly named in this profile. Before approval, verify provider coverage for the installed WSL version and stop if the profile cannot capture the required request and guest events.

The proposed evidence directory is `%LOCALAPPDATA%\guideXOS-diagnostics\IA64-RECOVERY6-WSL-TRACE`. Use a fresh directory and a unique instance name `GuideXOSRecovery6`. Obtain an elevated PowerShell token through normal UAC. Confirm no conflicting recording or owner workload concerns. The trace can begin without restarting WSL. A separate, single reproduction command requires explicit approval. Starting it may start or interact with the distribution.

Proposed commands, to be executed only under that approval and with the guards below

```powershell
$d = Join-Path $env:LOCALAPPDATA 'guideXOS-diagnostics\IA64-RECOVERY6-WSL-TRACE'
wpr.exe -status
wpr.exe -start "$d\wsl.wprp!WSL" -filemode -recordtempto "$d\temp" -instancename GuideXOSRecovery6
# One bounded client invocation, only after successful start
wsl.exe --distribution Ubuntu-24.04 --user root --exec /bin/true
wpr.exe -stop "$d\logs.etl" "WSL startup stall" -skipPdbGen -instancename GuideXOSRecovery6
```

Use an independent host watchdog. Allow at most 45 seconds of recording from successful start, with a 20-second timeout on the one client. Stop earlier on completion, 1 GiB of temporary trace data, or free space below 10 GiB. Require at least 10 GiB free before starting. File mode has no hard size cap in this command, and polling and merge overhead can exceed the threshold. Stop in a finally path only if this invocation successfully started the named session. Stop and merge may take longer than the recording. On client timeout stop only the client created by the watchdog. Guest work may continue.

If stop fails or times out, inspect the named session with `wpr -status -instancename GuideXOSRecovery6`. If it is still the session created by this run, use `wpr -cancel -instancename GuideXOSRecovery6` to release it, accepting loss of the trace. Recheck the named status and global status. If ownership cannot be established, leave it alone and report the session to its owner. Never cancel another recording. Bound cleanup attempts to 120 seconds and escalate any remaining owned session to the operator. No automatic retry of the Linux command.

The capture may contain paths, usernames, command lines and guest messages. Keep it local and review before sharing. ETW adds CPU and disk I/O and can affect other workloads. Coordinate with their owners before capture. The diagnostic question is whether the execution request reaches WSL service and the guest, whether guest initialization progresses, and where the response stops. Event logs cannot supply that request and message sequence.

Microsoft's [collection script](https://github.com/microsoft/WSL/blob/master/diagnostics/collect-wsl-logs.ps1) was reviewed and was not run. Its default flow invokes WSL, and optional restart, dump and networking paths add operations. Use the bounded plan only after separate approval. The [troubleshooting guide](https://learn.microsoft.com/windows/wsl/troubleshooting-guide) and [troubleshooting reference](https://learn.microsoft.com/windows/wsl/troubleshooting) were also consulted.

## Closeout

No WSL startup probe, termination, shutdown, service restart, reboot, repair, disk mount, configuration change, ETW capture, dump collection, IA-64 build, Ski execution or guest execution occurred in this phase. No push was performed. The next milestone is owner approval of the exact bounded trace and reproduction plan.
