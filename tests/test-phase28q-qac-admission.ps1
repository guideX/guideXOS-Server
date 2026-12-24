[CmdletBinding()]
param([switch]$FixtureOnly)

$ErrorActionPreference = 'Stop'
$script:AssertionCount = 0

class Phase30BFakeQemuProcess {
    [int]$Id
    [bool]$HasExited
    [int]$ExitCode
    [object]$StartInfo
    [bool]$WasStarted
    [bool]$FailStart
    Phase30BFakeQemuProcess([int]$id, [object]$startInfo, [bool]$failStart) {
        $this.Id = $id
        $this.StartInfo = $startInfo
        $this.FailStart = $failStart
        $this.ExitCode = 0
        $this.HasExited = $false
        $this.WasStarted = $false
    }
    [bool]Start() {
        if ($this.FailStart) { throw [System.ComponentModel.Win32Exception]::new(2) }
        $this.WasStarted = $true
        return $true
    }
    [bool]WaitForExit([int]$milliseconds) { return $this.HasExited }
    [void]WaitForExit() { }
    [void]Dispose() { }
}

function Assert-Phase28Q {
    param([bool]$Condition, [string]$Message)
    $script:AssertionCount++
    if (-not $Condition) { throw "ASSERTION FAILED: $Message" }
}

function New-Phase28QFakeReservation {
    param([string]$State = 'Granted', [bool]$Retained = $true, [switch]$ForeignOwner)
    $process = [Diagnostics.Process]::GetCurrentProcess()
    try { $started = $process.StartTime.ToUniversalTime().ToString('o') } finally { $process.Dispose() }
    $ownerPid = if ($ForeignOwner) { $PID + 9000 } else { $PID }
    return [pscustomobject]@{
        id = 'phase28q-' + [guid]::NewGuid().ToString('N')
        project = 'DeveloperStudio'
        owner = "$(if ($env:USERNAME) { $env:USERNAME } else { 'test-user' }) (PID $ownerPid)"
        mode = 'acceptance'
        state = $State
        requestedAtUtc = [DateTime]::UtcNow.ToString('o')
        grantedAtUtc = $(if ($State -eq 'Granted') { [DateTime]::UtcNow.ToString('o') } else { $null })
        queuePosition = 0
        processId = $null
        processStartTimeUtc = $null
        processIdentity = $null
        durationSeconds = 0
        reason = $null
        degraded = $false
        ownerProcessStartedAtUtc = $started
        ownerLiveness = 'Verified'
        retainReservationOnChildExit = $Retained
    }
}

