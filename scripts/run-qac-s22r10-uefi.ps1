[CmdletBinding()]
param(
    [string]$EspPath,
    [Parameter(Mandatory)][string]$IsoPath,
    [Parameter(Mandatory)][string]$OvmfPath,
    [switch]$PublicPreviewIsoOnly,
    [switch]$PersistentDataVolume,
    [string]$DataImagePath,
    [string]$DataVolumeRoot,
    [string]$ExpectedDataImageSha256,
    [switch]$Recovery8Qualification,
    [switch]$Recovery8PageFaultPilot,
    [ValidateRange(5,120)][int]$Recovery8ObservationSeconds = 30,
    [string]$RunId = 's22r10-pacman-boot2',
    [string]$OutputRoot,
    [string]$QacCliPath,
    [string]$QemuPath = 'C:\Program Files\qemu\qemu-system-x86_64.exe',
    [string]$ExpectedEspSha256 = '5ffa5777faf76e10633bae441e61e81989d45ffb660aff42feff49674060efe7',
    [string]$ExpectedIsoSha256 = 'e98bf087efc071ddf82db4dce9d79335aacbf38310de43b032744165792d712b',
    [string]$ExpectedOvmfSha256 = '2df617a6fd1bae41ec7c0e3bceca96c928a5a88d8dc198468d34733393ab2792',
    [ValidateRange(1,86400)][int]$AdmissionTimeoutSeconds = 1800,
    [ValidateRange(0,86400)][int]$GuestRuntimeTimeoutSeconds = 0,
    [ValidateRange(5,120)][int]$QmpStartupTimeoutSeconds = 15,
    [ValidateRange(1,30)][int]$QmpConnectTimeoutSeconds = 5,
    [ValidateRange(1,120)][int]$ShutdownTimeoutSeconds = 30,
    [ValidateRange(1,10)][int]$MaxQmpPortAttempts = 5,
    [ValidateRange(49152,65535)][Nullable[int]]$Com2TcpPort = $null,
    [string]$CancelFilePath
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$isolationModule = Join-Path $PSScriptRoot 'qac-uefi-artifacts.psm1'
$launchModule = Join-Path $PSScriptRoot 'qac-s22r10-uefi.psm1'
Import-Module $isolationModule -Force -ErrorAction Stop
Import-Module $launchModule -Force -ErrorAction Stop

function Write-AtomicJson {
    param([Parameter(Mandatory)][string]$Path, [Parameter(Mandatory)]$Value)
    $temporary = "$Path.$PID.tmp"
    $json = ConvertTo-Json -InputObject $Value -Depth 24
    [IO.File]::WriteAllText($temporary, $json + "`n", (New-Object Text.UTF8Encoding($false)))
    [IO.File]::Move($temporary, $Path, $true)
}

function Write-ExecutionRecord {
    Write-AtomicJson -Path $script:ExecutionPath -Value $script:Execution
}

function Add-ExecutionEvent {
    param([Parameter(Mandatory)][string]$Type, [hashtable]$Data = @{})
    $entry = [ordered]@{ timestampUtc=[DateTimeOffset]::UtcNow.ToString('O'); type=$Type; data=$Data }
    $script:Execution.events.Add($entry)
    [IO.File]::AppendAllText($script:EventLogPath, (ConvertTo-Json -InputObject $entry -Compress -Depth 16) + "`n", (New-Object Text.UTF8Encoding($false)))
    Write-ExecutionRecord
}

function Set-ExecutionState {
    param([Parameter(Mandatory)][string]$State, [hashtable]$Data = @{})
    $script:Execution.state = $State
    Add-ExecutionEvent -Type 'state' -Data (@{state=$State} + $Data)
}

function Set-ManifestExecution {
    param(
        [Parameter(Mandatory)][ValidateSet('not-started','active','released','unknown')][string]$Status,
        [string]$ReservationId,
        [int]$ChildProcessId = 0,
        [bool]$ChildExitVerified = $false
    )
    $manifest = Get-Content -LiteralPath $script:ManifestPath -Raw -ErrorAction Stop | ConvertFrom-Json -ErrorAction Stop
    $manifest.qacExecution.status = $Status
    $manifest.qacExecution.reservationId = if ($ReservationId) { $ReservationId } else { $null }
    $manifest.qacExecution.childProcessId = if ($ChildProcessId -gt 0) { $ChildProcessId } else { $null }
    $manifest.qacExecution.childExitVerified = $ChildExitVerified
    Write-AtomicJson -Path $script:ManifestPath -Value $manifest
}

function Resolve-QacCli {
    param([string]$ExplicitPath)
    if (-not [string]::IsNullOrWhiteSpace($ExplicitPath)) { $candidate = $ExplicitPath }
    elseif (-not [string]::IsNullOrWhiteSpace($env:GUIDEXOS_QAC_CLI)) { $candidate = $env:GUIDEXOS_QAC_CLI }
    else {
        $command = Get-Command qac.exe -ErrorAction SilentlyContinue
        if ($command) { $candidate = $command.Source }
        else {
            $candidate = Join-Path (Split-Path -Parent $repoRoot) 'guideXOS_QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe'
        }
    }
    $resolved = (Resolve-Path -LiteralPath $candidate -ErrorAction Stop).Path
    if ([IO.Path]::GetFileName($resolved) -notmatch '^GuideXOS\.QAC\.Cli\.exe$|^qac\.exe$') { throw "QAC CLI must be a qac.exe or GuideXOS.QAC.Cli.exe apphost: $resolved" }
    return $resolved
}

function Invoke-QacCliText {
    param([Parameter(Mandatory)][string[]]$Arguments, [int]$TimeoutSeconds = 15)
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $script:QacCli
    $start.WorkingDirectory = $repoRoot
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    foreach ($argument in $Arguments) { $start.ArgumentList.Add([string]$argument) }
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    if (-not $process.Start()) { throw "Could not start QAC CLI: $($Arguments -join ' ')" }
    $stdoutTask = $process.StandardOutput.ReadToEndAsync()
    $stderrTask = $process.StandardError.ReadToEndAsync()
    if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
        $process.Kill()
        $process.WaitForExit()
        throw "QAC CLI command timed out: $($Arguments -join ' ')"
    }
    return [PSCustomObject]@{
        ExitCode = $process.ExitCode
        Stdout = $stdoutTask.GetAwaiter().GetResult()
        Stderr = $stderrTask.GetAwaiter().GetResult()
        ProcessId = $process.Id
    }
}

function Get-QacInspectRecord {
    param([Parameter(Mandatory)][string]$ReservationId)
    $result = Invoke-QacCliText -Arguments @('inspect',$ReservationId) -TimeoutSeconds 15
    $path = Join-Path $script:OutputPath ("qac-inspect-{0}.json" -f $ReservationId)
    [IO.File]::WriteAllText($path, $result.Stdout + $result.Stderr, (New-Object Text.UTF8Encoding($false)))
    if ($result.ExitCode -ne 0) { throw "QAC inspect failed for reservation $ReservationId (exit $($result.ExitCode))." }
    try { return ($result.Stdout | ConvertFrom-Json -ErrorAction Stop) } catch { throw "QAC inspect returned malformed reservation data for $ReservationId." }
}

