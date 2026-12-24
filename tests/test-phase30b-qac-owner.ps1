$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'test-phase28q-qac-admission.ps1') -FixtureOnly

$script:Phase30BAssertions = 0
function Assert-Phase30B {
    param([bool]$Condition, [string]$Message)
    $script:Phase30BAssertions++
    if (-not $Condition) { throw "ASSERTION FAILED: $Message" }
}

$repoRoot = Split-Path -Parent $PSScriptRoot
$modulePath = Join-Path $repoRoot 'scripts\DeveloperStudio.QacRetainedSession.psm1'
Import-Module $modulePath -Global -Force
$fixtureRoot = Join-Path ([IO.Path]::GetTempPath()) ('phase30b-qac-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixtureRoot | Out-Null
$qemuFixture = New-TestFakeQemuPath -Root $fixtureRoot

function New-Phase30BRunAttempt {
    param($Fixture, [int]$FailAt = 0, [int]$CancelAfter = 0, [bool]$Compete = $false, [int]$NonzeroExitAt = 0)
    $runner = {
        param($AttemptNumber, $ReservationId, $EvidenceRoot, $CancellationState)
        if ($Compete -and $AttemptNumber -eq 1) {
            $competingAdmissionRejected = $false
            try { New-QacDeveloperStudioSession -Retained | Out-Null } catch { $competingAdmissionRejected = $_.Exception.Message -like '*refusing a second admission request*' }
            if (-not $competingAdmissionRejected) { throw 'A competing managed launcher was not denied by the active owner process.' }
        }
        $child = Start-QacOwnedQemuChild -ReservationId $ReservationId -Retained $true `
            -QemuExecutable $qemuFixture -QemuArguments @('-fake-attempt', [string]$AttemptNumber) -QmpPort 43211
        $child.Process.HasExited = $true
        $child.Process.ExitCode = if ($NonzeroExitAt -eq $AttemptNumber) { 17 } else { 0 }
        $completed = Complete-QacOwnedQemuChild -ReservationId $ReservationId -Retained $true -Process $child.Process
        $path = Join-Path $EvidenceRoot ('attempt-{0:d2}' -f [int]$AttemptNumber)
        New-Item -ItemType Directory -Force -Path $path | Out-Null
        [IO.File]::WriteAllText((Join-Path $path 'boot1.serial.log'), 'DEVELOPER_STUDIO_PHASE28Q_PASS')
        if (-not $completed.Confirmed) {
            return [pscustomobject]@{ Passed = $false; MarkerObserved = $true; EvidencePath = $path; FailureKind = 'GuestCleanupFailure'; Detail = 'finishChild was not confirmed.' }
        }
        if ($CancelAfter -eq $AttemptNumber) { $CancellationState.CancelRequested = $true }
        $passed = $AttemptNumber -ne $FailAt -and $child.Process.ExitCode -eq 0
        return [pscustomobject]@{
            Passed = $passed
            MarkerObserved = $true
            EvidencePath = $path
            FailureKind = $(if ($passed) { '' } else { 'GuestQualificationFailure' })
            Detail = $(if ($passed) { 'Fake Phase28Q marker accepted.' } elseif ($child.Process.ExitCode -ne 0) { "Fake QEMU exited with code $($child.Process.ExitCode) at attempt $AttemptNumber." } else { "Injected qualification failure at attempt $AttemptNumber." })
        }
    }.GetNewClosure()
    return $runner
}

try {
    $launcherText = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'scripts\Invoke-DeveloperStudioPhase30BOwner.ps1')
    Assert-Phase30B ($launcherText.Contains('Invoke-QacPhase30BSequence') -and $launcherText.Contains('smoke-compiler-bootstrap.ps1')) 'The tracked Phase30B entrypoint invokes the shared sequence and the established Phase28Q qualification entrypoint.'

    $fixture = New-Phase28QFakeFixture
    $attempt = New-Phase30BRunAttempt -Fixture $fixture -Compete $true
    $summaryRoot = Join-Path $fixtureRoot 'success'
    $summary = Invoke-QacPhase30BSequence -RunAttempt $attempt -AdmissionTimeoutSeconds 10 -EvidenceRoot $summaryRoot
    $attemptPaths = @($summary.Attempts | ForEach-Object { [string]$_.EvidencePath })
    $summaryFile = Join-Path $summaryRoot 'phase30b-owner-summary.json'
    Assert-Phase30B ($summary.Outcome -eq 'FullAcceptance' -and $summary.AcceptedBoots -eq 5 -and $summary.Attempts.Count -eq 5) 'Five independent attempts produce full hosted acceptance only after all markers pass.'
    Assert-Phase30B ($fixture.RequestCount -eq 1 -and $fixture.PrepareCount -eq 5 -and $fixture.RegisterCount -eq 5 -and $fixture.FinishCount -eq 5 -and $fixture.ReleaseCount -eq 1) 'One retained owner is held across five boots with no reacquisition and one terminal release.'
    Assert-Phase30B ($attemptPaths.Count -eq 5 -and (@($attemptPaths | Sort-Object -Unique).Count -eq 5) -and (Test-Path -LiteralPath $summaryFile)) 'Every boot has separate evidence and the ownership summary is persisted.'
    Assert-Phase30B ($fixture.Log -notcontains 'request' -or $fixture.RequestCount -eq 1) 'A competing managed launch cannot create a second reservation while the owner holds the lane.'

    foreach ($failureAttempt in @(1, 3, 5)) {
        $fixture = New-Phase28QFakeFixture
        $attempt = New-Phase30BRunAttempt -Fixture $fixture -FailAt $failureAttempt
        $summary = Invoke-QacPhase30BSequence -RunAttempt $attempt -AdmissionTimeoutSeconds 10 `
            -EvidenceRoot (Join-Path $fixtureRoot ("failure-{0}" -f $failureAttempt))
        Assert-Phase30B ($summary.Outcome -eq 'GuestQualificationFailure' -and $summary.Attempts.Count -eq $failureAttempt -and
            $summary.AcceptedBoots -eq ($failureAttempt - 1) -and $fixture.ReleaseCount -eq 1) "Failure at attempt $failureAttempt preserves prior evidence, aborts later boots, and releases after verified cleanup."
    }

    $fixture = New-Phase28QFakeFixture
    $attempt = New-Phase30BRunAttempt -Fixture $fixture -NonzeroExitAt 2
    $summary = Invoke-QacPhase30BSequence -RunAttempt $attempt -AdmissionTimeoutSeconds 10 -EvidenceRoot (Join-Path $fixtureRoot 'nonzero-exit')
    Assert-Phase30B ($summary.Outcome -eq 'GuestQualificationFailure' -and $summary.Attempts.Count -eq 2 -and
        $summary.AcceptedBoots -eq 1 -and $fixture.FinishCount -eq 2 -and $fixture.ReleaseCount -eq 1) 'A nonzero child exit aborts later attempts after registered cleanup and receives one safe terminal release.'

    $fixture = New-Phase28QFakeFixture
    $attempt = {
        param($number, $id, $root, $cancel)
        $fixture.Reservation.owner = "foreign-owner (PID $($PID + 10000))"
        Start-QacOwnedQemuChild -ReservationId $id -Retained $true -QemuExecutable $qemuFixture -QmpPort 43212 | Out-Null
    }.GetNewClosure()
    $summary = Invoke-QacPhase30BSequence -RunAttempt $attempt -AdmissionTimeoutSeconds 10 -EvidenceRoot (Join-Path $fixtureRoot 'stale-owner')
    Assert-Phase30B ($summary.Outcome -eq 'AmbiguousReservation' -and $summary.SessionRelease -eq 'Unresolved' -and
        $fixture.ProcessFactoryCalls -eq 0 -and $fixture.PrepareCount -eq 0 -and $fixture.ReleaseCount -eq 0) 'Stale ownership prevents child creation and withholds release when reservation identity cannot be verified.'

    $fixture = New-Phase28QFakeFixture
    $attempt = New-Phase30BRunAttempt -Fixture $fixture -CancelAfter 2
    $summary = Invoke-QacPhase30BSequence -RunAttempt $attempt -AdmissionTimeoutSeconds 10 -EvidenceRoot (Join-Path $fixtureRoot 'cancel')
    Assert-Phase30B ($summary.Outcome -eq 'Cancelled' -and $summary.AcceptedBoots -eq 2 -and $summary.Attempts.Count -eq 2 -and $fixture.ReleaseCount -eq 1) 'Cancellation between attempts stops the sequence after cleanup and releases the owner once.'

    $fixture = New-Phase28QFakeFixture -RequestMode 'ambiguous-no-grant'
    $attemptCalls = 0
    $attempt = { param($number, $id, $root, $cancel); $script:attemptCalls++ }.GetNewClosure()
    $summary = Invoke-QacPhase30BSequence -RunAttempt $attempt -AdmissionTimeoutSeconds 10 -EvidenceRoot (Join-Path $fixtureRoot 'ambiguous')
    Assert-Phase30B ($summary.Outcome -eq 'AmbiguousReservation' -and $summary.Attempts.Count -eq 0 -and $fixture.RequestCount -eq 1 -and $fixture.ProcessFactoryCalls -eq 0) 'Ambiguous admission prevents every guest launch and never sends a duplicate request.'

    $fixture = New-Phase28QFakeFixture
    $attempt = {
        param($number, $id, $root, $cancel)
        $fixture.Reservation.state = 'Failed'
        return [pscustomobject]@{ Passed = $false; MarkerObserved = $false; EvidencePath = ''; FailureKind = 'GuestLaunchFailure'; Detail = 'Injected failed child startup with abortLaunch confirmed.' }
    }.GetNewClosure()
    $summary = Invoke-QacPhase30BSequence -RunAttempt $attempt -AdmissionTimeoutSeconds 10 -EvidenceRoot (Join-Path $fixtureRoot 'launch-failure')
    Assert-Phase30B ($summary.Outcome -eq 'GuestLaunchFailure' -and $summary.Attempts.Count -eq 1 -and $summary.SessionRelease -eq 'Failed') 'A confirmed pre-child launch failure is distinct from admission and cleanup failure.'

    $fixture = New-Phase28QFakeFixture -RequestMode 'ambiguous-after-grant'
    $fixture.LoseResponseAfterCreate = $true
    $attempt = New-Phase30BRunAttempt -Fixture $fixture
    $summary = Invoke-QacPhase30BSequence -RunAttempt $attempt -AdmissionTimeoutSeconds 10 -EvidenceRoot (Join-Path $fixtureRoot 'late-response')
    Assert-Phase30B ($summary.Outcome -eq 'FullAcceptance' -and $fixture.RequestCount -eq 1 -and $fixture.PrepareCount -eq 5) 'A late v1 admission response is reconciled by owner identity before the same retained session runs five attempts.'

    $fixture = New-Phase28QFakeFixture
    $fixture.FinishFailure = $true
    $attempt = New-Phase30BRunAttempt -Fixture $fixture
    $summary = Invoke-QacPhase30BSequence -RunAttempt $attempt -AdmissionTimeoutSeconds 10 -EvidenceRoot (Join-Path $fixtureRoot 'cleanup-failure')
    Assert-Phase30B ($summary.Outcome -eq 'GuestCleanupFailure' -and $summary.SessionRelease -eq 'Unresolved' -and $fixture.ReleaseCount -eq 0) 'Cleanup failure prevents unsafe release and leaves the QAC lane held for recovery.'

    $moduleSource = Get-Content -Raw -LiteralPath $modulePath
    Assert-Phase30B ($moduleSource.Contains("'finishChild'") -and $moduleSource.Contains("command = 'release'")) 'The owner has separate child-finish and final-session-release boundaries.'
    Write-Host "phase30b_qac_owner_assertions=$script:Phase30BAssertions PASS"
} finally {
    Clear-QacRetainedSessionTestTransport
    Remove-Item -LiteralPath $fixtureRoot -Recurse -Force -ErrorAction SilentlyContinue
}