function New-Phase28QFakeFixture {
    param([string]$RequestMode = 'grant')
    $fixture = @{
        Reservation = $null
        RequestMode = $RequestMode
        RequestCount = 0
        ProcessFactoryCalls = 0
        ProcessStarts = 0
        PrepareCount = 0
        RegisterCount = 0
        FinishCount = 0
        ReleaseCount = 0
        CancelCount = 0
        FailStart = $false
        FinishFailure = $false
        LoseResponseAfterCreate = $false
        CancelState = $null
        CancelOnWait = $false
        NextPid = 31000
        Log = @()
    }
    $transport = {
        param($request)
        $command = [string]$request.command
        $fixture.Log += $command
        switch -CaseSensitive ($command.ToLowerInvariant()) {
            'list' {
                $active = @()
                if ($fixture.Reservation -and [string]$fixture.Reservation.state -notin @('Released', 'Cancelled', 'Expired', 'Failed')) {
                    $active = @($fixture.Reservation)
                }
                return [pscustomobject]@{ version = 1; success = $true; code = 'Ok'; message = 'list'; stateVersion = 7; snapshot = [pscustomobject]@{ reservations = $active }; reservation = $null }
            }
            'request' {
                $fixture.RequestCount++
                if ($fixture.RequestMode -eq 'deny') { return [pscustomobject]@{ version = 1; success = $false; code = 'Denied'; message = 'fixture denial'; stateVersion = 8; reservation = $null } }
                if ($fixture.RequestMode -eq 'ambiguous-no-grant') { throw 'fixture admission response lost before a reservation was observed' }
                $state = if ($fixture.RequestMode -eq 'queued') { 'Waiting' } else { 'Granted' }
                $fixture.Reservation = New-Phase28QFakeReservation -State $state -Retained ([bool]$request.retainReservationOnChildExit)
                if ($fixture.LoseResponseAfterCreate -or $fixture.RequestMode -eq 'ambiguous-after-grant') {
                    throw 'fixture late admission response was lost after grant'
                }
                return [pscustomobject]@{ version = 1; success = $true; code = 'Ok'; message = 'requested'; stateVersion = 8; reservation = $fixture.Reservation }
            }
            'wait' {
                if ($fixture.CancelOnWait -and $fixture.CancelState) { $fixture.CancelState.CancelRequested = $true }
                if ($fixture.RequestMode -eq 'grant-on-wait') { $fixture.Reservation.state = 'Granted' }
                return [pscustomobject]@{ version = 1; success = $true; code = 'Ok'; message = 'wait'; stateVersion = 9; reservation = $fixture.Reservation }
            }
            'get' {
                if (-not $fixture.Reservation -or [string]$request.reservationId -cne [string]$fixture.Reservation.id) {
                    return [pscustomobject]@{ version = 1; success = $false; code = 'NotFound'; message = 'not found'; stateVersion = 9; reservation = $null }
                }
                return [pscustomobject]@{ version = 1; success = $true; code = 'Ok'; message = 'get'; stateVersion = 9; reservation = $fixture.Reservation }
            }
            'cancel' {
                $fixture.CancelCount++
                $fixture.Reservation.state = 'Cancelled'
                return [pscustomobject]@{ version = 1; success = $true; code = 'Ok'; message = 'cancelled'; stateVersion = 10; reservation = $fixture.Reservation }
            }
            'preparelaunch' {
                $fixture.PrepareCount++
                if ([string]$fixture.Reservation.state -ne 'Granted') { return [pscustomobject]@{ version = 1; success = $false; code = 'InvalidState'; message = 'not granted'; stateVersion = 10; reservation = $fixture.Reservation } }
                $fixture.Reservation.state = 'Starting'
                return [pscustomobject]@{ version = 1; success = $true; code = 'Ok'; message = 'prepared'; stateVersion = 11; reservation = $fixture.Reservation }
            }
            'registerchild' {
                $fixture.RegisterCount++
                $fixture.Reservation.state = 'Running'
                $fixture.Reservation.processId = [int]$request.childProcessId
                $fixture.Reservation.processIdentity = "fake-qemu:$($request.childProcessId)"
                return [pscustomobject]@{ version = 1; success = $true; code = 'Ok'; message = 'registered'; stateVersion = 12; reservation = $fixture.Reservation }
            }
            'finishchild' {
                $fixture.FinishCount++
                if ($fixture.FinishFailure) { return [pscustomobject]@{ version = 1; success = $false; code = 'InvalidState'; message = 'fixture cleanup failure'; stateVersion = 12; reservation = $fixture.Reservation } }
                $fixture.Reservation.state = 'Granted'
                $fixture.Reservation.processId = $null
                $fixture.Reservation.processStartTimeUtc = $null
                $fixture.Reservation.processIdentity = $null
                return [pscustomobject]@{ version = 1; success = $true; code = 'Ok'; message = 'finished'; stateVersion = 13; reservation = $fixture.Reservation }
            }
            'release' {
                $fixture.ReleaseCount++
                if ([string]$fixture.Reservation.state -ne 'Granted' -or $null -ne $fixture.Reservation.processId) {
                    return [pscustomobject]@{ version = 1; success = $false; code = 'InvalidState'; message = 'unsafe release'; stateVersion = 13; reservation = $fixture.Reservation }
                }
                $fixture.Reservation.state = 'Released'
                return [pscustomobject]@{ version = 1; success = $true; code = 'Ok'; message = 'released'; stateVersion = 14; reservation = $fixture.Reservation }
            }
            'abortlaunch' {
                $fixture.Reservation.state = 'Failed'
                return [pscustomobject]@{ version = 1; success = $true; code = 'Ok'; message = 'aborted'; stateVersion = 13; reservation = $fixture.Reservation }
            }
            default { throw "Unexpected fake QAC request: $command" }
        }
    }.GetNewClosure()
    $factory = {
        param($startInfo)
        $fixture.ProcessFactoryCalls++
        $fixture.NextPid++
        $process = [Phase30BFakeQemuProcess]::new($fixture.NextPid, $startInfo, [bool]$fixture.FailStart)
        $fixture.LastProcess = $process
        return $process
    }.GetNewClosure()
    Set-QacRetainedSessionTestTransport -Transport $transport
    Set-QacRetainedSessionTestProcessFactory -Factory $factory
    return $fixture
}

function New-TestFakeQemuPath {
    param([string]$Root)
    $path = Join-Path $Root 'qemu-system-x86_64.exe'
    [IO.File]::WriteAllText($path, 'fake QEMU process factory fixture')
    return $path
}