function Read-SerialAvailable {
    $serialPath = $script:SerialPath
    if (-not (Test-Path -LiteralPath $serialPath -PathType Leaf)) { return }
    $stream = $null
    try {
        $stream = [IO.FileStream]::new($serialPath,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
        if ($stream.Length -lt $script:SerialOffset) { $script:SerialOffset = 0; $script:SerialPending = '' }
        [void]$stream.Seek($script:SerialOffset,[IO.SeekOrigin]::Begin)
        $buffer = New-Object byte[] 8192
        while (($count = $stream.Read($buffer,0,$buffer.Length)) -gt 0) {
            $script:SerialOffset += $count
            $script:SerialPending += [Text.Encoding]::UTF8.GetString($buffer,0,$count)
            while ($script:SerialPending.Contains("`n")) {
                $newline = $script:SerialPending.IndexOf("`n")
                $line = $script:SerialPending.Substring(0,$newline).TrimEnd("`r")
                $script:SerialPending = $script:SerialPending.Substring($newline + 1)
                if ($line.Length -eq 0) { continue }
                $observed = [DateTimeOffset]::UtcNow
                $script:SerialLines.Add($line)
                if ($script:Recovery8PageFaultPilot -and $line -match '^\[RECOVERY8-PF-ARMED\] guard=(0x[0-9A-Fa-f]{16})') {
                    $script:Execution.recovery8Qualification.guardBase = $Matches[1].ToUpperInvariant()
                    $script:Recovery8FaultDeadlineUtc = $observed.AddSeconds($script:Recovery8ObservationSeconds)
                    Add-ExecutionEvent -Type 'recovery8-page-fault-trigger-armed' -Data @{guardBase=$script:Execution.recovery8Qualification.guardBase;observationDeadlineUtc=$script:Recovery8FaultDeadlineUtc.ToString('O');observationSeconds=$script:Recovery8ObservationSeconds}
                }
                if (-not $script:Execution.timings.firstGuestProgressAtUtc) {
                    $script:Execution.timings.firstGuestProgressAtUtc = $observed.ToString('O')
                    Add-ExecutionEvent -Type 'first-guest-progress' -Data @{observedAtUtc=$observed.ToString('O'); sample=$line.Substring(0,[Math]::Min(240,$line.Length))}
                }
                if ($script:RuntimeDeadlineUtc -and $observed -gt $script:RuntimeDeadlineUtc -and $line -match '(?i)(PASS|result=PASS)') {
                    Add-ExecutionEvent -Type 'late-guest-marker-rejected' -Data @{observedAtUtc=$observed.ToString('O');deadlineUtc=$script:RuntimeDeadlineUtc.ToString('O');line=$line}
                    continue
                }
                if ($line -match '(?i)discovery result=NO_APPS_DIRECTORY') {
                    Add-ExecutionEvent -Type 'guest-product-failure-marker' -Data @{observedAtUtc=$observed.ToString('O');line=$line}
                }
                if ($line -match '(?i)\[(?:NAVIGATOR|SETTINGS|PACMAN)[^\]]*\].*(?:PASS|FAIL|result=)') {
                    Add-ExecutionEvent -Type 'guest-acceptance-marker' -Data @{observedAtUtc=$observed.ToString('O');line=$line}
                }
            }
        }
    } catch [IO.IOException] {
        Add-ExecutionEvent -Type 'serial-reader-error' -Data @{message=$_.Exception.Message}
    } finally { if ($null -ne $stream) { $stream.Dispose() } }
}

function Get-Recovery8ControlGuestResult {
    param([Parameter(Mandatory)][string[]]$ObservedSerialLines)
    $required = @(
        '[KERNEL] Boot method: UEFI BootInfo',
        '[KERNEL] Boot wallpaper pack found in ramdisk.img',
        '[KERNEL] Framebuffer ready',
        '[KERNEL] Desktop drawn',
        '[KERNEL] IDT + PIC initialized, interrupts enabled',
        '[KERNEL] PIT timer initialized, IRQ0 registered',
        '[KERNEL] VFS layer initialized'
    )
    $missing = @($required | Where-Object { $ObservedSerialLines -notcontains $_ })
    $rootMounted = @($ObservedSerialLines | Where-Object {
        $_ -match '^\[KERNEL\] (Successfully mounted persistent storage from |Persistent storage already mounted at /)'
    }).Count -gt 0
    if (-not $rootMounted) { $missing += '[KERNEL] root mount success marker' }

    $unexpectedFaults = @($ObservedSerialLines | Where-Object {
        $_ -match '^\[(KERNEL-EXCEPTION|USER-FAULT|NATIVE-ELF-FAULT|REXX-STACK-GUARD|DOUBLE-FAULT)\]'
    })
    $rexxExecution = @($ObservedSerialLines | Where-Object {
        $_ -match '(?i)\b(REXX program started|REXX interpreter entered|REXX bytecode executing)\b'
    })
    $keyEvents = @($script:Execution.events | Where-Object { $_.type -in @('guest-key','guest-qcode-key-down') }).Count
    $pointerEvents = @($script:Execution.events | Where-Object { $_.type -in @('guest-pointer-button-down','guest-pointer-move') }).Count
    $screenshots = @($script:Execution.events | Where-Object { $_.type -eq 'screenshot' }).Count
    $heartbeatTicks = [System.Collections.Generic.List[UInt64]]::new()
    foreach ($line in $ObservedSerialLines) {
        $heartbeat = [regex]::Match($line,'(?i)^\[KERNEL-HEARTBEAT\]\s+ticks=([0-9a-f]{1,16})\s+source=PIT_IRQ0\s*$')
        if ($heartbeat.Success) { $heartbeatTicks.Add([Convert]::ToUInt64($heartbeat.Groups[1].Value,16)) }
    }
    $pitProgressed = $false
    for ($index=1; $index -lt $heartbeatTicks.Count; $index++) {
        if ($heartbeatTicks[$index] -gt $heartbeatTicks[$index-1]) { $pitProgressed = $true; break }
    }
    if ($keyEvents -eq 0) { $missing += 'QMP keyboard input event' }
    if ($pointerEvents -eq 0) { $missing += 'QMP pointer input event' }
    if ($screenshots -eq 0) { $missing += 'QMP desktop screenshot' }
    if (-not $pitProgressed) { $missing += 'two increasing PIT IRQ0 heartbeat markers' }

    if ($missing.Count -gt 0 -or $unexpectedFaults.Count -gt 0 -or $rexxExecution.Count -gt 0) {
        $reason = 'RECOVERY8 control checks incomplete'
        if ($missing.Count -gt 0) { $reason += '; missing=' + ($missing -join ',') }
        if ($unexpectedFaults.Count -gt 0) { $reason += '; unexpectedFaults=' + ($unexpectedFaults -join '|') }
        if ($rexxExecution.Count -gt 0) { $reason += '; interpreterExecutionMarker=' + ($rexxExecution -join '|') }
        return [PSCustomObject]@{ Result='FAIL'; Reason=$reason }
    }
    return [PSCustomObject]@{ Result='PASS'; Reason='UEFI BootInfo, RAMDISK, root mount, framebuffer, desktop, increasing PIT IRQ0 heartbeats, keyboard/pointer input, screenshot, and no unexpected fault/interpreter markers verified.' }
}

function Add-QacOutputLine {
    param([Parameter(Mandatory)][string]$Stream, [AllowEmptyString()][string]$Line)
    if ($null -eq $Line) { return }
    $timestamp = [DateTimeOffset]::UtcNow.ToString('O')
    [IO.File]::AppendAllText($script:QacLogPath, "$timestamp [$Stream] $Line`n", (New-Object Text.UTF8Encoding($false)))
    if ($Line -match 'QAC reservation requested: id=([a-f0-9]+)') {
        $script:Execution.reservationId = $Matches[1]
        $script:Execution.timings.reservationRequestedAtUtc = $timestamp
        Set-ExecutionState -State 'AdmissionWaiting' -Data @{reservationId=$Matches[1]}
        return
    }
    if ($Line -match 'QAC queued for exclusive acceptance: id=([a-f0-9]+) position=([0-9]+)') {
        $script:Execution.queuePosition = [int]$Matches[2]
        Add-ExecutionEvent -Type 'queued' -Data @{reservationId=$Matches[1];queuePosition=[int]$Matches[2];observedAtUtc=$timestamp}
        return
    }
    if ($Line -match 'QAC exclusive reservation granted: id=([a-f0-9]+)') {
        $script:Execution.reservationId = $Matches[1]
        $script:Execution.timings.reservationGrantedAtUtc = $timestamp
        Set-ExecutionState -State 'AdmittedOrLaunching' -Data @{reservationId=$Matches[1]}
        return
    }
    if ($Line -match 'QAC QEMU launched: reservation=([a-f0-9]+) pid=([0-9]+).*launch_utc=([^ ]+)') {
        $script:Execution.reservationId = $Matches[1]
        $script:Execution.childProcessId = [int]$Matches[2]
        $script:Execution.childStartUtc = $Matches[3]
        $script:Execution.timings.qemuChildStartAtUtc = $Matches[3]
        if ($script:GuestRuntimeTimeoutSeconds -gt 0) { $script:RuntimeDeadlineUtc = ([DateTimeOffset]::Parse($Matches[3])).AddSeconds($script:GuestRuntimeTimeoutSeconds) }
        Set-ManifestExecution -Status 'active' -ReservationId $Matches[1] -ChildProcessId ([int]$Matches[2])
        Set-ExecutionState -State 'QemuRunning' -Data @{reservationId=$Matches[1];childProcessId=[int]$Matches[2];startUtc=$Matches[3]}
        return
    }
    if ($Line -match '^\{"reservationId":"([a-f0-9]+)".*"childProcessId":([0-9]+),.*"processStartTimeUtc":"([^"]+)"') {
        if (-not $script:Execution.childProcessId) {
            $script:Execution.reservationId = $Matches[1]
            $script:Execution.childProcessId = [int]$Matches[2]
            $script:Execution.childStartUtc = $Matches[3]
        }
        return
    }
    if ($Line -match 'QAC QEMU exited: reservation=([a-f0-9]+) pid=([0-9]+) exitCode=(-?[0-9]+) exit_utc=([^ ]+)') {
        $script:Execution.qemuExitCode = [int]$Matches[3]
        $script:Execution.timings.qemuChildExitAtUtc = $Matches[4]
        $script:Execution.childExitVerified = $true
        Add-ExecutionEvent -Type 'qemu-child-exit-reported' -Data @{reservationId=$Matches[1];childProcessId=[int]$Matches[2];exitCode=[int]$Matches[3];exitUtc=$Matches[4]}
        return
    }
    if ($Line -match 'QAC reservation released: id=([a-f0-9]+) pid=([0-9]+)') {
        $script:Execution.qacCliReleaseReportedReservationId = $Matches[1]
        $script:Execution.qacCliReleaseReportedChildProcessId = [int]$Matches[2]
        $script:Execution.qacCliReleaseLineObservedAtUtc = $timestamp
        Add-ExecutionEvent -Type 'qac-release-line-observed' -Data @{reservationId=$Matches[1];childProcessId=[int]$Matches[2];observedAtUtc=$timestamp}
        return
    }
    if ($Line -match 'Recovery Required|release is not verified|remains conservatively blocked') {
        $script:Execution.recoveryRequired = $true
        Set-ManifestExecution -Status 'unknown' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId
        Set-ExecutionState -State 'RecoveryRequired' -Data @{message=$Line}
    }
}

function Confirm-QacReleaseReport {
    $reportedReservationId = [string]$script:Execution.qacCliReleaseReportedReservationId
    if ([string]::IsNullOrWhiteSpace($reportedReservationId)) { return $false }

    $reportedChildProcessId = [int]$script:Execution.qacCliReleaseReportedChildProcessId
    $matchesExecution = $script:Execution.reservationId -and $script:Execution.childProcessId -gt 0 -and
        (Test-QacS22R10ReleaseIdentity -ReportedReservationId $reportedReservationId -ReportedChildProcessId $reportedChildProcessId -ExpectedReservationId ([string]$script:Execution.reservationId) -ExpectedChildProcessId ([int]$script:Execution.childProcessId))
    $script:Execution.qacCliReleaseReported = [bool]$matchesExecution
    if ($matchesExecution) {
        $observedAtUtc = [string]$script:Execution.qacCliReleaseLineObservedAtUtc
        $script:Execution.timings.qacReleaseReportedAtUtc = $observedAtUtc
        Add-ExecutionEvent -Type 'qac-release-reported' -Data @{reservationId=$reportedReservationId;childProcessId=$reportedChildProcessId;observedAtUtc=$observedAtUtc}
    } else {
        Add-ExecutionEvent -Type 'qac-release-identity-mismatch' -Data @{reportedReservationId=$reportedReservationId;reportedChildProcessId=$reportedChildProcessId;expectedReservationId=$script:Execution.reservationId;expectedChildProcessId=$script:Execution.childProcessId;observedAtUtc=$script:Execution.qacCliReleaseLineObservedAtUtc}
    }
    return [bool]$matchesExecution
}

function Drain-QacOutput {
    param([Parameter(Mandatory)][Diagnostics.Process]$Process, [Parameter(Mandatory)][ref]$StdoutTask, [Parameter(Mandatory)][ref]$StderrTask)
    foreach ($streamName in @('stdout','stderr')) {
        $taskRef = if ($streamName -eq 'stdout') { $StdoutTask } else { $StderrTask }
        while ($null -ne $taskRef.Value -and $taskRef.Value.IsCompleted) {
            $line = $taskRef.Value.GetAwaiter().GetResult()
            if ($null -eq $line) { $taskRef.Value = $null; break }
            Add-QacOutputLine -Stream $streamName -Line $line
            if ($streamName -eq 'stdout') { $taskRef.Value = $Process.StandardOutput.ReadLineAsync() }
            else { $taskRef.Value = $Process.StandardError.ReadLineAsync() }
        }
    }
}

function Get-QacProcessRecord {
    param([Parameter(Mandatory)][int]$ProcessId)
    return Get-CimInstance Win32_Process -Filter "ProcessId=$ProcessId" -ErrorAction SilentlyContinue
}

function Get-QacProcessIdentitySummary {
    param($ProcessRecord)
    if (-not $ProcessRecord) { return $null }
    $creationUtc = $null
    try {
        if ($ProcessRecord.CreationDate -is [DateTime]) { $creationUtc = $ProcessRecord.CreationDate.ToUniversalTime().ToString('O') }
        elseif ($ProcessRecord.CreationDate -is [DateTimeOffset]) { $creationUtc = $ProcessRecord.CreationDate.UtcDateTime.ToString('O') }
        else { $creationUtc = [Management.ManagementDateTimeConverter]::ToDateTime([string]$ProcessRecord.CreationDate).ToUniversalTime().ToString('O') }
    } catch { }
    return [ordered]@{processId=[int]$ProcessRecord.ProcessId;parentProcessId=[int]$ProcessRecord.ParentProcessId;executablePath=[string]$ProcessRecord.ExecutablePath;creationTimeUtc=$creationUtc}
}

function Add-QmpListenerProbe {
    param([Parameter(Mandatory)]$Observation,[Parameter(Mandatory)][string]$Stage,[Parameter(Mandatory)][int]$Port)
    $script:QmpProbeSequence++
    $expectedStartUtc = if ($script:Execution.childStartUtc) { [DateTimeOffset]::Parse([string]$script:Execution.childStartUtc).ToUniversalTime().ToString('O') } else { $null }
    $entry = [ordered]@{
        timestampUtc=[DateTimeOffset]::UtcNow.ToString('O')
        monotonicElapsedMilliseconds=if ($script:QmpStartupStopwatch) { [Math]::Round($script:QmpStartupStopwatch.Elapsed.TotalMilliseconds,3) } else { $null }
        probeSequence=$script:QmpProbeSequence
        stage=$Stage
        reservationId=$script:Execution.reservationId
        expectedChildProcessIdentity=[ordered]@{processId=$script:Execution.childProcessId;parentProcessId=$script:QacProcess.Id;executablePath=$script:Execution.qemuExecutable;creationTimeUtc=$expectedStartUtc}
        observedProcessIdentity=$Observation.ProcessIdentity
        processAlive=[bool]$Observation.ProcessAlive
        configuredEndpoint=[ordered]@{protocol='tcp';address='127.0.0.1';addressFamily='InterNetwork';port=$Port;argument="tcp:127.0.0.1:$Port,server=on,wait=off"}
        observedMatchingEndpointCount=[int]$Observation.ObservedEndpointCount
        listenerCandidateCount=[int]$Observation.ListenerCount
        observedEndpoints=@($Observation.ObservedEndpoints)
        endpointPresent=[bool]$Observation.EndpointPresent
        endpointReady=[bool]$Observation.EndpointReady
        connectionEligible=[bool]$Observation.ConnectionEligible
        listenerStateReported=[bool]$Observation.ListenerStateReported
        readinessState=[string]$Observation.State
        discoveryState=[string]$Observation.DiscoveryState
        scopedListenerCount=[int]$Observation.ScopedListenerCount
        ownershipValidation=[ordered]@{processIdentityVerified=[bool]$Observation.ProcessIdentityVerified;listenerOwnerMatches=[bool]$Observation.OwnerMatches;configuredAddressMatches=[bool]$Observation.AddressMatches;uniqueEndpoint=([int]$Observation.ListenerCount -eq 1);authorized=[bool]$Observation.Owned}
        discoveryQueryStatus=[string]$Observation.DiscoveryQueryStatus
        queryError=[string]$Observation.QueryError
        processValidationFailure=[string]$Observation.Failure
        lastConnectionError=$script:Execution.qmp.lastConnectionError
    }
    [IO.File]::AppendAllText($script:QmpProbeLogPath,(ConvertTo-Json -InputObject $entry -Compress -Depth 12) + "`n",(New-Object Text.UTF8Encoding($false)))
    $script:Execution.qmp.lastListenerProbe = [ordered]@{probeSequence=$entry.probeSequence;stage=$entry.stage;monotonicElapsedMilliseconds=$entry.monotonicElapsedMilliseconds;readinessState=$entry.readinessState;observedMatchingEndpointCount=$entry.observedMatchingEndpointCount;listenerCandidateCount=$entry.listenerCandidateCount;endpointReady=$entry.endpointReady;connectionEligible=$entry.connectionEligible;discoveryState=$entry.discoveryState;lastConnectionError=$entry.lastConnectionError}
}

function Invoke-QacOwnedChildStartupCleanup {
    param([Parameter(Mandatory)][string]$Reason,[Parameter(Mandatory)][string]$Stage)
    if ($script:QacProcess.HasExited) { throw 'QAC owner process exited before an authorized child cleanup could be verified.' }
    $reservation = Get-QacInspectRecord -ReservationId ([string]$script:Execution.reservationId)
    $cleanup = Stop-QacS22R10OwnedChild -Reservation $reservation -ExpectedReservationId ([string]$script:Execution.reservationId) -ExpectedProject 'guideXOSServer' -ExpectedMode 'acceptance' -ExpectedParentProcessId $script:QacProcess.Id -ExpectedExecutable $script:Execution.qemuExecutable -ExpectedStartUtc ([DateTimeOffset]::Parse([string]$script:Execution.childStartUtc)) -ExpectedChildProcessId ([int]$script:Execution.childProcessId)
    Add-ExecutionEvent -Type 'qmp-startup-failure-owned-child-cleanup' -Data @{stage=$Stage;reason=$Reason;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;reservationState=$reservation.state;childExitVerified=[bool]$cleanup.ExitVerified;childAlreadyExited=[bool]$cleanup.AlreadyExited;cleanupMethod='exact-registered-QAC-child-process-handle'}
}

function Test-QacChildAndListener {
    param([Parameter(Mandatory)][int]$ProcessId,[Parameter(Mandatory)][int]$ParentId,[Parameter(Mandatory)][string]$QemuPath,[Parameter(Mandatory)][DateTimeOffset]$StartUtc,[Parameter(Mandatory)][int]$Port)
    $emptyObservation = Get-QacS22R10QmpListenerObservation -Connections ([object[]]@()) -Port $Port -ExpectedProcessId $ProcessId
    $processRecord = Get-QacProcessRecord -ProcessId $ProcessId
    if (-not $processRecord) {
        $emptyObservation.State = 'child-exited-before-qmp'
        $emptyObservation.ProcessAlive = $false
        $emptyObservation.ProcessIdentity = $null
        $emptyObservation.ProcessIdentityVerified = $false
        $emptyObservation.Failure = $null
        $emptyObservation.DiscoveryQueryStatus = 'not-run-child-exited'
        return $emptyObservation
    }
    $processSummary = Get-QacProcessIdentitySummary -ProcessRecord $processRecord
    if (-not (Test-QacS22R10DirectChildIdentity -ProcessRecord $processRecord -ExpectedPid $ProcessId -ExpectedParentPid $ParentId -ExpectedExecutable $QemuPath -ExpectedStartUtc $StartUtc)) {
        $emptyObservation.State = 'child-identity-mismatch'
        $emptyObservation.ProcessAlive = $true
        $emptyObservation.ProcessIdentity = $processSummary
        $emptyObservation.ProcessIdentityVerified = $false
        $emptyObservation.Failure = 'QAC child PID, parent, executable, or start identity does not match the admitted QEMU process.'
        $emptyObservation.DiscoveryQueryStatus = 'not-run-process-identity-mismatch'
        return $emptyObservation
    }
    $commandLine = [string]$processRecord.CommandLine
    $commandLineFailure = $null
    if ($PublicPreviewIsoOnly) {
        if ($commandLine.IndexOf([string]$script:Validated.Iso.privatePath,[StringComparison]::OrdinalIgnoreCase) -lt 0 -or $commandLine -notmatch '(?i)media=cdrom,readonly=on') {
            $commandLineFailure = 'Actual public-preview QEMU command line does not retain the verified read-only ISO.'
        } elseif ($commandLine -match '(?i)fat:rw:|virtio-9p|virtiofs|vhost-user|smb=|hostfwd=|(^|\s)-netdev(\s|$)|(^|\s)-nic(\s|$)|(^|\s)-virtfs(\s|$)|(^|\s)-fsdev(\s|$)') {
            $commandLineFailure = 'Actual public-preview QEMU command line exposes writable storage, networking, or a host filesystem integration.'
        } elseif ([regex]::Matches($commandLine,'(?i)(?:^|\s)-drive(?:\s|$)').Count -ne $(if ($script:PersistentDataVolume) { 3 } else { 2 })) {
            $commandLineFailure = 'Actual public-preview QEMU command line contains an unexpected drive.'
        } elseif ($script:PersistentDataVolume -and
            ($commandLine.IndexOf([string]$script:Validated.DataVolume.path,[StringComparison]::OrdinalIgnoreCase) -lt 0 -or
             $commandLine -notmatch '(?i)if=none,id=userdata[^\r\n]*format=raw,cache=writeback' -or
             $commandLine -notmatch '(?i)ide-hd,drive=userdata,serial=GXOS-DATA-V1' -or
             $commandLine -notmatch '(?i)ide-cd,drive=releasecdrom,bootindex=1' -or
             $commandLine -notmatch '(?i)-boot\s+order=d' -or
             [regex]::Matches($commandLine,'(?i)(?:^|\s)-device(?:\s|$)').Count -ne 2 -or
             $commandLine -match '(?i)ide-hd,drive=userdata[^\r\n]*bootindex=')) {
            $commandLineFailure = 'Actual S22R22 QEMU command line does not attach exactly the verified non-bootable persistent data image.'
        } elseif ($commandLine -notmatch '(?i)-net\s+none' -or $commandLine -notmatch '(?i)-monitor\s+none') {
            $commandLineFailure = 'Actual public-preview QEMU command line does not disable guest networking and the HMP monitor.'
        }
    } elseif ($commandLine.IndexOf("fat:rw:$($script:Validated.Esp.privatePath)",[StringComparison]::OrdinalIgnoreCase) -lt 0) { $commandLineFailure = 'Actual QEMU command line does not reference the run-private ESP with fat:rw.' }
    elseif ($commandLine.IndexOf([string]$script:Validated.Esp.sourcePath,[StringComparison]::OrdinalIgnoreCase) -ge 0) { $commandLineFailure = 'Actual QEMU command line references the canonical ESP.' }
    elseif ($commandLine.IndexOf([string]$script:Validated.Iso.privatePath,[StringComparison]::OrdinalIgnoreCase) -lt 0 -or $commandLine -notmatch '(?i)media=cdrom,readonly=on') { $commandLineFailure = 'Actual QEMU command line does not retain the verified read-only ISO.' }
    if ($commandLine.IndexOf([string]$script:Validated.Ovmf.privatePath,[StringComparison]::OrdinalIgnoreCase) -lt 0 -or $commandLine -notmatch '(?i)readonly=on,file=') { $commandLineFailure = 'Actual QEMU command line does not retain the verified read-only OVMF image.' }
    if (-not (Get-Command -Name Get-NetTCPConnection -CommandType Function,Cmdlet -ErrorAction SilentlyContinue)) {
        $emptyObservation.State = 'listener-query-unavailable'
        $emptyObservation.ProcessAlive = $true
        $emptyObservation.ProcessIdentity = $processSummary
        $emptyObservation.ProcessIdentityVerified = $true
        $emptyObservation.Failure = $commandLineFailure
        $emptyObservation.DiscoveryQueryStatus = 'Get-NetTCPConnection-unavailable'
        return $emptyObservation
    }
    $scopedListeners = @()
    $scopedQueryErrors = @()
    $queryErrorMessages = [System.Collections.Generic.List[string]]::new()
    $targetedQueryFailed = $false
    try {
        $scopedListeners = @(Get-NetTCPConnection -State Listen -LocalPort $Port -ErrorAction SilentlyContinue -ErrorVariable +scopedQueryErrors)
    } catch {
        $targetedQueryFailed = $true
        [void]$queryErrorMessages.Add($_.Exception.Message)
    }
    if ($scopedQueryErrors.Count -gt 0) {
        $targetedQueryFailed = $true
        foreach ($queryError in $scopedQueryErrors) { if ($queryError.Exception.Message) { [void]$queryErrorMessages.Add([string]$queryError.Exception.Message) } }
    }
    $fallbackUsed = $targetedQueryFailed -or $scopedListeners.Count -eq 0
    $matchingListeners = @($scopedListeners)
    $unfilteredScopedRows = @()
    $unfilteredQueryFailed = $false
    $broadQueryFailed = $false
    if ($fallbackUsed) {
        $unfilteredScopedErrors = @()
        try {
            $unfilteredScopedRows = @(Get-NetTCPConnection -LocalPort $Port -ErrorAction SilentlyContinue -ErrorVariable +unfilteredScopedErrors)
            $matchingListeners = @($unfilteredScopedRows)
        } catch {
            $unfilteredQueryFailed = $true
            [void]$queryErrorMessages.Add($_.Exception.Message)
        }
        if ($unfilteredScopedErrors.Count -gt 0) {
            $unfilteredQueryFailed = $true
            foreach ($queryError in $unfilteredScopedErrors) { if ($queryError.Exception.Message) { [void]$queryErrorMessages.Add([string]$queryError.Exception.Message) } }
        }
        if ($matchingListeners.Count -eq 0) {
            $broadQueryErrors = @()
            try {
                $allConnectionRows = @(Get-NetTCPConnection -ErrorAction SilentlyContinue -ErrorVariable +broadQueryErrors)
                $matchingListeners = @($allConnectionRows | Where-Object { [int]$_.LocalPort -eq $Port })
            } catch {
                $broadQueryFailed = $true
                [void]$queryErrorMessages.Add($_.Exception.Message)
            }
            if ($broadQueryErrors.Count -gt 0) {
                $broadQueryFailed = $true
                foreach ($queryError in $broadQueryErrors) { if ($queryError.Exception.Message) { [void]$queryErrorMessages.Add([string]$queryError.Exception.Message) } }
            }
        }
        if ($unfilteredQueryFailed -and $matchingListeners.Count -eq 0) {
            $broadQueryFailed = $broadQueryFailed -or $unfilteredQueryFailed
        }
        if ($broadQueryFailed) {
            foreach ($queryError in $broadQueryErrors) { if ($queryError.Exception.Message) { [void]$queryErrorMessages.Add([string]$queryError.Exception.Message) } }
        }
    }
    $queryStatus = if (-not $fallbackUsed) { 'targeted-local-port-query-succeeded' }
        elseif ($matchingListeners.Count -gt 0 -and $unfilteredScopedRows.Count -gt 0) { 'listen-state-filter-empty-unfiltered-local-port-query-found-endpoint' }
        elseif ($matchingListeners.Count -gt 0) { 'listen-state-filter-and-scoped-query-empty-broad-table-found-configured-port' }
        elseif ($broadQueryFailed) { 'listen-state-filter-and-diagnostic-query-error' }
        else { 'listen-state-filter-and-diagnostic-query-empty-for-configured-port' }
    $queryError = (@($queryErrorMessages | Select-Object -Unique) -join ' | ')
    $observation = Get-QacS22R10QmpListenerObservation -Connections $matchingListeners -ScopedConnections $scopedListeners -UnfilteredScopedConnections $unfilteredScopedRows -Port $Port -ExpectedProcessId $ProcessId -FallbackQueryUsed $fallbackUsed -QueryError $queryError
    $observation.ProcessAlive = $true
    $observation.ProcessIdentity = $processSummary
    $observation.ProcessIdentityVerified = $true
    $observation.ActualCommandLine = $commandLine
    $observation.Failure = $commandLineFailure
    $observation.DiscoveryQueryStatus = $queryStatus
    $observation.FallbackQueryUsed = $fallbackUsed
    $postQueryProcess = Get-QacProcessRecord -ProcessId $ProcessId
    if (-not $postQueryProcess) {
        $observation.State = 'child-exited-during-listener-query'
        $observation.ProcessAlive = $false
        $observation.ProcessIdentityVerified = $false
        $observation.Owned = $false
        $observation.EndpointReady = $false
    } elseif (-not (Test-QacS22R10DirectChildIdentity -ProcessRecord $postQueryProcess -ExpectedPid $ProcessId -ExpectedParentPid $ParentId -ExpectedExecutable $QemuPath -ExpectedStartUtc $StartUtc)) {
        $observation.State = 'child-identity-changed-during-listener-query'
        $observation.ProcessAlive = $true
        $observation.ProcessIdentity = Get-QacProcessIdentitySummary -ProcessRecord $postQueryProcess
        $observation.ProcessIdentityVerified = $false
        $observation.Owned = $false
        $observation.EndpointReady = $false
        $observation.Failure = 'QAC child identity changed between the before-query and after-query process snapshots.'
    }
    return $observation
}

function Confirm-QacRuntimeOwnership {
    if (-not $script:QacProcess -or $script:QacProcess.HasExited) { throw 'QAC owner process is no longer live; guest control is refused.' }
    $reservation = Get-QacInspectRecord -ReservationId ([string]$script:Execution.reservationId)
    if (-not (Test-QacS22R10ReservationIdentity -Reservation $reservation -ExpectedReservationId ([string]$script:Execution.reservationId) -ExpectedProject 'guideXOSServer' -ExpectedMode 'acceptance' -ExpectedState 'Running' -ExpectedChildProcessId ([int]$script:Execution.childProcessId))) {
        throw 'QAC reservation or registered child identity changed; guest control is refused.'
    }
    $childStartUtc = [DateTimeOffset]::Parse([string]$script:Execution.childStartUtc)
    $childRecord = Get-QacProcessRecord -ProcessId ([int]$script:Execution.childProcessId)
    if (-not $childRecord -or -not (Test-QacS22R10DirectChildIdentity -ProcessRecord $childRecord -ExpectedPid ([int]$script:Execution.childProcessId) -ExpectedParentPid $script:QacProcess.Id -ExpectedExecutable ([string]$script:Execution.qemuExecutable) -ExpectedStartUtc $childStartUtc)) {
        throw 'The exact QAC-owned QEMU child is not live; guest control is refused.'
    }
    $endpointParts = [string]$script:Execution.qmp.endpoint -split ':',2
    if ($endpointParts.Count -ne 2 -or $endpointParts[0] -cne '127.0.0.1') { throw 'Guest control endpoint is not the expected IPv4 loopback address.' }
    $port = 0
    if (-not [int]::TryParse($endpointParts[1],[ref]$port) -or $port -lt 49152 -or $port -gt 65535) { throw 'Guest control endpoint has an invalid QMP port.' }
    $observation = Test-QacChildAndListener -ProcessId ([int]$script:Execution.childProcessId) -ParentId $script:QacProcess.Id -QemuPath ([string]$script:Execution.qemuExecutable) -StartUtc $childStartUtc -Port $port
    Add-QmpListenerProbe -Observation $observation -Stage 'operator-command' -Port $port
    if (-not $observation.Owned -or -not $observation.ProcessIdentityVerified) { throw 'QMP listener no longer matches the exact QAC-owned child; guest control is refused.' }
}

function Invoke-GuestOperatorCommand {
    param([Parameter(Mandatory)][AllowEmptyString()][string]$Text)
    $trimmed = $Text.Trim()
    if (-not $trimmed) {
        $script:CurrentStage = 'guest-interaction'
        $script:CurrentOperation = 'ignored-empty-console-line'
        return $false
    }
    $parts = $trimmed -split '\s+',3
    $script:CurrentStage = 'guest-interaction'
    $script:CurrentOperation = $parts[0].ToLowerInvariant()
    switch ($parts[0].ToLowerInvariant()) {
        'help' {
            Write-Host 'Commands: status | blocks | screenshot LABEL | key KEY | qkey ARROW | move DX,DY | click BUTTON | wait SECONDS | result fail REASON | result pass | shutdown'
            if ($script:Recovery8PageFaultPilot) { Write-Host 'RECOVERY8 page-fault pilot: open the diagnostic candidate terminal, enter rexx-recovery8-pf, then wait for the bounded serial marker. The runner classifies the terminal #PF and performs QMP-owned cleanup.' }
            elseif ($script:Recovery8Qualification) { Write-Host 'RECOVERY8 control: capture the desktop, exercise keyboard and pointer, verify BootInfo/RAMDISK/root/PIT/no-fault serial evidence, then use result pass and shutdown.' }
            elseif ($null -ne $script:Com2TcpPort) { Write-Host 'This run uses result pass for the COM2 storage request/provider/response gate; the external read-only client must also have succeeded.' }
            else { Write-Host 'This run uses result pass for the PacMan guest smoke marker.' }
            Write-Host 'Keys include meta_l, ctrl-esc, ctrl-alt-d/u/g/p (bounded fault diagnostics), esc, enter, tab, backspace, up, down, left, right, f12, alt-f4, letters, digits, slash, dot, shift-semicolon, and shift-letter.'
            Write-Host 'qkey pairs a paced up/down/left/right QMP key event with ownership checks and fail-safe release.'
            Write-Host 'Mouse moves are relative, with each axis limited to -49..49. Clicks pair button down/up with ownership checks.'
            return $false
        }
        'status' {
            Confirm-QacRuntimeOwnership
            $state = Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'query-status'
            Write-Host ("QEMU status={0}; QAC reservation={1}; child PID={2}; serial lines observed={3}" -f $state.status,$script:Execution.reservationId,$script:Execution.childProcessId,$script:SerialLines.Count)
            return $false
        }
        'blocks' {
            Confirm-QacRuntimeOwnership
            $blocks = @(Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'query-block')
            Write-Host (ConvertTo-Json -InputObject $blocks -Depth 12)
            return $false
        }
        'screenshot' {
            if ($parts.Count -lt 2 -or $parts[1] -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,48}$') { throw (New-QacS22R10OperatorInputException 'Use screenshot with a safe alphanumeric label.') }
            Confirm-QacRuntimeOwnership
            $path = Join-Path $script:ScreenshotPath ($parts[1] + '.ppm')
            $command = New-QacS22R10ScreendumpCommand -Path $path
            $response = Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'human-monitor-command' -Arguments @{ 'command-line' = $command }
            if (-not [string]::IsNullOrWhiteSpace([string]$response)) { throw "QEMU screendump command failed: $response" }
            $until = [DateTimeOffset]::UtcNow.AddSeconds(5)
            while (-not (Test-Path -LiteralPath $path -PathType Leaf) -and [DateTimeOffset]::UtcNow -lt $until) { Start-Sleep -Milliseconds 100 }
            if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw 'QEMU did not create the requested private screenshot.' }
            Read-SerialAvailable
            Add-ExecutionEvent -Type 'screenshot' -Data @{path=$path;bytes=(Get-Item -LiteralPath $path).Length;result=$response}
            Write-Host "Screenshot saved: $path"
            return $false
        }
        'key' {
            if ($parts.Count -lt 2 -or $parts[1] -notmatch '^(?i)(meta_l|meta_r|ctrl-esc|ctrl-alt-[dugp]|esc|enter|tab|backspace|space|up|down|left|right|home|end|pageup|pagedown|f12|alt-f4|slash|dot|shift-semicolon|shift-[a-z]|[a-z0-9])$') { throw (New-QacS22R10OperatorInputException 'Unsupported QMP key. Use one key from help.') }
            Confirm-QacRuntimeOwnership
            [void](Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'human-monitor-command' -Arguments @{ 'command-line' = "sendkey $($parts[1].ToLowerInvariant())" })
            Add-ExecutionEvent -Type 'guest-key' -Data @{key=$parts[1].ToLowerInvariant()}
            return $false
        }
        'qkey' {
            if ($parts.Count -ne 2 -or $parts[1] -notmatch '^(?i)(up|down|left|right)$') { throw (New-QacS22R10OperatorInputException 'Use qkey with up, down, left, or right.') }
            $key = $parts[1].ToLowerInvariant()
            $keyMayBeDown = $false
            try {
                Confirm-QacRuntimeOwnership
                $keyMayBeDown = $true
                [void](Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'input-send-event' -Arguments @{events=@(@{type='key';data=@{key=@{type='qcode';data=$key};down=$true}})})
                Add-ExecutionEvent -Type 'guest-qcode-key-down' -Data @{key=$key;endpoint=$script:Execution.qmp.endpoint;childProcessId=$script:Execution.childProcessId}
                Start-Sleep -Milliseconds 275
                Confirm-QacRuntimeOwnership
                [void](Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'input-send-event' -Arguments @{events=@(@{type='key';data=@{key=@{type='qcode';data=$key};down=$false}})})
                $keyMayBeDown = $false
                Add-ExecutionEvent -Type 'guest-qcode-key-up' -Data @{key=$key;endpoint=$script:Execution.qmp.endpoint;childProcessId=$script:Execution.childProcessId}
                Start-Sleep -Milliseconds 300
            } finally {
                if ($keyMayBeDown) {
                    try {
                        Confirm-QacRuntimeOwnership
                        [void](Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'input-send-event' -Arguments @{events=@(@{type='key';data=@{key=@{type='qcode';data=$key};down=$false}})})
                        Add-ExecutionEvent -Type 'guest-qcode-key-failsafe-up' -Data @{key=$key;endpoint=$script:Execution.qmp.endpoint;childProcessId=$script:Execution.childProcessId}
                    } catch {
                        Add-ExecutionEvent -Type 'guest-qcode-key-failsafe-release-skipped' -Data @{key=$key;reason=$_.Exception.Message}
                    }
                }
            }
            return $false
        }
        'move' {
            if ($parts.Count -ne 2 -or $parts[1] -notmatch '^(-?\d+),(-?\d+)$') { throw (New-QacS22R10OperatorInputException 'Use move dx,dy with integer deltas.') }
            $dx = 0; $dy = 0
            if (-not [int]::TryParse($Matches[1],[ref]$dx) -or -not [int]::TryParse($Matches[2],[ref]$dy)) { throw (New-QacS22R10OperatorInputException 'Mouse deltas must be 32-bit integers.') }
            if ([Math]::Abs([long]$dx) -gt 49 -or [Math]::Abs([long]$dy) -gt 49) { throw (New-QacS22R10OperatorInputException 'Each relative mouse axis must be within -49..49.') }
            if ($dx -eq 0 -and $dy -eq 0) { throw (New-QacS22R10OperatorInputException 'Relative mouse move must include a non-zero delta.') }
            Confirm-QacRuntimeOwnership
            $events = @()
            if ($dx -ne 0) { $events += @{type='rel';data=@{axis='x';value=$dx}} }
            if ($dy -ne 0) { $events += @{type='rel';data=@{axis='y';value=$dy}} }
            [void](Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'input-send-event' -Arguments @{events=$events})
            Add-ExecutionEvent -Type 'guest-pointer-move' -Data @{dx=$dx;dy=$dy;endpoint=$script:Execution.qmp.endpoint;childProcessId=$script:Execution.childProcessId}
            Write-Host "Relative mouse move sent: $dx,$dy"
            return $false
        }
        'click' {
            if ($parts.Count -ne 2 -or $parts[1].ToLowerInvariant() -notin @('left','middle','right')) { throw (New-QacS22R10OperatorInputException 'Use click with left, middle, or right.') }
            $button = $parts[1].ToLowerInvariant()
            $buttonMayBeDown = $false
            try {
                Confirm-QacRuntimeOwnership
                $buttonMayBeDown = $true
                [void](Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'input-send-event' -Arguments @{events=@(@{type='btn';data=@{down=$true;button=$button}})})
                Add-ExecutionEvent -Type 'guest-pointer-button-down' -Data @{button=$button;endpoint=$script:Execution.qmp.endpoint;childProcessId=$script:Execution.childProcessId}
                Start-Sleep -Milliseconds 500
                Confirm-QacRuntimeOwnership
                try {
                    [void](Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'input-send-event' -Arguments @{events=@(@{type='btn';data=@{down=$false;button=$button}})})
                } catch {
                    $buttonReleaseFailure = $_
                    try {
                        Read-SerialAvailable
                        $qmpTranscriptLines = [IO.File]::ReadAllLines($script:QmpTranscriptPath)
                    } catch {
                        Add-ExecutionEvent -Type 'guest-shutdown-evidence-read-failed' -Data @{button=$button;reason=$_.Exception.Message;qmpReleaseFailure=$buttonReleaseFailure.Exception.Message}
                        throw $buttonReleaseFailure
                    }
                    if (Test-QacS22R10ExpectedGuestShutdownAfterInputReleaseFailure -FailureMessage $buttonReleaseFailure.Exception.Message -QmpTranscriptLines $qmpTranscriptLines -ObservedSerialLines $script:SerialLines.ToArray()) {
                        $buttonMayBeDown = $false
                        $script:Execution.timings.guestShutdownObservedAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
                        if ($script:Recovery8Qualification) { $script:Execution.recovery8Qualification.cleanupClassification = 'GUEST_REQUESTED_SHUTDOWN' }
                        Add-ExecutionEvent -Type 'guest-shutdown-observed-during-button-release' -Data @{button=$button;qmpReleaseFailure=$buttonReleaseFailure.Exception.Message;evidence='QMP SHUTDOWN guest=true reason=guest-shutdown and exact normal desktop shutdown serial marker'}
                        Confirm-QacRuntimeOwnership
                        $reply = Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'quit' -TimeoutMilliseconds 5000
                        $script:Execution.qmp.quitResponse = $reply
                        $script:Execution.qmp.quitAcknowledged = $true
                        Add-ExecutionEvent -Type 'qmp-quit-after-guest-shutdown-acknowledged' -Data @{response=$reply;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;endpoint=$script:Execution.qmp.endpoint}
                        Write-Host 'The desktop shutdown completed; QMP quit was acknowledged. Verifying QAC child exit and reservation release.'
                        return $true
                    }
                    throw $buttonReleaseFailure
                }
                $buttonMayBeDown = $false
                Add-ExecutionEvent -Type 'guest-pointer-button-up' -Data @{button=$button;endpoint=$script:Execution.qmp.endpoint;childProcessId=$script:Execution.childProcessId}
                Start-Sleep -Milliseconds 500
            } finally {
                if ($buttonMayBeDown) {
                    try {
                        Confirm-QacRuntimeOwnership
                        [void](Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'input-send-event' -Arguments @{events=@(@{type='btn';data=@{down=$false;button=$button}})})
                        Add-ExecutionEvent -Type 'guest-pointer-button-failsafe-up' -Data @{button=$button;endpoint=$script:Execution.qmp.endpoint;childProcessId=$script:Execution.childProcessId}
                    } catch {
                        Add-ExecutionEvent -Type 'guest-pointer-button-failsafe-release-skipped' -Data @{button=$button;reason=$_.Exception.Message}
                    }
                }
            }
            return $false
        }
        'wait' {
            $seconds = 0
            if ($parts.Count -lt 2 -or -not [int]::TryParse($parts[1],[ref]$seconds) -or $seconds -lt 0 -or $seconds -gt 1200) { throw (New-QacS22R10OperatorInputException 'wait must be between 0 and 1200 seconds.') }
            $until = [DateTimeOffset]::UtcNow.AddSeconds($seconds)
            while ([DateTimeOffset]::UtcNow -lt $until -and -not $script:QacProcess.HasExited) {
                Read-SerialAvailable
                Drain-QacOutput -Process $script:QacProcess -StdoutTask ([ref]$script:StdoutTask) -StderrTask ([ref]$script:StderrTask)
                Start-Sleep -Milliseconds 100
            }
            Write-Host "Waited $seconds seconds; serial lines observed=$($script:SerialLines.Count)."
            return $false
        }
        'result' {
            if ($parts.Count -lt 2) { throw (New-QacS22R10OperatorInputException 'result requires pass or fail.') }
            $kind = $parts[1].ToLowerInvariant()
            if ($kind -eq 'pass') {
                if ($script:Recovery8PageFaultPilot) {
                    throw (New-QacS22R10OperatorInputException 'The RECOVERY8 #PF result is classified automatically from the bounded terminal exception marker.')
                }
                $guest = if ($script:Recovery8Qualification) {
                    Get-Recovery8ControlGuestResult -ObservedSerialLines $script:SerialLines.ToArray()
                } elseif ($null -ne $script:Com2TcpPort) {
                    Get-QacS22R10Com2GuestResult -ObservedSerialLines $script:SerialLines.ToArray()
                } else {
                    Get-QacS22R10GuestResult -ObservedSerialLines $script:SerialLines.ToArray()
                }
                if ($guest.Result -ne 'PASS') { throw "Guest PASS is rejected because the configured qualification markers were not satisfied: $($guest.Reason)" }
                $script:Execution.guestResult = 'PASS'
                $script:Execution.guestResultReason = $guest.Reason
            } elseif ($kind -eq 'fail') {
                $script:Execution.guestResult = 'FAIL'
                $script:Execution.guestResultReason = if ($parts.Count -ge 3) { $parts[2] } else { 'Operator classified the existing guest smoke workflow as failed.' }
            } else { throw (New-QacS22R10OperatorInputException 'result requires pass or fail.') }
            $script:Execution.timings.guestCompletionOrFailureAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
            Set-ExecutionState -State 'GuestEvaluationComplete' -Data @{guestResult=$script:Execution.guestResult;reason=$script:Execution.guestResultReason}
            Write-Host "Guest result recorded: $($script:Execution.guestResult) — $($script:Execution.guestResultReason)"
            return $false
        }
        { $_ -in @('shutdown','quit','done') } {
            if ($script:Execution.guestResult -notin @('PASS','FAIL')) { throw (New-QacS22R10OperatorInputException 'Record the guest result before requesting QMP shutdown.') }
            Confirm-QacRuntimeOwnership
            $script:Execution.timings.qmpShutdownRequestedAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
            if ($script:Recovery8Qualification -and -not $script:Execution.recovery8Qualification.cleanupClassification) { $script:Execution.recovery8Qualification.cleanupClassification = 'QMP_CONTROLLED_CLEANUP' }
            Set-ExecutionState -State 'ShutdownRequested' -Data @{qmpEndpoint=$script:Execution.qmp.endpoint}
            $reply = Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'quit' -TimeoutMilliseconds 5000
            $script:Execution.qmp.quitResponse = $reply
            $script:Execution.qmp.quitAcknowledged = $true
            Add-ExecutionEvent -Type 'qmp-quit-acknowledged' -Data @{response=$reply}
            Write-Host 'QMP quit was acknowledged; waiting for QAC to verify exact child exit and reservation release.'
            return $true
        }
        default { throw (New-QacS22R10OperatorInputException "Unknown guest operator command: $($parts[0]). Type help.") }
    }
}

