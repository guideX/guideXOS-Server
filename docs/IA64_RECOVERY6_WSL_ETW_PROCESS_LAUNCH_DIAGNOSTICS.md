# IA64-RECOVERY6 WSL process-launch diagnostics

**Outcome B — `IA64_RECOVERY6_FAILURE_BOUNDARY_LOCALIZED`.** One approved capture shows guest boot and an initialization message sent to the Ubuntu instance. The trace does not establish why the requested process failed to return. The original authorization gate and preparation record are retained below.

## Approved capture and findings

The owner explicitly approved one temporary WSL ETW recording and one bounded Ubuntu root process-launch reproduction. The owner also supplied output from a separate manual invocation reporting `Failed to start the systemd user session for 'root'`. Its timestamp, exit status and relation to the traced attempt are unknown. It is useful context and does not establish the trace's root cause.

Starting HEAD for the approved run was `5a275a457aea5ec34e5b90815505d4c1826bfa23`. Branch `IA64_SUPPORT` was one commit ahead of its local tracking reference. The final HEAD is the documentation commit containing this update, obtainable with `git rev-parse HEAD`. The existing untracked restoration report was preserved.

The elevated supervisor rechecked WPR, free space and the profile hash. WPR reported no recording. Other system ETW sessions were present and were left alone. Windows 11 Pro build 26300, WPR 10.0.26100.10068, WSL 2.7.11.0 and kernel 6.18.33.2-2 were recorded. Ubuntu was Stopped in the preflight listing.

