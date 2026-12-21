# IA64-RECOVERY6 WSL process-launch diagnostics

**Outcome D — `IA64_RECOVERY6_AUTHORIZATION_REQUIRED`.** No ETW recording or Linux process launch was authorized or performed. The failure boundary remains unverified.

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