function Complete-Recovery8PageFaultPilot {
    param(
        [Parameter(Mandatory)][bool]$Passed,
        [Parameter(Mandatory)][string]$Reason,
        [Parameter(Mandatory)][string]$CleanupClassification,
        [string]$ObservedLine
    )
    if (-not $script:Recovery8PageFaultPilot -or $script:Execution.guestResult -ne 'INCOMPLETE') {
        throw 'RECOVERY8 #PF pilot completion was requested outside the active incomplete pilot.'
    }
    $script:Execution.guestResult = if ($Passed) { 'PASS' } else { 'FAIL' }
    $script:Execution.guestResultReason = $Reason
    $script:Execution.recovery8Qualification.cleanupClassification = $CleanupClassification
    $script:Execution.recovery8Qualification.terminalFaultMarkerObserved = -not [string]::IsNullOrWhiteSpace($ObservedLine)
    $script:Execution.timings.guestCompletionOrFailureAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
    Add-ExecutionEvent -Type 'recovery8-page-fault-classified' -Data @{result=$script:Execution.guestResult;reason=$Reason;cleanupClassification=$CleanupClassification;terminalFaultMarkerObserved=$script:Execution.recovery8Qualification.terminalFaultMarkerObserved;line=$ObservedLine}
    Set-ExecutionState -State 'GuestEvaluationComplete' -Data @{guestResult=$script:Execution.guestResult;reason=$Reason;cleanupClassification=$CleanupClassification}
    if (-not (Invoke-GuestOperatorCommand 'shutdown')) { throw 'RECOVERY8 #PF pilot QMP cleanup did not complete.' }
    return $true
}

