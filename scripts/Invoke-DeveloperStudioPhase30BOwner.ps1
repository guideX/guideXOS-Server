[CmdletBinding()]
param(
    [ValidateRange(1, 86400)][int]$QacAdmissionTimeoutSeconds = 1800,
    [ValidateRange(30, 3600)][int]$GuestTimeoutSeconds = 360,
    [string]$EvidenceRoot = ''
)

$ErrorActionPreference = 'Stop'
$modulePath = Join-Path $PSScriptRoot 'DeveloperStudio.QacRetainedSession.psm1'
$bootstrapPath = Join-Path $PSScriptRoot 'smoke-compiler-bootstrap.ps1'
if (-not (Test-Path -LiteralPath $modulePath -PathType Leaf)) { throw "QAC retained-session module is missing: $modulePath" }
if (-not (Test-Path -LiteralPath $bootstrapPath -PathType Leaf)) { throw "Phase28Q qualification entrypoint is missing: $bootstrapPath" }

$loadedModule = Get-Module -Name 'DeveloperStudio.QacRetainedSession' | Select-Object -First 1
if ($loadedModule) {
    if ([IO.Path]::GetFullPath($loadedModule.Path) -cne [IO.Path]::GetFullPath($modulePath)) {
        throw "Phase30B found a different QAC retained-session module already loaded: $($loadedModule.Path)"
    }
} else { Import-Module $modulePath }
if ([string]::IsNullOrWhiteSpace($EvidenceRoot)) {
    $stamp = [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfffZ')
    $EvidenceRoot = Join-Path ([IO.Path]::GetTempPath()) ("DeveloperStudio-Phase30B-{0}-{1}" -f $stamp, [guid]::NewGuid().ToString('N'))
}
$EvidenceRoot = [IO.Path]::GetFullPath($EvidenceRoot)
New-Item -ItemType Directory -Force -Path $EvidenceRoot | Out-Null

$cancellationState = @{ CancelRequested = $false }
$cancelCallback = {
    param($sender, $eventArgs)
    $eventArgs.Cancel = $true
    $cancellationState.CancelRequested = $true
}.GetNewClosure()
$cancelHandler = [ConsoleCancelEventHandler]$cancelCallback
[Console]::add_CancelKeyPress($cancelHandler)

$runAttempt = {
    param($AttemptNumber, $ReservationId, $AttemptRoot, $OwnerCancellationState)
    $attemptDirectory = Join-Path $AttemptRoot ('attempt-{0:d2}' -f [int]$AttemptNumber)
    $bootEvidenceDirectory = Join-Path $attemptDirectory 'boot-evidence'
    New-Item -ItemType Directory -Force -Path $attemptDirectory, $bootEvidenceDirectory | Out-Null
    $outputPath = Join-Path $attemptDirectory 'qualification-output.log'
    $output = @()
    $detail = ''
    try {
        if ($OwnerCancellationState.CancelRequested) {
            return [pscustomobject]@{ Passed = $false; MarkerObserved = $false; EvidencePath = $attemptDirectory; FailureKind = 'Cancelled'; Detail = 'Cancellation observed before starting the guest attempt.' }
        }
        $output = @(& $bootstrapPath -Phase28QOnly -BootCount 1 -TimeoutSeconds $GuestTimeoutSeconds `
            -QacAdmissionTimeoutSeconds $QacAdmissionTimeoutSeconds -QacRetainedSessionId $ReservationId `
            -EvidenceOutputDirectory $bootEvidenceDirectory *>&1)
        $marker = 'DEVELOPER_STUDIO_PHASE28Q_PASS'
        $serialPath = Join-Path $bootEvidenceDirectory 'boot1.serial.log'
        $markerObserved = (Test-Path -LiteralPath $serialPath -PathType Leaf) -and
            ([IO.File]::ReadAllText($serialPath).Contains($marker))
        $detail = if ($markerObserved) { 'Phase28Q marker and launcher acceptance checks passed.' } else { 'The expected Phase28Q marker is absent from this attempt evidence.' }
        $outputText = @($output | ForEach-Object { $_.ToString() }) -join [Environment]::NewLine
        [IO.File]::WriteAllText($outputPath, $outputText, (New-Object Text.UTF8Encoding($false)))
        return [pscustomobject]@{
            Passed = [bool]$markerObserved
            MarkerObserved = [bool]$markerObserved
            EvidencePath = $attemptDirectory
            FailureKind = $(if ($markerObserved) { '' } else { 'GuestQualificationFailure' })
            Detail = $detail
        }
    } catch {
        $message = $_.Exception.Message
        try {
            $current = Get-QacOwnedReservation -ReservationId $ReservationId -Retained $true
            if ([string]$current.state -eq 'Failed' -and $null -eq $current.processId -and
                $message -match 'QEMU start failed|launch authorization') {
                $failureKind = 'GuestLaunchFailure'
            } elseif ([string]$current.state -ne 'Granted' -or $null -ne $current.processId) {
                $failureKind = 'GuestCleanupFailure'
            } elseif ($message -match 'QEMU start failed|QEMU executable is unavailable|launch authorization') {
                $failureKind = 'GuestLaunchFailure'
            } else {
                $failureKind = 'GuestQualificationFailure'
            }
        } catch { $failureKind = 'GuestCleanupFailure' }
        $outputText = @($output | ForEach-Object { $_.ToString() }) -join [Environment]::NewLine
        if ($outputText) { [IO.File]::WriteAllText($outputPath, $outputText, (New-Object Text.UTF8Encoding($false))) }
        [IO.File]::AppendAllText($outputPath, ("`r`nFAILURE {0}: {1}`r`n" -f $failureKind, $message), (New-Object Text.UTF8Encoding($false)))
        return [pscustomobject]@{ Passed = $false; MarkerObserved = $false; EvidencePath = $attemptDirectory; FailureKind = $failureKind; Detail = $message }
    }
}.GetNewClosure()

try {
    $summary = Invoke-QacPhase30BSequence -RunAttempt $runAttempt `
        -AdmissionTimeoutSeconds $QacAdmissionTimeoutSeconds -EvidenceRoot $EvidenceRoot `
        -CancellationState $cancellationState
} finally {
    [Console]::remove_CancelKeyPress($cancelHandler)
}

Write-Host ("Phase30B owner result: outcome={0} accepted={1}/5 reservation={2} release={3} evidence={4}" -f
    $summary.Outcome, $summary.AcceptedBoots, $summary.ReservationId, $summary.SessionRelease, $EvidenceRoot)
if ([string]$summary.Outcome -ne 'FullAcceptance') {
    throw "Phase30B retained-session qualification ended as $($summary.Outcome) after $($summary.AcceptedBoots)/5 accepted boots. Evidence: $EvidenceRoot"
}
return $summary