The [pinned Microsoft WSL profile](https://github.com/microsoft/WSL/blob/b4ce6c196da1caa01e4787cd57ec251a74c88a5c/diagnostics/wsl.wprp) was used with `WSL.Verbose.File`. Evidence is local at `D:\dev\IA64_RECOVERY6_EVIDENCE\20261220-163036-0054e3b9bc6343a58cac4e59fc6c40fc`. The profile SHA-256 is `92A3A76143B449BC3F1337FFA1E1111B524683D60C1405C9060CC35BE984840D`. The 6815744-byte ETL SHA-256 is `AE711C79622F216C75BFC8FA58578199B4FA829C29D4494D6E762883D9344FE3`. The local hash manifest covers the supervisor, exports and logs. Raw traces were not uploaded.

| Time, UTC−08:00 | Observation |
|---|---|
| 16:32:04.683 | WPR start requested. |
| 16:32:05.268 | WPR start returned success. |
| 16:32:05.297 | Single `wsl.exe --distribution Ubuntu-24.04 --user root --exec /bin/true` client started, PID 21492. |
| 16:32:20.311 | Probe timed out after 15.011 s. Only that client was killed, exit code −1. Captured stdout and stderr were empty. Service-side cancellation is unverified. |
| 16:32:20.383 | Stop requested, 15.697 s after the start request and about 15.116 s after successful start. |
| 16:32:28.983 | WPR reported successful save. Named and global status checks both reported no recording. The ETL was opened exclusively and hashed. |

The ETL summary reports 16 s, 3146 events processed and zero events lost. `tracerpt` initially warned about schema mismatches. A second local export with `-lr` returned the same relevant fields. TraceLogging events have event ID 0 in these exports; payload fields identify the messages. No activity ID links the later messages to the client PID.

| Time, UTC−08:00 | Provider and evidence |
|---|---|
| 16:32:05.357501 | Microsoft.Windows.Lxss.Manager, PID 6676, Ubuntu-24.04, instance `{ea1e83f0-97b5-416a-b6df-7ad9c047f031}`. |
| 16:32:07.988163 | Same provider relayed guest kernel text `Run /init as init process`, VM `{8fc83947-fc83-4171-af92-4f3a344cecd0}`. |
| 16:32:07.990697 | `mini_init` reported guest capabilities and kernel version. |
| 16:32:13.775732 | `LxInitCreateProcess` targeted `/init telagent`. The next result fields were −1648300580 at 16:32:14.337778 and 0 at 16:32:14.338749. This is auxiliary startup activity. |
| 16:32:14.818099 | `LxMiniInitMessageLaunchInit` sent for Ubuntu-24.04, ext4, device 3. |
| 16:32:17.748422 | Guest kernel text reported an ext4 read/write mount on sdd. This does not establish full filesystem health. |
| 16:32:19.310308 and 16:32:19.310453 | Two `LxMiniInitMessageCreateInstanceResult` records reported result 0 and failure step 0, with guest PIDs 177 and 169. The records lack distinct activity IDs. |
| 16:32:19.310819 | `WslCorePort` sent `LxInitMessageInitialize`. No initialization response or `/bin/true` process-creation message was identified before capture stop. |

The [WSL 2.7.11 implementation](https://github.com/microsoft/WSL/blob/2.7.11/src/windows/service/exe/WslCoreInstance.cpp) sends initialization configuration and waits for a reply before marking the instance initialized. It obtains a session leader before sending a requested process creation message. The observed sequence localizes investigation to instance initialization and subsequent request handling. The matching Ubuntu name and timing support the association, but the zero activity IDs prevent a definitive per-client match. Missing events alone cannot prove where a wait occurred.

The trace also contains `0x80070002` opening a configuration file and `0x8007023E` for a connectivity check with getaddrinfo error 11001. Neither record establishes a process-launch failure. No specific storage or virtualization failure was established. The user's systemd warning makes guest session initialization worth investigating, but the trace contains no matching systemd failure or journal evidence.

The narrowest next diagnostic is a separately approved, bounded read-only investigation of the Ubuntu systemd and WSL init journal around the attempt, if guest command execution becomes available. Focus on the root user session and initialization timings. If commands remain blocked, seek a targeted WSL guest initialization trace with appropriate instrumentation. No repair is justified yet.

No distribution termination, WSL shutdown, service restart, reboot, filesystem repair, IA-64 build or guest execution, or push was performed. The historical A→B→A milestone remains unchanged.

## Original preflight and authorization record

**Outcome D at the preflight gate — `IA64_RECOVERY6_AUTHORIZATION_REQUIRED`.** No ETW recording or Linux process launch had been authorized or performed at that point.

## Repository

Branch `IA64_SUPPORT`, starting HEAD `6e3d5b848c35c65a63e58563c56a230eca890086`. The local tracking reference `origin/IA64_SUPPORT` matched, 0 ahead and 0 behind. No fetch was performed. The tracked tree was clean. The existing untracked `docs/IA64_REPOSITORY_RESTORATION_RECOVERY1.md` was preserved. The ignored-file status inspection returned no entries. The final HEAD is the local documentation commit containing this report and the support update. Resolve it with `git rev-parse HEAD`.

## Read-only preflight

The current token is not elevated. WPR at `C:\Windows\System32\wpr.exe` reports file version 10.0.26100.10068. Its help supports custom profiles, file mode, a temporary recording directory, named instances and stop with `-skipPdbGen`. Named commands must put `-instancename` last. Both `wpr -status` and `wpr -status profiles collectors -details` reported that WPR was not recording. `logman query -ets` returned no collector entries in this token. This does not establish visibility of every system ETW session. Recheck with the elevated token immediately before starting and stop if a conflicting recording exists. Never cancel another owner's session.

Windows 11 Pro reports version 10.0.26300, build 26300. WSL reports 2.7.11.0 and kernel 6.18.33.2-2. The read-only distribution listing showed Ubuntu-24.04 Stopped, WSL 2. No execution request was made. D: had 500823298048 bytes free during inspection. Other workloads are present, including browser and desktop applications. System-wide tracing adds CPU and disk I/O and can affect them. Coordinate with workload owners before recording. No WPA executable was resolved on PATH. Windows `tracerpt.exe` was available for local event export if WPA is unavailable.

## Profile and proposed capture

Microsoft's [WSL debugging guide](https://github.com/microsoft/WSL/blob/master/doc/docs/debugging.md) documents WPR start and stop. The reviewed [general WSL profile](https://github.com/microsoft/WSL/blob/b4ce6c196da1caa01e4787cd57ec251a74c88a5c/diagnostics/wsl.wprp) has SHA-256 `92A3A76143B449BC3F1337FFA1E1111B524683D60C1405C9060CC35BE984840D` (38046 bytes). Stage that exact raw file after approval at `D:\dev\IA64_RECOVERY6_EVIDENCE\<unique-timestamp>\wsl.wprp` and verify its hash. Do not overwrite existing evidence.

The `WSL.Verbose.File` profile includes wslapi, wslclient, wslc, wsl_devicehost, lxcore_service, lxcore_kernel, lxcore_user, vmcompute, vmcompute_dll and vmwp, alongside other system providers. The local provider inventory returned the named WSL, lxcore and virtualization providers. The guide also describes Microsoft.Windows.Lxss.Manager and guest logs, but that provider is not explicitly listed in this profile. Actual request and guest event coverage remains unverified. The general profile is appropriate for the process-launch boundary. Avoid specialized storage and networking profiles without evidence.

Proposed execution requires an elevated Windows PowerShell token through normal UAC. After owner approval, recheck elevation, WPR status, free space and workload conflicts. Use a fresh evidence directory and unique WPR instance name. Require at least 10 GiB free. Allow at most 45 seconds of recording, stop earlier on command completion, 1 GiB of temporary trace data or free space below 10 GiB. Expect variable disk use up to the 1 GiB guard under normal operation. File mode has no hard size limit in this command, and polling and merge overhead can exceed the guard. Allow additional space for the merged ETL.

The exact single reproduction is

~~~powershell
wsl.exe --distribution Ubuntu-24.04 --user root --exec /bin/true
~~~

The client timeout is 15 seconds. Launch only after successful trace startup. Use host-side supervision with a monotonic deadline and a finally path to stop the session promptly. The start command uses `wpr -start "<evidence>\wsl.wprp!WSL" -filemode -recordtempto "<evidence>\temp" -instancename <unique-name>`. Stop with `wpr -stop "<evidence>\logs.etl" "WSL process launch" -skipPdbGen -instancename <unique-name>`. Track the successful start and exact instance name. Stop and merge can take longer than the recording. Bound cleanup attempts to 120 seconds. On failure inspect the named and global WPR status. Cancel only a session positively identified as created by this run, accepting loss of its trace. If ownership is uncertain, leave it untouched and report its state. Verify the ETL is closed and saved, hash it, and check for remaining owned sessions.

## Prepared client launcher

The function below is for the approved host supervisor to call once, after confirming that its own recording is active. Supply the new evidence directory. It has not been invoked. It tracks the process object created by this invocation and stops only that client on timeout. A timed-out client may leave service-side work pending.

~~~powershell
function Invoke-BoundedUbuntuProbe {
    param([Parameter(Mandatory)][string]$EvidenceDirectory)
    $command = 'wsl.exe --distribution Ubuntu-24.04 --user root --exec /bin/true'
    $info = [Diagnostics.ProcessStartInfo]::new()
    $info.FileName = "$env:WINDIR\System32\wsl.exe"
    $info.Arguments = '--distribution Ubuntu-24.04 --user root --exec /bin/true'
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.CreateNoWindow = $true
    $client = [Diagnostics.Process]::new()
    $client.StartInfo = $info
    $record = [ordered]@{ command = $command; start = (Get-Date).ToString('o')
        pid = $null; timedOut = $false; exitCode = $null; error = $null }
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $started = $false
    try {
        $started = $client.Start()
        if (-not $started) { throw 'Client did not start' }
        $record.pid = $client.Id
        $stdout = $client.StandardOutput.ReadToEndAsync()
        $stderr = $client.StandardError.ReadToEndAsync()
        if (-not $client.WaitForExit(15000)) {
            $record.timedOut = $true
            $client.Kill()
            if (-not $client.WaitForExit(2000)) { throw 'Client did not exit after kill' }
        }
        $record.exitCode = $client.ExitCode
        if ($stdout.Wait(1000)) {
            [IO.File]::WriteAllText((Join-Path $EvidenceDirectory 'stdout.txt'), $stdout.Result)
        } else { $record.error = 'stdout collection incomplete' }
        if ($stderr.Wait(1000)) {
            [IO.File]::WriteAllText((Join-Path $EvidenceDirectory 'stderr.txt'), $stderr.Result)
        } else { $record.error = 'stderr collection incomplete' }
    } catch {
        $record.error = $_.Exception.Message
    } finally {
        if ($started -and -not $client.HasExited) {
            try { $client.Kill(); $null = $client.WaitForExit(2000) }
            catch { $record.error = $_.Exception.Message }
        }
        $watch.Stop()
        $record.elapsedSeconds = $watch.Elapsed.TotalSeconds
        $record.end = (Get-Date).ToString('o')
        $client.Dispose()
        $record | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $EvidenceDirectory 'probe.json')
    }
}
~~~

## Attribution and next action

RECOVERY5 confirmed VM start and disk attachment, with no verified Linux execution acknowledgment. Host-to-guest communication, guest initialization, process creation and result delivery remain unresolved. Virtualization and storage failures require specific error evidence. No new ETW events, error codes, capture duration or trace hash exist for this phase.

After an approved capture, correlate request, service acceptance, guest communication, process creation and result delivery using timestamps and activity IDs. Record exact provider, event, time and error codes. Distinguish an explicit failure from an absent event. Keep raw traces local because they can contain paths, usernames and guest messages.

Request explicit owner approval for **one temporary WSL ETW recording and one bounded Ubuntu root process-launch reproduction**. If approval is unavailable, retain Outcome D. No distribution termination, WSL shutdown, service restart, reboot, repair, disk mount, IA-64 build or guest execution, or push occurred. The historical A→B→A milestone remains unchanged.