function New-QacExecutionProcess {
    param([Parameter(Mandatory)][string[]]$Arguments)
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $script:QacCli
    $start.WorkingDirectory = $repoRoot
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $false
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    foreach ($argument in $Arguments) { $start.ArgumentList.Add([string]$argument) }
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    if (-not $process.Start()) { throw 'Could not start QAC managed-run CLI.' }
    return $process
}

function Complete-QacAttempt {
    param([Parameter(Mandatory)][Diagnostics.Process]$Process)
    $shutdownObserved = $script:Execution.timings.qmpShutdownRequestedAtUtc -or $script:Execution.timings.guestShutdownObservedAtUtc
    $waitSeconds = if ($shutdownObserved) { $ShutdownTimeoutSeconds } else { 30 }
    $deadline = [DateTimeOffset]::UtcNow.AddSeconds($waitSeconds)
    while (-not $Process.HasExited -and [DateTimeOffset]::UtcNow -lt $deadline) {
        Drain-QacOutput -Process $Process -StdoutTask ([ref]$script:StdoutTask) -StderrTask ([ref]$script:StderrTask)
        Read-SerialAvailable
        Start-Sleep -Milliseconds 100
    }
    if (-not $Process.HasExited) {
        if ($script:Execution.childProcessId -gt 0) {
            Set-ManifestExecution -Status 'unknown' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId
            Set-ExecutionState -State 'RecoveryRequired' -Data @{reason="QAC managed child did not exit within the bounded $waitSeconds-second supervision window"}
        }
        throw "QAC managed-run process remained active after the bounded $waitSeconds-second supervision window; it was not terminated."
    }
    $Process.WaitForExit()
    $remainingOutput = @(Complete-QacS22R10ProcessOutputDrain -Process $Process -StdoutTask ([ref]$script:StdoutTask) -StderrTask ([ref]$script:StderrTask))
    foreach ($outputLine in $remainingOutput) {
        Add-QacOutputLine -Stream $outputLine.Stream -Line $outputLine.Line
    }
    [void](Confirm-QacReleaseReport)
    $script:Execution.qacCliExitCode = $Process.ExitCode
    Add-ExecutionEvent -Type 'qac-cli-exit' -Data @{exitCode=$Process.ExitCode}
}

$script:Execution = $null
$script:ManifestPath = $null
$script:OutputPath = $null
$script:QacLogPath = $null
$script:EventLogPath = $null
$script:SerialPath = $null
$script:ScreenshotPath = $null
$script:SerialOffset = [int64]0
$script:SerialPending = ''
$script:SerialLines = [System.Collections.Generic.List[string]]::new()
$script:QmpClient = $null
$script:QmpProbeLogPath = $null
$script:QmpStartupStopwatch = $null
$script:QmpProbeSequence = 0
$script:StartupFailure = $null
$script:StartupFailureStage = $null
$script:QacProcess = $null
$script:StdoutTask = $null
$script:StderrTask = $null
$script:RuntimeDeadlineUtc = $null
$script:ConsoleInputTask = $null
$script:RuntimeShutdownSent = $false
$script:GuestRuntimeTimeoutSeconds = $GuestRuntimeTimeoutSeconds
$script:PersistentDataVolume = [bool]$PersistentDataVolume
$script:Recovery8PageFaultPilot = [bool]$Recovery8PageFaultPilot
$script:Recovery8Qualification = [bool]$Recovery8Qualification -or $script:Recovery8PageFaultPilot
$script:Recovery8ObservationSeconds = $Recovery8ObservationSeconds
$script:Recovery8ArmDeadlineUtc = $null
$script:Recovery8FaultDeadlineUtc = $null
$script:CurrentStage = 'preflight'
$script:CurrentOperation = $null
$script:EmptyConsoleLineLogged = $false