if ($FixtureOnly) { return }

$repoRoot = Split-Path -Parent $PSScriptRoot
$modulePath = Join-Path $repoRoot 'scripts\DeveloperStudio.QacRetainedSession.psm1'
Import-Module $modulePath -Global -Force
$fixtureRoot = Join-Path ([IO.Path]::GetTempPath()) ('phase28q-qac-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixtureRoot | Out-Null
$qemuFixture = New-TestFakeQemuPath -Root $fixtureRoot

try {
    $launcherText = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'scripts\smoke-compiler-bootstrap.ps1')
    Assert-Phase28Q ($launcherText.Contains('Start-QacOwnedQemuChild')) 'The real Phase28Q boot path delegates child creation to the authenticated QAC owner helper.'
    Assert-Phase28Q ($launcherText.Contains('New-QacDeveloperStudioSession') -and $launcherText.Contains('QacRetainedSessionId')) 'Phase28Q acquires or validates retained ownership without requiring the optional legacy switch.'

    $bootstrapPath = Join-Path $repoRoot 'scripts\smoke-compiler-bootstrap.ps1'
    $fixture = New-Phase28QFakeFixture -RequestMode 'deny'
    $entrypointDenied = $false
    try {
        & $bootstrapPath -Phase28QOnly -BootCount 1 -QacAdmissionTimeoutSeconds 10 `
            -EvidenceOutputDirectory (Join-Path $fixtureRoot 'actual-entrypoint-denied') *>&1 | Out-Null
    } catch { $entrypointDenied = $_.Exception.Message -like '*QAC admission denied*' }
    Assert-Phase28Q ($entrypointDenied -and $fixture.RequestCount -eq 1 -and $fixture.ProcessFactoryCalls -eq 0) 'The actual Phase28Q bootstrap entrypoint rejects denied QAC admission before its managed child path.'

    $fixture = New-Phase28QFakeFixture
    $staleEntrypointSession = New-QacDeveloperStudioSession -Retained
    $fixture.Reservation.owner = "foreign-owner (PID $($PID + 9001))"
    $staleEntrypointRejected = $false
    try {
        & $bootstrapPath -Phase28QOnly -BootCount 1 -QacAdmissionTimeoutSeconds 10 `
            -QacRetainedSessionId $staleEntrypointSession.id `
            -EvidenceOutputDirectory (Join-Path $fixtureRoot 'actual-entrypoint-stale') *>&1 | Out-Null
    } catch { $staleEntrypointRejected = $_.Exception.Message -like '*ownership rejected*' }
    Assert-Phase28Q ($staleEntrypointRejected -and $fixture.ProcessFactoryCalls -eq 0 -and $fixture.PrepareCount -eq 0) 'The actual Phase28Q bootstrap entrypoint rejects stale retained ownership before launch authorization.'

    $fixture = New-Phase28QFakeFixture -RequestMode 'deny'
    $denied = $false
    try { New-QacDeveloperStudioSession -Retained | Out-Null } catch { $denied = $_.Exception.Message -like '*denied*' }
    Assert-Phase28Q ($denied -and $fixture.RequestCount -eq 1 -and $fixture.ProcessFactoryCalls -eq 0) 'Denied admission fails before any fake QEMU process creation.'

    $fixture = New-Phase28QFakeFixture
    Set-QacRetainedSessionTestTransport -Transport { throw 'fixture coordinator unavailable' }
    $unavailable = $false
    try { New-QacDeveloperStudioSession -Retained | Out-Null } catch { $unavailable = $true }
    Assert-Phase28Q ($unavailable -and $fixture.ProcessFactoryCalls -eq 0) 'Unavailable QAC fails closed before child creation.'

    $fixture = New-Phase28QFakeFixture -RequestMode 'ambiguous-no-grant'
    $ambiguous = $false
    try { New-QacDeveloperStudioSession -Retained | Out-Null } catch { $ambiguous = $_.Exception.Message -like '*unresolved*' }
    Assert-Phase28Q ($ambiguous -and $fixture.RequestCount -eq 1 -and $fixture.ProcessFactoryCalls -eq 0) 'Ambiguous admission stays unresolved and never creates a second request or child.'

    $fixture = New-Phase28QFakeFixture -RequestMode 'ambiguous-after-grant'
    $reconciled = New-QacDeveloperStudioSession -Retained
    Assert-Phase28Q ($reconciled.id -eq $fixture.Reservation.id -and $fixture.RequestCount -eq 1) 'A late v1 admission response is reconciled by exact current-owner identity with no retry.'

    $fixture = New-Phase28QFakeFixture
    $reservation = New-QacDeveloperStudioSession -Retained
    $fixture.Reservation.owner = "other-user (PID $($PID + 9000))"
    $staleRejected = $false
    try { Start-QacOwnedQemuChild -ReservationId $reservation.id -Retained $true -QemuExecutable $qemuFixture -QmpPort 43210 | Out-Null } catch { $staleRejected = $_.Exception.Message -like '*ownership rejected*' }
    Assert-Phase28Q ($staleRejected -and $fixture.ProcessFactoryCalls -eq 0 -and $fixture.PrepareCount -eq 0) 'Forged or stale ownership is rejected before QAC launch authorization and QEMU creation.'

    $fixture = New-Phase28QFakeFixture
    $reservation = New-QacDeveloperStudioSession -Retained
    $child = Start-QacOwnedQemuChild -ReservationId $reservation.id -Retained $true -QemuExecutable $qemuFixture -QmpPort 43210
    Assert-Phase28Q ($fixture.ProcessFactoryCalls -eq 1 -and $fixture.LastProcess.WasStarted -and $fixture.PrepareCount -eq 1 -and $fixture.RegisterCount -eq 1 -and $fixture.Reservation.state -eq 'Running') 'Valid retained ownership prepares and registers exactly one fake direct QEMU child.'
    $child.Process.HasExited = $true
    $completion = Complete-QacOwnedQemuChild -ReservationId $reservation.id -Retained $true -Process $child.Process
    Assert-Phase28Q ($completion.Confirmed -and $fixture.Reservation.state -eq 'Granted' -and $fixture.ReleaseCount -eq 0) 'Normal child cleanup finishes the child while retaining the parent session.'

    $fixture = New-Phase28QFakeFixture -RequestMode 'queued'
    $cancelState = @{ CancelRequested = $false }
    $fixture.CancelState = $cancelState
    $fixture.CancelOnWait = $true
    $cancelled = $false
    try { New-QacDeveloperStudioSession -Retained -CancellationState $cancelState | Out-Null } catch { $cancelled = $_.Exception.Message -like '*cancelled*' }
    Assert-Phase28Q ($cancelled -and $fixture.CancelCount -eq 1 -and $fixture.ProcessFactoryCalls -eq 0) 'Cancellation during queued admission is confirmed before launch.'

    $fixture = New-Phase28QFakeFixture
    $reservation = New-QacDeveloperStudioSession -Retained
    $fixture.FailStart = $true
    $startFailed = $false
    try { Start-QacOwnedQemuChild -ReservationId $reservation.id -Retained $true -QemuExecutable $qemuFixture -QmpPort 43210 | Out-Null } catch { $startFailed = $_.Exception.Message -like '*QEMU start failed*' }
    Assert-Phase28Q ($startFailed -and $fixture.Reservation.state -eq 'Failed' -and $fixture.Log -contains 'abortLaunch' -and -not $fixture.LastProcess.WasStarted) 'A proven child startup failure records abortLaunch and creates no QEMU child.'

    $fixture = New-Phase28QFakeFixture
    $reservation = New-QacDeveloperStudioSession -Retained
    $fixture.FinishFailure = $true
    $child = Start-QacOwnedQemuChild -ReservationId $reservation.id -Retained $true -QemuExecutable $qemuFixture -QmpPort 43210
    $child.Process.HasExited = $true
    $completion = Complete-QacOwnedQemuChild -ReservationId $reservation.id -Retained $true -Process $child.Process
    $releaseBlocked = $false
    try { Release-QacOwnedReservation -ReservationId $reservation.id -Retained $true -AllowGranted | Out-Null } catch { $releaseBlocked = $true }
    Assert-Phase28Q (-not $completion.Confirmed -and $releaseBlocked -and $fixture.ReleaseCount -eq 0) 'Cleanup uncertainty blocks release and preserves QAC ownership.'

    $moduleSource = Get-Content -Raw -LiteralPath $modulePath
    Assert-Phase28Q ($moduleSource -notmatch '\.Kill\s*\(' -and $moduleSource -notmatch 'Stop-Process') 'QAC ownership helpers never kill or stop foreign processes.'
    Write-Host "phase28q_qac_admission_assertions=$script:AssertionCount PASS"
} finally {
    Clear-QacRetainedSessionTestTransport
    Remove-Item -LiteralPath $fixtureRoot -Recurse -Force -ErrorAction SilentlyContinue
}