try {
    $script:QacCli = Resolve-QacCli -ExplicitPath $QacCliPath
    $qemu = (Resolve-Path -LiteralPath $QemuPath -ErrorAction Stop).Path
    if ([IO.Path]::GetFileName($qemu) -cne 'qemu-system-x86_64.exe') { throw 'QEMU executable must be qemu-system-x86_64.exe.' }
    if ($script:Recovery8Qualification -and ($PublicPreviewIsoOnly -or $PersistentDataVolume -or $null -ne $Com2TcpPort)) {
        throw 'RECOVERY8 qualification requires the isolated private-ESP UEFI workflow without public-preview, persistent-data, or COM2 profiles.'
    }
    $qemuFileInfo = Get-Item -LiteralPath $qemu -ErrorAction Stop
    $qemuSha256 = (Get-FileHash -LiteralPath $qemu -Algorithm SHA256 -ErrorAction Stop).Hash.ToLowerInvariant()
    if ($script:Recovery8Qualification) {
        $qemuVersion = 'file-metadata=' + [string]$qemuFileInfo.VersionInfo.ProductVersion + '; sha256=' + $qemuSha256
    } else {
        $versionStart = [Diagnostics.ProcessStartInfo]::new()
        $versionStart.FileName = $qemu
        $versionStart.WorkingDirectory = $repoRoot
        $versionStart.UseShellExecute = $false
        $versionStart.CreateNoWindow = $true
        $versionStart.RedirectStandardOutput = $true
        $versionStart.RedirectStandardError = $true
        $versionStart.ArgumentList.Add('--version')
        $versionProcess = [Diagnostics.Process]::new()
        $versionProcess.StartInfo = $versionStart
        if (-not $versionProcess.Start()) { throw 'Installed QEMU executable could not be started for its read-only version check.' }
        $versionStdoutTask = $versionProcess.StandardOutput.ReadToEndAsync()
        $versionStderrTask = $versionProcess.StandardError.ReadToEndAsync()
        if (-not $versionProcess.WaitForExit(10000)) {
            $versionProcess.Kill()
            $versionProcess.WaitForExit()
            throw 'Installed QEMU executable timed out during its read-only version check.'
        }
        $versionText = $versionStdoutTask.GetAwaiter().GetResult() + $versionStderrTask.GetAwaiter().GetResult()
        $qemuVersion = (($versionText -split "`r?`n")[0]).Trim()
        $versionExitCode = $versionProcess.ExitCode
        $versionProcess.Dispose()
        if ($versionExitCode -ne 0 -or $qemuVersion -notmatch '^QEMU emulator version') { throw 'Installed QEMU executable failed its read-only version check.' }
    }

    $script:Execution = [ordered]@{
        schemaVersion=1; runId=$null; workspacePath=$null; manifestPath=$null; state='Preparing';
        project='guideXOSServer'; mode='acceptance'; workflow=$(if ($Recovery8PageFaultPilot) { 'recovery8-pagefault-ist4-qac' } elseif ($script:Recovery8Qualification) { 'recovery8-normal-control-qac' } elseif ($PersistentDataVolume) { 's22r22-persistent-data-volume-qac' } elseif ($PublicPreviewIsoOnly) { 's22r18-public-preview-iso-only-qac' } else { 's22r10-pacman-uefi-qac' });
        qacCli=$script:QacCli; qemuExecutable=$qemu; qemuVersion=$qemuVersion; qemuSha256=$qemuSha256;
        qacReservationId=$null; reservationId=$null; queuePosition=$null; qacCliProcessId=$null;
        childProcessId=$null; childStartUtc=$null; childExitVerified=$false; qemuExitCode=$null; qacCliExitCode=$null;
        qacCliReleaseReported=$false; qacCliReleaseReportedReservationId=$null; qacCliReleaseReportedChildProcessId=0; qacCliReleaseLineObservedAtUtc=$null;
        reservationReleaseVerified=$false; recoveryRequired=$false;
        manifestSchemaVersion=1; failureDetails=$null; qmp=[ordered]@{endpoint=$null;status='not-allocated';ownership='unbound';quitAcknowledged=$false;quitResponse=$null;lastConnectionError=$null;lastListenerProbe=$null};
        qemuArguments=@(); persistentDataVolume=$null; recovery8Qualification=[ordered]@{enabled=$script:Recovery8Qualification;type=$(if ($Recovery8PageFaultPilot) {'terminal-page-fault-ist4'} elseif ($script:Recovery8Qualification) {'normal-control'} else {'not-applicable'});observationSeconds=if ($Recovery8PageFaultPilot) {$Recovery8ObservationSeconds} else {$null};guardBase=$null;terminalFaultMarkerObserved=$false;cleanupClassification=$null}; com2Transport=[ordered]@{enabled=($null -ne $Com2TcpPort);port=if($null -ne $Com2TcpPort){[int]$Com2TcpPort}else{$null};endpoint=if($null -ne $Com2TcpPort){'127.0.0.1:{0}' -f [int]$Com2TcpPort}else{$null}}; guestResult='INCOMPLETE'; guestResultReason=$null; cleanupEligible=$false;
        timings=[ordered]@{stagingStartAtUtc=$null;stagingCompleteAtUtc=$null;reservationRequestedAtUtc=$null;reservationGrantedAtUtc=$null;qemuChildStartAtUtc=$null;firstGuestProgressAtUtc=$null;guestCompletionOrFailureAtUtc=$null;qmpShutdownRequestedAtUtc=$null;guestShutdownObservedAtUtc=$null;qemuChildExitAtUtc=$null;qacReleaseReportedAtUtc=$null;qacReleaseVerifiedAtUtc=$null};
        attempts=[System.Collections.Generic.List[object]]::new(); events=[System.Collections.Generic.List[object]]::new()
    }

    $script:Execution.timings.stagingStartAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
    if ($PublicPreviewIsoOnly -and $null -ne $Com2TcpPort) { throw 'Public-preview QAC runs cannot attach guest-accessible COM2 host integration.' }
    if (-not $PublicPreviewIsoOnly -and [string]::IsNullOrWhiteSpace($EspPath)) { throw 'The existing S22R10 workflow requires -EspPath.' }
    if ($PersistentDataVolume -and -not $PublicPreviewIsoOnly) { throw 'The S22R22 persistent data-volume profile requires -PublicPreviewIsoOnly.' }
    if ($PersistentDataVolume) {
        if ([string]::IsNullOrWhiteSpace($DataImagePath) -or
            [string]::IsNullOrWhiteSpace($DataVolumeRoot) -or
            $ExpectedDataImageSha256 -notmatch '^[A-Fa-f0-9]{64}$') {
            throw 'The S22R22 profile requires a dedicated writable .img path, its root directory, and its expected current SHA-256.'
        }
        $dataPath = Get-QacS22R10FullPath $DataImagePath
        $dataRootPath = Get-QacS22R10FullPath $DataVolumeRoot
        if (-not [string]::Equals((Split-Path -Parent $dataPath),$dataRootPath,[StringComparison]::OrdinalIgnoreCase) -or
            [IO.Path]::GetExtension($dataPath) -ine '.img' -or
            -not $dataPath.Contains('\CodexArtifacts\S22R22\persistent-data\',[StringComparison]::OrdinalIgnoreCase)) {
            throw 'S22R22 guest storage must be one .img file directly under E:\CodexArtifacts\S22R22\persistent-data.'
        }
    } elseif (-not [string]::IsNullOrWhiteSpace($DataImagePath) -or
              -not [string]::IsNullOrWhiteSpace($DataVolumeRoot) -or
              -not [string]::IsNullOrWhiteSpace($ExpectedDataImageSha256)) {
        throw 'Writable data-image arguments are only valid with -PersistentDataVolume.'
    }
    if ($PersistentDataVolume) {
        $prepare = Join-Path $PSScriptRoot 'prepare-qac-s22r22-persistent-preview.ps1'
        $prepareArguments = @{
            IsoPath=$IsoPath; OvmfPath=$OvmfPath; DataImagePath=$DataImagePath; DataVolumeRoot=$DataVolumeRoot; RunId=$RunId;
            ExpectedIsoSha256=$ExpectedIsoSha256; ExpectedOvmfSha256=$ExpectedOvmfSha256; ExpectedDataImageSha256=$ExpectedDataImageSha256
        }
    } elseif ($PublicPreviewIsoOnly) {
        $prepare = Join-Path $PSScriptRoot 'prepare-qac-s22r18-public-preview.ps1'
        $prepareArguments = @{
            IsoPath=$IsoPath; OvmfPath=$OvmfPath; RunId=$RunId;
            ExpectedIsoSha256=$ExpectedIsoSha256; ExpectedOvmfSha256=$ExpectedOvmfSha256
        }
    } else {
        $prepare = Join-Path $PSScriptRoot 'prepare-qac-uefi-artifacts.ps1'
        $prepareArguments = @{
            EspPath=$EspPath; IsoPath=$IsoPath; OvmfPath=$OvmfPath; RunId=$RunId;
            ExpectedEspSha256=$ExpectedEspSha256; ExpectedIsoSha256=$ExpectedIsoSha256; ExpectedOvmfSha256=$ExpectedOvmfSha256
        }
        if ($script:Recovery8Qualification) { $prepareArguments.Workflow = [string]$script:Execution.workflow }
    }
    if (-not [string]::IsNullOrWhiteSpace($OutputRoot)) { $prepareArguments.OutputRoot = $OutputRoot }
    $prepareText = & $prepare @prepareArguments
    $prepared = ($prepareText -join "`n") | ConvertFrom-Json -ErrorAction Stop
    if (-not $prepared.prepared -or $prepared.qemuLaunched -or [string]::IsNullOrWhiteSpace($prepared.manifestPath)) { throw 'Accepted QAC3C2 helper did not return a completed staged workspace.' }

    $script:ManifestPath = [string]$prepared.manifestPath
    $script:Validated = Get-QacS22R10ValidatedManifest -ManifestPath $script:ManifestPath -PublicPreviewIsoOnly:$PublicPreviewIsoOnly -PersistentDataVolume:$PersistentDataVolume -ExpectedDataImagePath $DataImagePath -ExpectedDataVolumeRoot $DataVolumeRoot -ExpectedDataImageSha256 $ExpectedDataImageSha256 -ExpectedWorkflow ([string]$script:Execution.workflow)
    $manifest = $script:Validated.Manifest
    if ($null -ne $Com2TcpPort) {
        $com2Probe = $null
        try {
            $com2Probe = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, [int]$Com2TcpPort)
            $com2Probe.Server.ExclusiveAddressUse = $true
            $com2Probe.Start(1)
        } catch {
            throw "COM2 loopback port $Com2TcpPort is not available; QAC admission was not requested."
        } finally {
            if ($null -ne $com2Probe) { $com2Probe.Stop() }
        }
        $manifest = Set-QacS22R10Com2ManifestTransport -Manifest $manifest -Port ([int]$Com2TcpPort)
        Write-AtomicJson -Path $script:ManifestPath -Value $manifest
        $script:Validated = Get-QacS22R10ValidatedManifest -ManifestPath $script:ManifestPath -PublicPreviewIsoOnly:$PublicPreviewIsoOnly -PersistentDataVolume:$PersistentDataVolume -ExpectedDataImagePath $DataImagePath -ExpectedDataVolumeRoot $DataVolumeRoot -ExpectedDataImageSha256 $ExpectedDataImageSha256
        $manifest = $script:Validated.Manifest
    }
    $script:Execution.runId = [string]$manifest.runId
    $script:Execution.workspacePath = [string]$manifest.workspacePath
    $script:Execution.manifestPath = $script:ManifestPath
    $script:Execution.manifestSchemaVersion = [int]$manifest.schemaVersion
    $script:Execution.sourceArtifacts = @($manifest.artifacts | ForEach-Object { [ordered]@{name=$_.name;sourcePath=$_.sourcePath;sourceSha256=$_.sourceSha256;privatePath=$_.privatePath;privateSha256=$_.privateSha256;access=$_.access;disposition=$_.disposition} })
    if ($PersistentDataVolume) {
        $dataIdentity = Get-QacS22R10ArtifactIdentity -Path $DataImagePath -Kind file
        if ($dataIdentity.Sha256 -ine $ExpectedDataImageSha256.ToLowerInvariant()) { throw 'Persistent data image changed during QAC workspace staging.' }
        $script:Execution.persistentDataVolume = [ordered]@{
            path = $dataIdentity.Path
            role = 'dedicated-persistent-test-data-volume'
            stableAtaSerial = 'GXOS-DATA-V1'
            qemuFormat = 'raw'
            bytes = [int64]$dataIdentity.TotalBytes
            beforeQacSha256 = $dataIdentity.Sha256
            beforeGuestSha256 = $null
            afterQacSha256 = $null
            afterQacBytes = $null
            reusedAcrossReservations = $true
            bootable = $false
        }
    }
    $script:Execution.timings.stagingCompleteAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
    $script:CurrentStage = 'qac-admission'
    $script:OutputPath = $script:Validated.Outputs
    $script:SerialPath = Get-QacS22R10FullPath (Join-Path $script:Validated.Workspace ([string]$manifest.outputs.serialLog).Replace('/','\'))
    $script:ScreenshotPath = Get-QacS22R10FullPath (Join-Path $script:Validated.Workspace ([string]$manifest.outputs.screenshots).Replace('/','\'))
    $script:QacLogPath = Join-Path $script:OutputPath 'qac-run.log'
    $script:EventLogPath = Join-Path $script:OutputPath 'host-execution.jsonl'
    $script:ExecutionPath = Join-Path $script:OutputPath 'execution.json'
    $script:QmpTranscriptPath = Get-QacS22R10FullPath (Join-Path $script:Validated.Workspace ([string]$manifest.outputs.qmpTranscript).Replace('/','\'))
    $script:QmpProbeLogPath = Join-Path $script:OutputPath 'qmp-listener-probes.jsonl'
    foreach ($path in @($script:QacLogPath,$script:EventLogPath,$script:QmpTranscriptPath,$script:QmpProbeLogPath)) { [IO.File]::WriteAllText($path,'',(New-Object Text.UTF8Encoding($false))) }
    Write-ExecutionRecord
    Set-ExecutionState -State 'Prepared' -Data @{manifestPath=$script:ManifestPath;workspacePath=$script:Validated.Workspace}

    $canonicalIdentitiesBefore = @{}
    foreach ($artifact in @($manifest.artifacts)) {
        $kind = [string]$artifact.kind
        $identity = Get-QacS22R10ArtifactIdentity -Path ([string]$artifact.sourcePath) -Kind $kind
        if ($identity.Sha256 -ne [string]$artifact.sourceSha256) { throw "Canonical artifact '$($artifact.name)' changed after staging." }
        $canonicalIdentitiesBefore[[string]$artifact.name] = [ordered]@{path=$identity.Path;sha256=$identity.Sha256;bytes=$identity.TotalBytes;files=$identity.FileCount}
    }
    $script:Execution.canonicalIdentitiesBefore = $canonicalIdentitiesBefore
    $script:Execution.hostResources = [ordered]@{
        availableMemoryBytes=[int64](Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory * 1KB
        qemuMemoryBytes=2GB
        availableWorkspaceBytes=[int64]([IO.DriveInfo]::new([IO.Path]::GetPathRoot($script:Validated.Workspace)).AvailableFreeSpace)
    }
    if ($script:Execution.hostResources.availableMemoryBytes -lt (2500MB)) { throw 'Less than 2.5 GiB of physical memory is available for the existing 2 GiB guest.' }
    if ($script:Execution.hostResources.availableWorkspaceBytes -lt (512MB)) { throw 'Less than 512 MiB of free space remains on the private workspace volume.' }

    $preflight = foreach ($name in @('status','list','queue')) {
        $result = Invoke-QacCliText -Arguments @($name) -TimeoutSeconds 15
        [IO.File]::WriteAllText((Join-Path $script:OutputPath "qac-preflight-$name.txt"),$result.Stdout + $result.Stderr,(New-Object Text.UTF8Encoding($false)))
        if ($result.ExitCode -ne 0) { throw "QAC $name preflight failed with exit $($result.ExitCode); launch is blocked." }
        [PSCustomObject]@{command=$name;exitCode=$result.ExitCode;stdout=$result.Stdout;stderr=$result.Stderr}
    }
    if (-not (Test-QacS22R10CoordinatorOnline -StatusOutput $preflight[0].stdout -ExitCode $preflight[0].exitCode)) { throw 'QAC coordinator is unavailable or in Recovery Required; refusing unmanaged fallback.' }
    if ($script:Recovery8Qualification) {
        if ($preflight[0].stdout -notmatch '(?m)^QEMU processes: 0 \(0 foreign\)\s*$' -or
            $preflight[0].stdout -notmatch '(?m)^Managed sessions: 0; queued: 0; blocked: 0\s*$' -or
            $preflight[1].stdout -notmatch '(?m)^Reservations: 0\s*$' -or
            $preflight[1].stdout -notmatch '(?m)^Managed sessions:\s*0\s*$' -or
            $preflight[2].stdout -match '(?im)(queued|blocked)\s*:?\s*[1-9][0-9]*') {
            throw 'RECOVERY8 QAC admission is blocked because foreign QEMU processes, reservations, managed sessions, queued runs, or blocked runs are present.'
        }
    }
    $script:Execution.qacPreflight = @($preflight | ForEach-Object { [ordered]@{command=$_.command;exitCode=$_.exitCode;stdout=$_.stdout;stderr=$_.stderr} })
    Add-ExecutionEvent -Type 'preflight-complete' -Data @{qac='Online';reservationSnapshot=(Join-Path $script:OutputPath 'qac-preflight-list.txt');qemuVersion=$qemuVersion}
    Set-ManifestExecution -Status 'active'

    $smokeCompleted = $false
    $collisionAttempts = [System.Collections.Generic.List[int]]::new()
    for ($attemptNumber = 1; $attemptNumber -le $MaxQmpPortAttempts; $attemptNumber++) {
        $script:StartupFailure = $null
        $script:StartupFailureStage = $null
        $script:QmpStartupStopwatch = $null
        $script:QmpProbeSequence = 0
        $script:Execution.qmp.lastConnectionError = $null
        $script:Execution.qmp.lastListenerProbe = $null
        Set-ManifestExecution -Status 'active' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId
        $excludedPorts = @($collisionAttempts.ToArray())
        if ($null -ne $Com2TcpPort) { $excludedPorts += [int]$Com2TcpPort }
        $port = Get-QacS22R10QmpPortCandidate -ExcludePort $excludedPorts
        $collisionAttempts.Add($port)
        $script:Execution.qmp.endpoint = "127.0.0.1:$port"
        $script:Execution.qmp.status = 'candidate-unbound'
        $script:Execution.qmp.ownership = 'candidate-not-reserved'
        $script:Execution.reservationReleaseVerified = $false
        $script:Execution.childExitVerified = $false
        $script:Execution.qacCliReleaseReported = $false
        $script:Execution.qacCliReleaseReportedReservationId = $null
        $script:Execution.qacCliReleaseReportedChildProcessId = 0
        $script:Execution.qacCliReleaseLineObservedAtUtc = $null
        $script:Execution.qemuExitCode = $null
        $script:Execution.qacCliExitCode = $null
        $script:Execution.recoveryRequired = $false
        $script:Execution.reservationId = $null
        $script:Execution.childProcessId = $null
        $script:Execution.childStartUtc = $null
        $script:RuntimeDeadlineUtc = $null
        $script:RuntimeShutdownSent = $false
        $script:Execution.qemuArguments = @(New-QacS22R10QemuArguments -ValidatedManifest $script:Validated -QemuPath $qemu -QmpPort $port -Com2TcpPort $Com2TcpPort)
        $attempt = [ordered]@{number=$attemptNumber;qmpPort=$port;endpointStatus='unbound-candidate';reservationId=$null;childProcessId=$null;guestProgressObserved=$false;result='running'}
        $script:Execution.attempts.Add($attempt)
        Add-ExecutionEvent -Type 'qmp-endpoint-candidate' -Data @{attempt=$attemptNumber;endpoint=$script:Execution.qmp.endpoint;ownership='not-reserved-before-QAC-grant'}
        $attemptLogOffset = if (Test-Path -LiteralPath $script:QacLogPath) { (Get-Item -LiteralPath $script:QacLogPath).Length } else { [int64]0 }
        $qacArguments = @(New-QacS22R10QacArguments -QemuPath $qemu -QemuArguments $script:Execution.qemuArguments)
        if ($PersistentDataVolume) {
            $dataBeforeQacLaunch = Get-QacS22R10ArtifactIdentity -Path $DataImagePath -Kind file
            if ($dataBeforeQacLaunch.Sha256 -ine $ExpectedDataImageSha256.ToLowerInvariant() -or
                $dataBeforeQacLaunch.TotalBytes -ne [int64]$script:Execution.persistentDataVolume.bytes) {
                throw 'Persistent data image changed immediately before QAC launch.'
            }
            $script:Execution.persistentDataVolume.beforeGuestSha256 = $dataBeforeQacLaunch.Sha256
            $script:Execution.persistentDataVolume.beforeGuestBytes = [int64]$dataBeforeQacLaunch.TotalBytes
            Add-ExecutionEvent -Type 'persistent-data-image-prelaunch-identity-verified' -Data @{path=$dataBeforeQacLaunch.Path;sha256=$dataBeforeQacLaunch.Sha256;bytes=$dataBeforeQacLaunch.TotalBytes;guestHadNotRun=$true;checkedBeforeQacOpenedImage=$true}
        }
        $script:QacProcess = New-QacExecutionProcess -Arguments $qacArguments
        $script:Execution.qacCliProcessId = $script:QacProcess.Id
        $script:StdoutTask = $script:QacProcess.StandardOutput.ReadLineAsync()
        $script:StderrTask = $script:QacProcess.StandardError.ReadLineAsync()
        $script:Execution.timings.reservationRequestedAtUtc = $null
        $script:Execution.childProcessId = $null
        $script:Execution.childStartUtc = $null
        Set-ExecutionState -State 'AdmissionWaiting' -Data @{attempt=$attemptNumber;project='guideXOSServer';mode='acceptance';qacCliProcessId=$script:QacProcess.Id}
        $admissionDeadline = [DateTimeOffset]::UtcNow.AddSeconds($AdmissionTimeoutSeconds)
        $cancelSent = $false
        $qmpVerified = $false
        while (-not $script:QacProcess.HasExited) {
            Drain-QacOutput -Process $script:QacProcess -StdoutTask ([ref]$script:StdoutTask) -StderrTask ([ref]$script:StderrTask)
            Read-SerialAvailable
            if ($script:Execution.childProcessId -gt 0 -and -not $qmpVerified) {
                $attempt.childProcessId = $script:Execution.childProcessId
                $attempt.reservationId = $script:Execution.reservationId
                $startUtc = [DateTimeOffset]::Parse([string]$script:Execution.childStartUtc)
                if (-not $script:QmpStartupStopwatch) { $script:QmpStartupStopwatch = [Diagnostics.Stopwatch]::StartNew() }
                $listening = $false
                $listenerProbeCount = 0
                $lastListenerObservation = $null
                $startupDeadline = [DateTimeOffset]::UtcNow.AddSeconds($QmpStartupTimeoutSeconds)
                while ([DateTimeOffset]::UtcNow -lt $startupDeadline -and -not $script:QacProcess.HasExited) {
                    Drain-QacOutput -Process $script:QacProcess -StdoutTask ([ref]$script:StdoutTask) -StderrTask ([ref]$script:StderrTask)
                    Read-SerialAvailable
                    $lastListenerObservation = Test-QacChildAndListener -ProcessId $script:Execution.childProcessId -ParentId $script:QacProcess.Id -QemuPath $qemu -StartUtc $startUtc -Port $port
                    $listenerProbeCount++
                    Add-QmpListenerProbe -Observation $lastListenerObservation -Stage 'startup-poll' -Port $port
                    if ($lastListenerObservation.ActualCommandLine -and -not $script:Execution.qmp.actualChildCommandLine) {
                        $script:Execution.qmp.actualChildCommandLine = [string]$lastListenerObservation.ActualCommandLine
                        $script:Execution.qmp.observedChildProcessIdentity = $lastListenerObservation.ProcessIdentity
                        Add-ExecutionEvent -Type 'qmp-child-launch-identity-observed' -Data @{reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;parentProcessId=$script:QacProcess.Id;processIdentity=$lastListenerObservation.ProcessIdentity;actualCommandLine=$lastListenerObservation.ActualCommandLine;expectedQemuArguments=$script:Execution.qemuArguments}
                    }
                    if ($lastListenerObservation.State -eq 'child-exited-before-qmp') {
                        Add-ExecutionEvent -Type 'qmp-child-exited-before-handshake' -Data @{endpoint=$lastListenerObservation.Endpoint;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;probeCount=$listenerProbeCount}
                        $script:StartupFailure = 'QEMU child exited before its owned QMP listener was established.'
                        $script:StartupFailureStage = 'child-exited-before-listener'
                        break
                    }
                    if ($lastListenerObservation.Failure) {
                        $script:StartupFailure = [string]$lastListenerObservation.Failure
                        $script:StartupFailureStage = 'child-launch-identity'
                        break
                    }
                    $listening = [bool]$lastListenerObservation.Owned
                    if ($listening) { break }
                    Start-Sleep -Milliseconds 100
                }
                if ($script:StartupFailure) {
                    try {
                        Invoke-QacOwnedChildStartupCleanup -Reason $script:StartupFailure -Stage $script:StartupFailureStage
                    } catch {
                        Set-ManifestExecution -Status 'unknown' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId
                        $script:Execution.recoveryRequired = $true
                        Set-ExecutionState -State 'RecoveryRequired' -Data @{reason=$_.Exception.Message;firstFailure=$script:StartupFailure;stage=$script:StartupFailureStage}
                        throw
                    }
                    break
                }
                if ($listening) {
                    $reservation = Get-QacInspectRecord -ReservationId $script:Execution.reservationId
                    if (-not (Test-QacS22R10ReservationIdentity -Reservation $reservation -ExpectedReservationId ([string]$script:Execution.reservationId) -ExpectedProject 'guideXOSServer' -ExpectedMode 'acceptance' -ExpectedState 'Running' -ExpectedChildProcessId ([int]$script:Execution.childProcessId))) {
                        Add-ExecutionEvent -Type 'qmp-preconnect-reservation-rejected' -Data @{reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;observedReservationId=$reservation.id;observedState=$reservation.state;observedChildProcessId=$reservation.processId}
                        throw 'QAC inspect did not confirm the expected active acceptance reservation and child.'
                    }
                    $script:Execution.reservation = $reservation
                    $script:Execution.qmp.status = [string]$lastListenerObservation.State
                    $script:Execution.qmp.ownership = 'verified-by-qac-parent-executable-start-and-listener-pid'
                    Add-ExecutionEvent -Type 'qmp-listener-connection-eligible' -Data @{endpoint=$script:Execution.qmp.endpoint;childProcessId=$script:Execution.childProcessId;qacCliProcessId=$script:QacProcess.Id;reservationId=$script:Execution.reservationId;probeCount=$listenerProbeCount;listenerState=$lastListenerObservation.State;listenerStateReported=$lastListenerObservation.ListenerStateReported;exactOwner=$lastListenerObservation.OwnerMatches;exactAddress=$lastListenerObservation.AddressMatches;connectionEligible=$lastListenerObservation.ConnectionEligible;endpointReady=$lastListenerObservation.EndpointReady}
                    try {
                        $script:QmpClient = Open-QacS22R10QmpClient -Port $port -TranscriptPath $script:QmpTranscriptPath -ConnectTimeoutMilliseconds ($QmpConnectTimeoutSeconds * 1000)
                    } catch {
                        $connectionError = $_.Exception.Message
                        $script:Execution.qmp.lastConnectionError = $connectionError
                        $script:StartupFailure = $connectionError
                        $script:StartupFailureStage = 'connect-or-greeting'
                        if (-not (Get-QacProcessRecord -ProcessId $script:Execution.childProcessId)) {
                            Add-ExecutionEvent -Type 'qmp-child-exited-during-handshake' -Data @{stage='connect-or-greeting';endpoint=$script:Execution.qmp.endpoint;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId}
                        }
                        Add-ExecutionEvent -Type 'qmp-connection-or-greeting-failed' -Data @{stage=$script:StartupFailureStage;endpoint=$script:Execution.qmp.endpoint;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;error=$connectionError;stateChangingCommandSent=$false}
                        try { Invoke-QacOwnedChildStartupCleanup -Reason $connectionError -Stage $script:StartupFailureStage }
                        catch {
                            Set-ManifestExecution -Status 'unknown' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId
                            $script:Execution.recoveryRequired = $true
                            Set-ExecutionState -State 'RecoveryRequired' -Data @{reason=$_.Exception.Message;firstFailure=$connectionError;stage=$script:StartupFailureStage}
                            throw
                        }
                        break
                    }
                    $postConnectObservation = Test-QacChildAndListener -ProcessId $script:Execution.childProcessId -ParentId $script:QacProcess.Id -QemuPath $qemu -StartUtc $startUtc -Port $port
                    Add-QmpListenerProbe -Observation $postConnectObservation -Stage 'post-connect' -Port $port
                    if (-not $postConnectObservation.Owned) {
                        $script:StartupFailure = "QMP listener ownership changed during connection (state=$($postConnectObservation.State), listeners=$($postConnectObservation.ListenerCount))."
                        $script:StartupFailureStage = 'ownership-changed-during-connect'
                        Add-ExecutionEvent -Type 'qmp-listener-ownership-changed' -Data @{stage=$script:StartupFailureStage;endpoint=$script:Execution.qmp.endpoint;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;readinessState=$postConnectObservation.State;observedMatchingEndpointCount=$postConnectObservation.ListenerCount;stateChangingCommandSent=$false}
                        try { Invoke-QacOwnedChildStartupCleanup -Reason $script:StartupFailure -Stage $script:StartupFailureStage }
                        catch {
                            Set-ManifestExecution -Status 'unknown' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId
                            $script:Execution.recoveryRequired = $true
                            Set-ExecutionState -State 'RecoveryRequired' -Data @{reason=$_.Exception.Message;firstFailure=$script:StartupFailure;stage=$script:StartupFailureStage}
                            throw
                        }
                        break
                    }
                    $expectedName = "guideXOS-$($manifest.runId)"
                    try {
                        $qmpIdentity = Initialize-QacS22R10QmpClient -Client $script:QmpClient -ExpectedName $expectedName
                    } catch {
                        $handshakeError = $_.Exception.Message
                        $script:Execution.qmp.lastConnectionError = $handshakeError
                        $script:StartupFailure = $handshakeError
                        $script:StartupFailureStage = 'capabilities-or-instance-identity'
                        if (-not (Get-QacProcessRecord -ProcessId $script:Execution.childProcessId)) {
                            Add-ExecutionEvent -Type 'qmp-child-exited-during-handshake' -Data @{stage='capabilities-or-identity';endpoint=$script:Execution.qmp.endpoint;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId}
                        }
                        Add-ExecutionEvent -Type 'qmp-capabilities-or-identity-failed' -Data @{stage=$script:StartupFailureStage;endpoint=$script:Execution.qmp.endpoint;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;error=$handshakeError;stateChangingCommandSent=$false}
                        try { Invoke-QacOwnedChildStartupCleanup -Reason $handshakeError -Stage $script:StartupFailureStage }
                        catch {
                            Set-ManifestExecution -Status 'unknown' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId
                            $script:Execution.recoveryRequired = $true
                            Set-ExecutionState -State 'RecoveryRequired' -Data @{reason=$_.Exception.Message;firstFailure=$handshakeError;stage=$script:StartupFailureStage}
                            throw
                        }
                        break
                    }
                    if ($qmpIdentity.Status -notin @('prelaunch','paused')) {
                        $script:StartupFailure = "QEMU was not paused before QMP identity verification (status=$($qmpIdentity.Status))."
                        $script:StartupFailureStage = 'paused-state-verification'
                        $script:Execution.qmp.lastConnectionError = $script:StartupFailure
                        Add-ExecutionEvent -Type 'qmp-paused-state-rejected' -Data @{endpoint=$script:Execution.qmp.endpoint;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;observedStatus=$qmpIdentity.Status;stateChangingCommandSent=$false}
                        try { Invoke-QacOwnedChildStartupCleanup -Reason $script:StartupFailure -Stage $script:StartupFailureStage }
                        catch {
                            Set-ManifestExecution -Status 'unknown' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId
                            $script:Execution.recoveryRequired = $true
                            Set-ExecutionState -State 'RecoveryRequired' -Data @{reason=$_.Exception.Message;firstFailure=$script:StartupFailure;stage=$script:StartupFailureStage}
                            throw
                        }
                        break
                    }
                    $script:Execution.qmp.greeting = $script:QmpClient.Greeting
                    $script:Execution.qmp.identity = $qmpIdentity
                    $script:Execution.qmp.status = 'identity-verified-paused'
                    $script:Execution.qmp.endpointReady = $true
                    $script:Execution.qmp.protocolReadiness = 'greeting-capabilities-instance-name-and-paused-status-verified'
                    $script:CurrentStage = 'qmp-continuation'
                    Add-ExecutionEvent -Type 'qmp-identity-verified' -Data @{endpoint=$script:Execution.qmp.endpoint;greeting=$script:QmpClient.Greeting.QMP;instanceName=$qmpIdentity.Name;status=$qmpIdentity.Status;childProcessId=$script:Execution.childProcessId;reservationId=$script:Execution.reservationId;protocolReadiness=$script:Execution.qmp.protocolReadiness}
                    if ($script:QacProcess.HasExited) { throw 'QAC owner process exited before continuation; no state-changing command was sent.' }
                    $reservationBeforeContinuation = Get-QacInspectRecord -ReservationId $script:Execution.reservationId
                    if (-not (Test-QacS22R10ReservationIdentity -Reservation $reservationBeforeContinuation -ExpectedReservationId ([string]$script:Execution.reservationId) -ExpectedProject 'guideXOSServer' -ExpectedMode 'acceptance' -ExpectedState 'Running' -ExpectedChildProcessId ([int]$script:Execution.childProcessId))) {
                        throw 'QAC reservation or child ownership changed before continuation; no state-changing command was sent.'
                    }
                    $listenerBeforeContinuation = Test-QacChildAndListener -ProcessId $script:Execution.childProcessId -ParentId $script:QacProcess.Id -QemuPath $qemu -StartUtc $startUtc -Port $port
                    Add-QmpListenerProbe -Observation $listenerBeforeContinuation -Stage 'immediately-before-continuation' -Port $port
                    if (-not $listenerBeforeContinuation.Owned) {
                        $script:StartupFailure = "QMP listener ownership changed before continuation (state=$($listenerBeforeContinuation.State), listeners=$($listenerBeforeContinuation.ListenerCount))."
                        $script:StartupFailureStage = 'ownership-changed-before-continuation'
                        Add-ExecutionEvent -Type 'qmp-listener-ownership-changed' -Data @{stage=$script:StartupFailureStage;endpoint=$script:Execution.qmp.endpoint;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;readinessState=$listenerBeforeContinuation.State;observedMatchingEndpointCount=$listenerBeforeContinuation.ListenerCount;stateChangingCommandSent=$false}
                        try { Invoke-QacOwnedChildStartupCleanup -Reason $script:StartupFailure -Stage $script:StartupFailureStage }
                        catch {
                            Set-ManifestExecution -Status 'unknown' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId
                            $script:Execution.recoveryRequired = $true
                            Set-ExecutionState -State 'RecoveryRequired' -Data @{reason=$_.Exception.Message;firstFailure=$script:StartupFailure;stage=$script:StartupFailureStage}
                            throw
                        }
                        break
                    }
                    $continuationAuthorized = Test-QacS22R10ContinuationAuthorization -QacOwnerAlive (-not $script:QacProcess.HasExited) -ReservationValid $true -ListenerOwned ([bool]$listenerBeforeContinuation.Owned) -QmpNegotiated ($null -ne $script:QmpClient.Greeting -and $null -ne $qmpIdentity) -QmpStatus ([string]$qmpIdentity.Status)
                    if (-not $continuationAuthorized) { throw 'QMP continuation authorization gate failed; no state-changing command was sent.' }
                    Add-ExecutionEvent -Type 'qmp-continuation-authorized' -Data @{endpoint=$script:Execution.qmp.endpoint;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId}
                    Add-ExecutionEvent -Type 'qmp-cont-issued' -Data @{endpoint=$script:Execution.qmp.endpoint;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;monotonicElapsedMilliseconds=$script:QmpStartupStopwatch.Elapsed.TotalMilliseconds}
                    [void](Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'cont')
                    $continued = Invoke-QacS22R10Qmp -Client $script:QmpClient -Execute 'query-status'
                    if (-not $continued.running) { throw 'QEMU did not enter its running state after the verified QMP cont request.' }
                    $script:Execution.qmp.status = 'running-owned'
                    Set-ExecutionState -State 'QemuRunning' -Data @{reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;qmpEndpoint=$script:Execution.qmp.endpoint}
                    $qmpVerified = $true
                    if ($script:Recovery8PageFaultPilot) {
                        $script:Recovery8ArmDeadlineUtc = [DateTimeOffset]::UtcNow.AddSeconds(90)
                        Add-ExecutionEvent -Type 'recovery8-page-fault-arm-window-started' -Data @{armDeadlineUtc=$script:Recovery8ArmDeadlineUtc.ToString('O');terminalObservationSeconds=$script:Recovery8ObservationSeconds}
                    }
                    $script:CurrentStage = 'guest-interaction-loop'
                    $script:CurrentOperation = $null
                    Write-Host "QAC accepted run $($manifest.runId): reservation $($script:Execution.reservationId), QEMU PID $($script:Execution.childProcessId), QMP $($script:Execution.qmp.endpoint)."
                    Write-Host "QEMU is running from the private ESP. QMP screenshots and keys can be sent from this prompt; type help for commands."
                }
                if (-not $qmpVerified -and -not $script:QacProcess.HasExited -and -not $script:StartupFailure) {
                    $script:Execution.qmp.status = 'startup-timeout-or-unowned'
                    $script:Execution.qmp.ownership = 'unverified'
                    $lastState = if ($null -ne $lastListenerObservation) { [string]$lastListenerObservation.State } else { 'no-probe-result' }
                    $lastCount = if ($null -ne $lastListenerObservation) { [int]$lastListenerObservation.ListenerCount } else { 0 }
                    $script:StartupFailure = 'QMP listener was not proven to belong to the QAC child before startup deadline.'
                    $script:StartupFailureStage = 'listener-startup-deadline'
                    Add-ExecutionEvent -Type 'qmp-listener-startup-deadline' -Data @{endpoint=$script:Execution.qmp.endpoint;reservationId=$script:Execution.reservationId;childProcessId=$script:Execution.childProcessId;startupTimeoutSeconds=$QmpStartupTimeoutSeconds;probeCount=$listenerProbeCount;elapsedMilliseconds=if($script:QmpStartupStopwatch){[Math]::Round($script:QmpStartupStopwatch.Elapsed.TotalMilliseconds,3)}else{$null};lastObservedState=$lastState;lastListenerCount=$lastCount;discoveryQueryStatus=if($lastListenerObservation){$lastListenerObservation.DiscoveryQueryStatus}else{$null};queryError=if($lastListenerObservation){$lastListenerObservation.QueryError}else{$null};lastConnectionError=$script:Execution.qmp.lastConnectionError}
                    try { Invoke-QacOwnedChildStartupCleanup -Reason $script:StartupFailure -Stage $script:StartupFailureStage }
                    catch {
                        Set-ManifestExecution -Status 'unknown' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId
                        $script:Execution.recoveryRequired = $true
                        Set-ExecutionState -State 'RecoveryRequired' -Data @{reason=$_.Exception.Message;firstFailure=$script:StartupFailure;stage=$script:StartupFailureStage;lastObservedState=$lastState;probeCount=$listenerProbeCount}
                        throw
                    }
                    break
                }
            }
            if ($script:Execution.childProcessId -eq 0) {
                $cancelDue = $false
                $cancelReason = $null
                if ($CancelFilePath -and (Test-Path -LiteralPath $CancelFilePath -PathType Leaf)) { $cancelDue=$true; $cancelReason='operator cancellation file' }
                elseif ([DateTimeOffset]::UtcNow -ge $admissionDeadline) { $cancelDue=$true; $cancelReason='bounded admission timeout' }
                if ($cancelDue -and -not $cancelSent -and $script:Execution.reservationId) {
                    $pending = Get-QacInspectRecord -ReservationId $script:Execution.reservationId
                    if (Test-QacS22R10QueuedCancellationNeeded -ReservationState ([string]$pending.state) -CancellationRequested $true) {
                        $cancelResult = Invoke-QacCliText -Arguments @('cancel',[string]$script:Execution.reservationId) -TimeoutSeconds 15
                        [IO.File]::WriteAllText((Join-Path $script:OutputPath 'qac-queued-cancel.json'),$cancelResult.Stdout + $cancelResult.Stderr,(New-Object Text.UTF8Encoding($false)))
                        if ($cancelResult.ExitCode -ne 0) { throw 'QAC could not cancel the queued reservation; its conservative owner process remains active.' }
                        Add-ExecutionEvent -Type 'queued-cancellation-requested' -Data @{reservationId=$script:Execution.reservationId;reason=$cancelReason}
                        $cancelSent = $true
                    } elseif ($pending.state -eq 'Granted') {
                        $script:Execution.timings.reservationGrantedAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
                        Set-ExecutionState -State 'AdmittedOrLaunching' -Data @{reservationId=$script:Execution.reservationId}
                    }
                } elseif ($cancelDue -and -not $script:Execution.reservationId -and -not $script:QacProcess.HasExited) {
                    Set-ManifestExecution -Status 'unknown'
                    $script:Execution.recoveryRequired = $true
                    Set-ExecutionState -State 'RecoveryRequired' -Data @{reason='Admission wait expired before QAC returned a reservation identity; owner state is uncertain.'}
                    throw 'QAC admission did not return a reservation identity within the bounded wait; no QEMU command was started and the workspace is retained for recovery.'
                }
            }
            if ($script:QmpClient -and $qmpVerified) {
                Read-SerialAvailable
                Drain-QacOutput -Process $script:QacProcess -StdoutTask ([ref]$script:StdoutTask) -StderrTask ([ref]$script:StderrTask)
                if ($script:Recovery8PageFaultPilot -and $script:Execution.guestResult -eq 'INCOMPLETE') {
                    $faultResultLines = @($script:SerialLines | Where-Object { $_ -match '^\[RECOVERY8-PF-RESULT\]' })
                    if ($faultResultLines.Count -gt 0) {
                        $faultLine = [string]$faultResultLines[$faultResultLines.Count - 1]
                        $cr2Match = [regex]::Match($faultLine,'(?i)\bcr2=(0x[0-9a-f]{16})\b')
                        $guardBase = [string]$script:Execution.recovery8Qualification.guardBase
                        $cr2MatchesGuard = $cr2Match.Success -and $guardBase -and
                            $cr2Match.Groups[1].Value.Equals($guardBase,[StringComparison]::OrdinalIgnoreCase)
                        $frameAndPolicyPass = $faultLine -match '(?i)\bpass=1\b' -and
                            $faultLine -match '(?i)\bvector=14\b' -and
                            $faultLine -match '(?i)\bist4_frame=1\b' -and
                            $faultLine -match '(?i)\brsp_match=1\b' -and
                            $faultLine -match '(?i)\bselectors_match=1\b' -and
                            $faultLine -match '(?i)\berror=0x0{1,16}(?:\s|$)' -and
                            $faultLine -match '(?i)\bterminal=1\b' -and
                            $faultLine -match '(?i)\bcleanup=none\b'
                        if ($frameAndPolicyPass -and $cr2MatchesGuard) {
                            $pilotReason = 'CPU-delivered vector 14 matched the active guard, IST4 frame range, saved CPL0 RSP, kernel selectors, zero not-present read error code, and terminal policy.'
                            $cleanupClassification = 'QMP_CONTROLLED_AFTER_EXPECTED_TERMINAL_GUARD_FAULT'
                            $pilotPassed = $true
                        } else {
                            $pilotReason = 'Terminal page-fault marker did not satisfy the RECOVERY8 guard/IST4/frame contract: ' + $faultLine
                            $cleanupClassification = 'QMP_CONTROLLED_AFTER_PAGE_FAULT_CONTRACT_FAILURE'
                            $pilotPassed = $false
                        }
                        if (Complete-Recovery8PageFaultPilot -Passed $pilotPassed -Reason $pilotReason -CleanupClassification $cleanupClassification -ObservedLine $faultLine) {
                            $smokeCompleted = $true
                            break
                        }
                    } elseif ($script:Recovery8FaultDeadlineUtc -and [DateTimeOffset]::UtcNow -ge $script:Recovery8FaultDeadlineUtc) {
                        if (Complete-Recovery8PageFaultPilot -Passed $false -Reason 'The bounded observation window expired after the guard trigger without a terminal #PF result marker.' -CleanupClassification 'QMP_CONTROLLED_AFTER_TERMINAL_MARKER_TIMEOUT') {
                            $smokeCompleted = $true
                            break
                        }
                    } elseif (-not $script:Recovery8FaultDeadlineUtc -and $script:Recovery8ArmDeadlineUtc -and [DateTimeOffset]::UtcNow -ge $script:Recovery8ArmDeadlineUtc) {
                        if (Complete-Recovery8PageFaultPilot -Passed $false -Reason 'The bounded arm window expired before the diagnostic guard trigger was observed.' -CleanupClassification 'QMP_CONTROLLED_AFTER_TRIGGER_TIMEOUT') {
                            $smokeCompleted = $true
                            break
                        }
                    }
                }
                if ($script:RuntimeDeadlineUtc -and [DateTimeOffset]::UtcNow -ge $script:RuntimeDeadlineUtc -and $script:Execution.guestResult -eq 'INCOMPLETE') {
                    $script:Execution.guestResult = 'FAIL'
                    $script:Execution.guestResultReason = 'Configured guest runtime deadline expired.'
                    $script:Execution.timings.guestCompletionOrFailureAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
                    Add-ExecutionEvent -Type 'guest-runtime-timeout' -Data @{deadlineUtc=$script:RuntimeDeadlineUtc.ToString('O')}
                    Set-ExecutionState -State 'GuestEvaluationComplete' -Data @{guestResult='FAIL';reason=$script:Execution.guestResultReason}
                    if (-not $script:RuntimeShutdownSent) {
                        if (Invoke-GuestOperatorCommand 'shutdown') { $smokeCompleted = $true; break }
                        $script:RuntimeShutdownSent = $true
                    }
                }
                if (-not $script:QacProcess.HasExited) {
                    if (-not (Get-QacProcessRecord -ProcessId $script:Execution.childProcessId)) {
                        if ($script:Execution.guestResult -eq 'INCOMPLETE') {
                            $script:Execution.guestResult = 'FAIL'
                            $script:Execution.guestResultReason = 'QEMU child exited before guest evaluation was completed.'
                            $script:Execution.timings.guestCompletionOrFailureAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
                            Add-ExecutionEvent -Type 'unexpected-early-qemu-exit' -Data @{childProcessId=$script:Execution.childProcessId}
                        }
                        Close-QacS22R10QmpClient -Client $script:QmpClient
                        $script:QmpClient = $null
                        break
                    }
                    if (-not $script:ConsoleInputTask) { $script:ConsoleInputTask = [Console]::In.ReadLineAsync() }
                    if ($script:ConsoleInputTask.IsCompleted) {
                        $operatorLine = $script:ConsoleInputTask.GetAwaiter().GetResult()
                        $script:ConsoleInputTask = $null
                        if ($null -eq $operatorLine) { throw 'Interactive input ended while QEMU was active; QAC ownership and the workspace remain protected.' }
                        if ([string]::IsNullOrWhiteSpace($operatorLine)) {
                            $script:CurrentStage = 'guest-interaction-loop'
                            $script:CurrentOperation = 'ignored-empty-console-line'
                            if (-not $script:EmptyConsoleLineLogged) {
                                Add-ExecutionEvent -Type 'empty-console-line-ignored' -Data @{stage=$script:CurrentStage}
                                $script:EmptyConsoleLineLogged = $true
                            }
                            continue
                        }
                        $operatorCommandCompleted = $false
                        try {
                            $operatorCommandCompleted = Invoke-GuestOperatorCommand -Text $operatorLine
                        } catch {
                            if (Test-QacS22R10OperatorInputException -Exception $_.Exception) {
                                Add-ExecutionEvent -Type 'operator-command-rejected' -Data @{command=$operatorLine;reason=$_.Exception.Message}
                                Write-Host "Command rejected: $($_.Exception.Message) The QAC session remains active."
                                continue
                            }
                            throw
                        }
                        if ($operatorCommandCompleted) { $smokeCompleted = $true; break }
                    }
                }
            }
            Start-Sleep -Milliseconds 100
        }

        Complete-QacAttempt -Process $script:QacProcess
        if ($script:Execution.reservationId) {
            try {
                $finalReservation = Get-QacInspectRecord -ReservationId $script:Execution.reservationId
                $script:Execution.finalReservation = $finalReservation
                $launchedChild = $script:Execution.childProcessId -gt 0
                if ($launchedChild) {
                    $script:Execution.reservationReleaseVerified = Test-QacS22R10ReservationIdentity -Reservation $finalReservation -ExpectedReservationId ([string]$script:Execution.reservationId) -ExpectedProject 'guideXOSServer' -ExpectedMode 'acceptance' -ExpectedState 'Released' -ExpectedChildProcessId ([int]$script:Execution.childProcessId)
                    if (-not $script:Execution.reservationReleaseVerified) { throw 'QAC inspect did not confirm the exact Released acceptance reservation and child identity.' }
                    if (-not $script:Execution.qacCliReleaseReported) { throw 'QAC inspect says Released but qac run did not report verified release.' }
                } else {
                    if ([string]$finalReservation.id -cne [string]$script:Execution.reservationId) { throw 'QAC inspect returned a different childless reservation identity.' }
                    $script:Execution.reservationReleaseVerified = $finalReservation.state -in @('Cancelled','Expired','Failed','Released')
                    if (-not $script:Execution.reservationReleaseVerified) { throw "Childless QAC reservation ended in unexpected state '$($finalReservation.state)'." }
                    $script:Execution.cancelledBeforeLaunch = $finalReservation.state -eq 'Cancelled'
                }
                $script:Execution.timings.qacReleaseVerifiedAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
                $script:Execution.childExitVerified = $launchedChild
                if ($script:Execution.childProcessId -gt 0) {
                    $samePid = Get-QacProcessRecord -ProcessId $script:Execution.childProcessId
                    $sameIdentity = $false
                    if ($samePid) {
                        $expectedChildStart = [DateTimeOffset]::Parse([string]$script:Execution.childStartUtc)
                        $sameIdentity = Test-QacS22R10DirectChildIdentity -ProcessRecord $samePid -ExpectedPid $script:Execution.childProcessId -ExpectedParentPid $script:QacProcess.Id -ExpectedExecutable $qemu -ExpectedStartUtc $expectedChildStart
                    }
                    if ($sameIdentity) {
                        throw 'QAC reported release while the exact child PID/start identity is still alive.'
                    }
                }
                if ($script:Execution.childProcessId -gt 0) {
                    Set-ManifestExecution -Status 'released' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId -ChildExitVerified $true
                    $script:Execution.cleanupEligible = Test-QacS22R10CleanupEligible -ReservationState $finalReservation.state -ChildWasLaunched $true -ChildExitVerified $true -ReservationReleaseVerified $true
                } else {
                    Set-ManifestExecution -Status 'not-started' -ReservationId $script:Execution.reservationId
                    $script:Execution.cleanupEligible = Test-QacS22R10CleanupEligible -ReservationState $finalReservation.state -ChildWasLaunched $false -ChildExitVerified $false -ReservationReleaseVerified $true
                }
                Add-ExecutionEvent -Type 'qac-release-verified' -Data @{reservationId=$script:Execution.reservationId;state=$finalReservation.state;childExitVerified=$script:Execution.childExitVerified}
                Set-ExecutionState -State 'ExecutionReleased' -Data @{reservationId=$script:Execution.reservationId;guestResult=$script:Execution.guestResult}
            } catch {
                $script:Execution.recoveryRequired = $true
                Set-ManifestExecution -Status 'unknown' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId
                Set-ExecutionState -State 'RecoveryRequired' -Data @{reason=$_.Exception.Message}
                throw
            }
        } else {
            Set-ManifestExecution -Status 'not-started'
            $script:Execution.cleanupEligible = $true
        }

        $attemptOutput = ''
        if (Test-Path -LiteralPath $script:QacLogPath) {
            $allOutput = [IO.File]::ReadAllText($script:QacLogPath)
            if ($attemptLogOffset -lt $allOutput.Length) { $attemptOutput = $allOutput.Substring([int]$attemptLogOffset) }
        }
        $attempt.childExitVerified = [bool]$script:Execution.childExitVerified
        $attempt.reservationReleased = [bool]$script:Execution.reservationReleaseVerified
        $attempt.guestProgressObserved = [bool]$script:Execution.timings.firstGuestProgressAtUtc
        if (-not $qmpVerified -and (Test-QacS22R10RetryablePortCollision -Output $attemptOutput -ChildExitVerified ([bool]$script:Execution.childExitVerified) -ReservationReleased ([bool]$script:Execution.reservationReleaseVerified) -GuestProgressObserved ([bool]$attempt.guestProgressObserved)) -and $attemptNumber -lt $MaxQmpPortAttempts) {
            $attempt.result = 'verified-qmp-bind-collision-retried-before-guest-execution'
            Add-ExecutionEvent -Type 'qmp-port-collision-retry' -Data @{attempt=$attemptNumber;port=$port;nextAttempt=$attemptNumber+1}
            $attempt.reservationId = $script:Execution.reservationId
            $attempt.childProcessId = $script:Execution.childProcessId
            continue
        }
        if (-not $qmpVerified -and $script:Execution.childProcessId -gt 0 -and -not $script:StartupFailure) { throw 'QEMU exited before an owned QMP endpoint was established.' }
        break
    }

    if ($script:Execution.reservationReleaseVerified -and $script:Execution.childProcessId -gt 0) {
        if ($PersistentDataVolume) {
            $dataAfterQac = Get-QacS22R10ArtifactIdentity -Path $DataImagePath -Kind file
            if ($dataAfterQac.TotalBytes -ne [int64]$script:Execution.persistentDataVolume.bytes) {
                throw 'Persistent data image size changed during QAC execution.'
            }
            $script:Execution.persistentDataVolume.afterQacSha256 = $dataAfterQac.Sha256
            $script:Execution.persistentDataVolume.afterQacBytes = [int64]$dataAfterQac.TotalBytes
            $script:Execution.persistentDataVolume.afterQacAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
            Add-ExecutionEvent -Type 'persistent-data-image-after-qac-identity-recorded' -Data @{path=$dataAfterQac.Path;sha256=$dataAfterQac.Sha256;bytes=$dataAfterQac.TotalBytes;reservationReleased=$true}
        }
        Read-SerialAvailable
        $script:Execution.guestAssessment = Get-QacS22R10GuestResult -ObservedSerialLines $script:SerialLines.ToArray()
        if ($script:Execution.guestResult -eq 'INCOMPLETE') {
            $script:Execution.guestResult = [string]$script:Execution.guestAssessment.Result
            $script:Execution.guestResultReason = [string]$script:Execution.guestAssessment.Reason
        }
        if ($script:Execution.guestResult -eq 'FAIL' -and -not $script:Execution.timings.guestCompletionOrFailureAtUtc) { $script:Execution.timings.guestCompletionOrFailureAtUtc = [DateTimeOffset]::UtcNow.ToString('O') }
        if ($script:StartupFailure) {
            $script:Execution.guestResult = 'INCOMPLETE'
            $script:Execution.guestResultReason = [string]$script:StartupFailure
            Set-ExecutionState -State 'FailedWithRetainedEvidence' -Data @{integrationLifecycle='released-after-startup-failure';guestResult=$script:Execution.guestResult;stage=$script:StartupFailureStage;reason=$script:StartupFailure}
        } else {
            Set-ExecutionState -State 'Completed' -Data @{integrationLifecycle='released';guestResult=$script:Execution.guestResult}
        }
    } elseif ($script:Execution.cancelledBeforeLaunch) {
        Set-ExecutionState -State 'FailedWithRetainedEvidence' -Data @{reason='QAC reservation was cancelled while queued; no QEMU child launched.'}
    } elseif ($script:Execution.state -notin @('RecoveryRequired')) {
        Set-ExecutionState -State 'FailedWithRetainedEvidence' -Data @{reason='QAC managed execution did not reach verified child exit and release.'}
    }

    foreach ($artifact in @($manifest.artifacts)) {
        $identity = Get-QacS22R10ArtifactIdentity -Path ([string]$artifact.sourcePath) -Kind ([string]$artifact.kind)
        $before = $canonicalIdentitiesBefore[[string]$artifact.name]
        if ($identity.Sha256 -ne [string]$before.sha256) { throw "Canonical artifact '$($artifact.name)' changed during execution." }
    }
    $script:Execution.canonicalArtifactsUnchangedAfterRun = $true
    $finalStatus = Invoke-QacCliText -Arguments @('status') -TimeoutSeconds 15
    [IO.File]::WriteAllText((Join-Path $script:OutputPath 'qac-final-status.txt'),$finalStatus.Stdout + $finalStatus.Stderr,(New-Object Text.UTF8Encoding($false)))
    if ($finalStatus.ExitCode -ne 0) { throw 'Final QAC coordinator status could not be verified.' }
    $script:Execution.finalQacStatus = $finalStatus.Stdout.Trim()
    $script:Execution.timings.qacReleaseVerifiedAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
    $script:Execution.completedAtUtc = [DateTimeOffset]::UtcNow.ToString('O')
    Write-ExecutionRecord
    if ($script:Execution.reservationReleaseVerified -and -not $script:StartupFailure) {
        Set-ExecutionState -State 'Completed' -Data @{integrationLifecycle='verified';guestResult=$script:Execution.guestResult;guestResultReason=$script:Execution.guestResultReason}
    }
    Write-Host "Run workspace: $($script:Validated.Workspace)"
    Write-Host "Integration lifecycle: $($script:Execution.state); guest product result: $($script:Execution.guestResult)."
    Write-Host "QAC reservation: $($script:Execution.reservationId); QEMU child: $($script:Execution.childProcessId); exit: $($script:Execution.qemuExitCode); release verified: $($script:Execution.reservationReleaseVerified)."
    Write-Host "Workspace retained. Guarded cleanup eligibility: $($script:Execution.cleanupEligible)."
    if ($script:Execution.cancelledBeforeLaunch) { exit 130 }
    if ($script:StartupFailure -or -not $script:Execution.reservationReleaseVerified -or $script:Execution.recoveryRequired) { exit 1 }
    exit 0
} catch {
    $message = $_.Exception.Message
    $failureDetails = [ordered]@{
        timestampUtc = [DateTimeOffset]::UtcNow.ToString('O')
        stage = if ($script:CurrentStage) { [string]$script:CurrentStage } else { 'unknown' }
        operation = if ($script:CurrentOperation) { [string]$script:CurrentOperation } else { $null }
        exceptionType = $_.Exception.GetType().FullName
        message = $message
        scriptName = if ($_.InvocationInfo) { [string]$_.InvocationInfo.ScriptName } else { $null }
        lineNumber = if ($_.InvocationInfo) { [int]$_.InvocationInfo.ScriptLineNumber } else { $null }
    }
    if ($script:Execution) {
        $script:Execution.failure = $message
        $script:Execution.failureDetails = $failureDetails
        if ($script:Execution.childProcessId -gt 0 -and -not $script:Execution.reservationReleaseVerified) {
            $script:Execution.recoveryRequired = $true
            if ($script:ManifestPath -and (Test-Path -LiteralPath $script:ManifestPath)) { Set-ManifestExecution -Status 'unknown' -ReservationId $script:Execution.reservationId -ChildProcessId $script:Execution.childProcessId }
            Set-ExecutionState -State 'RecoveryRequired' -Data @{reason=$message;stage=$failureDetails.stage;operation=$failureDetails.operation;exceptionType=$failureDetails.exceptionType;lineNumber=$failureDetails.lineNumber}
        } elseif ($script:ManifestPath -and (Test-Path -LiteralPath $script:ManifestPath) -and $script:Execution.reservationReleaseVerified) {
            Set-ExecutionState -State 'FailedWithRetainedEvidence' -Data @{reason=$message;stage=$failureDetails.stage;operation=$failureDetails.operation;exceptionType=$failureDetails.exceptionType;lineNumber=$failureDetails.lineNumber}
        }
        if ($script:ExecutionPath -and (Test-Path -LiteralPath $script:ExecutionPath)) { Write-ExecutionRecord }
        Write-Error ("QAC3C3 UEFI runner failed at stage '{0}' operation '{1}': {2} ({3}, line {4})." -f $failureDetails.stage,$failureDetails.operation,$message,$failureDetails.exceptionType,$failureDetails.lineNumber)
        if ($script:Execution.recoveryRequired) { Write-Error 'QAC ownership or QMP identity is uncertain; the private workspace is retained and must not be cleaned.' }
    } else {
        Write-Error ("QAC3C3 UEFI runner failed at stage '{0}': {1} ({2}, line {3})." -f $failureDetails.stage,$message,$failureDetails.exceptionType,$failureDetails.lineNumber)
    }
    exit 1
} finally {
    Close-QacS22R10QmpClient -Client $script:QmpClient
}
