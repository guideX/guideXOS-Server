Set-StrictMode -Version Latest

$script:QacPipeName = 'guidexos-qac-v1'
$script:QacProtocolVersion = 1
$script:QacTestTransport = $null
$script:QacTestProcessFactory = $null

function Set-QacRetainedSessionTestTransport {
    [CmdletBinding()]
    param([Parameter(Mandatory = $true)][scriptblock]$Transport)
    $script:QacTestTransport = $Transport
}

function Clear-QacRetainedSessionTestTransport {
    [CmdletBinding()]
    param()
    $script:QacTestTransport = $null
    $script:QacTestProcessFactory = $null
}

function Set-QacRetainedSessionTestProcessFactory {
    [CmdletBinding()]
    param([Parameter(Mandatory = $true)][scriptblock]$Factory)
    $script:QacTestProcessFactory = $Factory
}

function Invoke-QacRetainedIpc {
    [CmdletBinding()]
    param([Parameter(Mandatory = $true)][hashtable]$Request)

    $Request.version = $script:QacProtocolVersion
    if ($script:QacTestTransport) {
        return & $script:QacTestTransport $Request
    }

    $json = ConvertTo-Json -InputObject $Request -Compress -Depth 12
    $requestBytes = [Text.Encoding]::UTF8.GetByteCount($json)
    if ($requestBytes -gt 8192) { throw 'QAC request exceeds the protocol size limit.' }

    $pipe = New-Object IO.Pipes.NamedPipeClientStream('.', $script:QacPipeName, [IO.Pipes.PipeDirection]::InOut)
    $reader = $null
    $writer = $null
    try {
        $pipe.Connect(3500)
        $pipe.ReadTimeout = 5000
        $pipe.WriteTimeout = 5000
        $writer = New-Object IO.StreamWriter($pipe, (New-Object Text.UTF8Encoding($false)), 1024, $true)
        $writer.NewLine = "`n"
        $writer.AutoFlush = $true
        $reader = New-Object IO.StreamReader($pipe, (New-Object Text.UTF8Encoding($false, $true)), $false, 1024, $true)
        $writer.WriteLine($json)
        $responseLine = $reader.ReadLine()
        if ([string]::IsNullOrWhiteSpace($responseLine)) { throw 'QAC coordinator closed the pipe without a response.' }
        $response = ConvertFrom-Json -InputObject $responseLine -ErrorAction Stop
        if ($null -eq $response -or [int]$response.version -ne $script:QacProtocolVersion) {
            throw 'QAC coordinator returned an unsupported or empty protocol response.'
        }
        return $response
    } finally {
        if ($reader) { $reader.Dispose() }
        if ($writer) { $writer.Dispose() }
        $pipe.Dispose()
    }
}

function Get-QacCurrentOwnerIdentity {
    $process = [Diagnostics.Process]::GetCurrentProcess()
    try {
        return [pscustomobject]@{
            ProcessId = [int]$process.Id
            StartedAtUtc = $process.StartTime.ToUniversalTime()
        }
    } finally {
        $process.Dispose()
    }
}

function Test-QacReservationCallerIdentity {
    param([Parameter(Mandatory = $true)]$Reservation)
    $ownerIdentity = Get-QacCurrentOwnerIdentity
    $ownerText = [string]$Reservation.owner
    $pidMatch = [regex]::Match($ownerText, '\(PID\s+(\d+)\)', [Text.RegularExpressions.RegexOptions]::IgnoreCase)
    if (-not $pidMatch.Success -or [int]$pidMatch.Groups[1].Value -ne $ownerIdentity.ProcessId) { return $false }
    if ([string]$Reservation.project -cne 'DeveloperStudio' -or [string]$Reservation.mode -cne 'acceptance') { return $false }
    if ($null -eq $Reservation.ownerProcessStartedAtUtc -or [string]$Reservation.ownerLiveness -cne 'Verified') { return $false }
    try {
        $reportedStart = [DateTimeOffset]::Parse([string]$Reservation.ownerProcessStartedAtUtc).UtcDateTime
        if ([Math]::Abs(($reportedStart - $ownerIdentity.StartedAtUtc).TotalMilliseconds) -gt 1500) { return $false }
    } catch { return $false }
    return $true
}

function Test-QacReservationOwner {
    param(
        [Parameter(Mandatory = $true)]$Reservation,
        [Parameter(Mandatory = $true)][bool]$Retained
    )
    return (Test-QacReservationCallerIdentity -Reservation $Reservation) -and
        ([bool]$Reservation.retainReservationOnChildExit -eq $Retained)
}

function Assert-QacReservationOwner {
    param(
        [Parameter(Mandatory = $true)]$Reservation,
        [Parameter(Mandatory = $true)][bool]$Retained,
        [Parameter(Mandatory = $true)][string]$Context
    )
    if (-not (Test-QacReservationOwner -Reservation $Reservation -Retained $Retained)) {
        throw "QAC ownership rejected during ${Context}: reservation owner, project, mode, process start, or retained-session flag does not match this launcher."
    }
}

function Get-QacReservationResponseValue {
    param([Parameter(Mandatory = $true)]$Response)
    if (-not [bool]$Response.success) {
        throw "QAC $($Response.code): $($Response.message)"
    }
    if ($null -eq $Response.reservation) { throw 'QAC returned success without a reservation record.' }
    return $Response.reservation
}

function Get-QacMatchingOwnerReservations {
    param([Parameter(Mandatory = $true)][bool]$Retained, [switch]$AnyRetention)

    $response = Invoke-QacRetainedIpc -Request @{ command = 'list' }
    if (-not [bool]$response.success) { throw "QAC $($response.code): $($response.message)" }
    $ownerIdentity = Get-QacCurrentOwnerIdentity
    $reservations = @()
    if ($null -ne $response.snapshot -and $null -ne $response.snapshot.reservations) {
        foreach ($item in @($response.snapshot.reservations)) {
            $ownerText = [string]$item.owner
            $pidMatch = [regex]::Match($ownerText, '\(PID\s+(\d+)\)', [Text.RegularExpressions.RegexOptions]::IgnoreCase)
            if (-not $pidMatch.Success -or [int]$pidMatch.Groups[1].Value -ne $ownerIdentity.ProcessId) { continue }
            if ([string]$item.project -cne 'DeveloperStudio' -or [string]$item.mode -cne 'acceptance') { continue }
            if ($AnyRetention) {
                if (-not (Test-QacReservationCallerIdentity -Reservation $item)) { continue }
            } else {
                if ([bool]$item.retainReservationOnChildExit -ne $Retained) { continue }
                if (-not (Test-QacReservationOwner -Reservation $item -Retained $Retained)) { continue }
            }
            $reservations += $item
        }
    }
    return ,$reservations
}

function Get-QacOwnedReservation {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][ValidateNotNullOrEmpty()][string]$ReservationId,
        [Parameter(Mandatory = $true)][bool]$Retained
    )

    $response = Invoke-QacRetainedIpc -Request @{ command = 'get'; reservationId = $ReservationId }
    $reservation = Get-QacReservationResponseValue -Response $response
    if ([string]$reservation.id -cne $ReservationId) { throw 'QAC returned a different reservation ID.' }
    Assert-QacReservationOwner -Reservation $reservation -Retained $Retained -Context 'reservation lookup'
    return $reservation
}

function Invoke-QacReservationWait {
    param(
        [Parameter(Mandatory = $true)]$Reservation,
        [Parameter(Mandatory = $true)][bool]$Retained,
        [Parameter(Mandatory = $true)][DateTime]$DeadlineUtc,
        [Parameter(Mandatory = $true)][hashtable]$CancellationState
    )

    $current = $Reservation
    $version = if ($Reservation.PSObject.Properties['_observedVersion']) { [long]$Reservation._observedVersion } else { 0 }
    while ([string]$current.state -in @('Waiting', 'Blocked')) {
        if ($CancellationState.CancelRequested) {
            $cancelResponse = Invoke-QacRetainedIpc -Request @{ command = 'cancel'; reservationId = [string]$current.id }
            if ([bool]$cancelResponse.success -and [string]$cancelResponse.reservation.state -eq 'Cancelled') {
                throw 'QAC admission was cancelled before launch.'
            }
            $current = Get-QacOwnedReservation -ReservationId ([string]$current.id) -Retained $Retained
            if ([string]$current.state -eq 'Granted') {
                Release-QacOwnedReservation -ReservationId ([string]$current.id) -Retained $Retained -AllowGranted $true | Out-Null
            }
            throw 'QAC admission cancellation could not be confirmed; launch remains blocked.'
        }
        if ([DateTime]::UtcNow -ge $DeadlineUtc) {
            $cancelResponse = Invoke-QacRetainedIpc -Request @{ command = 'cancel'; reservationId = [string]$current.id }
            if ([bool]$cancelResponse.success -and [string]$cancelResponse.reservation.state -eq 'Cancelled') {
                throw 'QAC admission timed out and the queued reservation was cancelled.'
            }
            $current = Get-QacOwnedReservation -ReservationId ([string]$current.id) -Retained $Retained
            if ([string]$current.state -eq 'Granted') {
                Release-QacOwnedReservation -ReservationId ([string]$current.id) -Retained $Retained -AllowGranted $true | Out-Null
            }
            throw 'QAC admission timed out with an unresolved reservation; launch remains blocked.'
        }

        $remaining = [int][Math]::Min(2500, [Math]::Max(1, ($DeadlineUtc - [DateTime]::UtcNow).TotalMilliseconds))
        $response = Invoke-QacRetainedIpc -Request @{
            command = 'wait'
            reservationId = [string]$current.id
            waitMilliseconds = $remaining
            observedVersion = [long]$version
        }
        $current = Get-QacReservationResponseValue -Response $response
        Assert-QacReservationOwner -Reservation $current -Retained $Retained -Context 'admission wait'
        $version = [long]$response.stateVersion
    }
    if ([string]$current.state -ne 'Granted') {
        throw "QAC admission ended in state '$($current.state)': $($current.reason)"
    }
    return $current
}

function New-QacDeveloperStudioSession {
    [CmdletBinding()]
    param(
        [ValidateRange(1, 86400)][int]$AdmissionTimeoutSeconds = 1800,
        [switch]$Retained,
        [hashtable]$CancellationState = @{ CancelRequested = $false }
    )

    $retainedValue = [bool]$Retained
    $existing = Get-QacMatchingOwnerReservations -Retained $retainedValue -AnyRetention
    if ($existing.Count -gt 0) {
        throw "QAC already reports $($existing.Count) active DeveloperStudio acceptance reservation(s) owned by this process; refusing a second admission request."
    }

    $request = @{ command = 'request'; project = 'DeveloperStudio'; mode = 'acceptance'; retainReservationOnChildExit = $retainedValue }
    $response = $null
    $reservation = $null
    try {
        $response = Invoke-QacRetainedIpc -Request $request
    } catch {
        $requestError = $_.Exception.Message
        try {
            $matches = Get-QacMatchingOwnerReservations -Retained $retainedValue
        } catch {
            throw "QAC admission outcome unresolved after response loss; reservation lookup failed ($requestError; $($_.Exception.Message)). No second admission request was sent."
        }
        if ($matches.Count -ne 1) {
            throw "QAC admission outcome unresolved after response loss; owner lookup found $($matches.Count) matching reservations. No second admission request was sent."
        }
        $reservation = $matches[0]
        Write-Host ("QAC admission reconciled by authenticated owner identity: id={0} state={1} request_id=unsupported-by-protocol-v1" -f $reservation.id, $reservation.state) -ForegroundColor DarkCyan
    }

    if ($null -ne $response) {
        if (-not [bool]$response.success) { throw "QAC admission denied or unavailable: $($response.code): $($response.message)" }
        $reservation = Get-QacReservationResponseValue -Response $response
        Assert-QacReservationOwner -Reservation $reservation -Retained $retainedValue -Context 'admission response'
        Write-Host ("QAC admission confirmed: id={0} state={1} retained={2}" -f $reservation.id, $reservation.state, [int]$retainedValue) -ForegroundColor DarkCyan
    }

    $deadline = [DateTime]::UtcNow.AddSeconds($AdmissionTimeoutSeconds)
    if ([string]$reservation.state -in @('Waiting', 'Blocked')) {
        $version = if ($response) { [long]$response.stateVersion } else { 0 }
        $reservation | Add-Member -NotePropertyName _observedVersion -NotePropertyValue $version -Force
        $reservation = Invoke-QacReservationWait -Reservation $reservation -Retained $retainedValue -DeadlineUtc $deadline -CancellationState $CancellationState
    }
    if ([string]$reservation.state -ne 'Granted') {
        throw "QAC admission did not grant ownership: state=$($reservation.state) reason=$($reservation.reason)"
    }
    return $reservation
}

function Release-QacOwnedReservation {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][ValidateNotNullOrEmpty()][string]$ReservationId,
        [Parameter(Mandatory = $true)][bool]$Retained,
        [switch]$AllowGranted
    )

    $current = Get-QacOwnedReservation -ReservationId $ReservationId -Retained $Retained
    if ([string]$current.state -eq 'Released') { return $current }
    if ([string]$current.state -eq 'Failed' -or [string]$current.state -eq 'Cancelled' -or [string]$current.state -eq 'Expired') { return $current }
    if ([string]$current.state -ne 'Granted' -or $null -ne $current.processId) {
        if (-not $AllowGranted -or [string]$current.state -ne 'Granted' -or $null -ne $current.processId) {
            throw "QAC reservation cannot be released safely from state '$($current.state)' with child PID '$($current.processId)'."
        }
    }
    $response = Invoke-QacRetainedIpc -Request @{ command = 'release'; reservationId = $ReservationId }
    if ([bool]$response.success -and [string]$response.reservation.state -eq 'Released' -and [string]$response.reservation.id -ceq $ReservationId) {
        Assert-QacReservationOwner -Reservation $response.reservation -Retained $Retained -Context 'session release'
        return $response.reservation
    }
    $reconciled = Get-QacOwnedReservation -ReservationId $ReservationId -Retained $Retained
    if ([string]$reconciled.state -eq 'Released') { return $reconciled }
    throw "QAC release is unresolved; reservation remains in state '$($reconciled.state)'."
}

function Start-QacOwnedQemuChild {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][ValidateNotNullOrEmpty()][string]$ReservationId,
        [Parameter(Mandatory = $true)][bool]$Retained,
        [Parameter(Mandatory = $true)][ValidateNotNullOrEmpty()][string]$QemuExecutable,
        [string[]]$QemuArguments = @(),
        [Parameter(Mandatory = $true)][ValidateRange(1, 65535)][int]$QmpPort
    )

    $current = Get-QacOwnedReservation -ReservationId $ReservationId -Retained $Retained
    if ([string]$current.state -ne 'Granted' -or $null -ne $current.processId) {
        throw "QAC launch denied: expected a childless Granted reservation, received state '$($current.state)'."
    }
    if (-not [IO.File]::Exists($QemuExecutable)) { throw "QEMU executable is unavailable: $QemuExecutable" }
    if ([IO.Path]::GetFileName($QemuExecutable) -notmatch '^qemu-system-.+\.exe$') {
        throw 'QAC managed launches accept only a direct qemu-system-*.exe executable.'
    }

    $prepared = $false
    try {
        $prepareResponse = Invoke-QacRetainedIpc -Request @{ command = 'prepareLaunch'; reservationId = $ReservationId }
        if ([bool]$prepareResponse.success -and [string]$prepareResponse.reservation.state -eq 'Starting') {
            if ([string]$prepareResponse.reservation.id -cne $ReservationId) { throw 'QAC prepared a different reservation ID.' }
            Assert-QacReservationOwner -Reservation $prepareResponse.reservation -Retained $Retained -Context 'launch preparation'
            $prepared = $true
        } else {
            $current = Get-QacOwnedReservation -ReservationId $ReservationId -Retained $Retained
            $prepared = [string]$current.state -eq 'Starting' -and $null -eq $current.processId
        }
    } catch {
        try {
            $current = Get-QacOwnedReservation -ReservationId $ReservationId -Retained $Retained
            $prepared = [string]$current.state -eq 'Starting' -and $null -eq $current.processId
        } catch { $prepared = $false }
    }
    if (-not $prepared) { throw 'QAC launch authorization was not confirmed; QEMU was not started.' }

    $quoted = @($QemuArguments | ForEach-Object { ConvertTo-QacRetainedWindowsArgument -Value ([string]$_) })
    $startInfo = New-Object Diagnostics.ProcessStartInfo
    $startInfo.FileName = [IO.Path]::GetFullPath($QemuExecutable)
    $startInfo.Arguments = $quoted -join ' '
    $startInfo.UseShellExecute = $false
    $startInfo.CreateNoWindow = $true
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    if ($script:QacTestProcessFactory) {
        $process = & $script:QacTestProcessFactory $startInfo
        if ($null -eq $process) { throw 'The QAC hosted fake-process factory returned no process object.' }
    } else {
        $process = New-Object Diagnostics.Process
        $process.StartInfo = $startInfo
    }
    try {
        if (-not $process.Start()) { throw 'Process.Start returned false.' }
    } catch {
        $startError = $_.Exception.Message
        $abortConfirmed = $false
        $startException = $_.Exception
        $launchProvenNotCreated = $startError -eq 'Process.Start returned false.'
        while ($startException) {
            if ($startException -is [System.ComponentModel.Win32Exception] -or
                $startException -is [System.IO.FileNotFoundException] -or $startException -is [System.UnauthorizedAccessException]) {
                $launchProvenNotCreated = $true
                break
            }
            $startException = $startException.InnerException
        }
        if ($launchProvenNotCreated) {
            try {
                $abortResponse = Invoke-QacRetainedIpc -Request @{ command = 'abortLaunch'; reservationId = $ReservationId }
                $abortConfirmed = [bool]$abortResponse.success -and [string]$abortResponse.reservation.state -eq 'Failed'
            } catch { }
        }
        $process.Dispose()
        if (-not $launchProvenNotCreated) {
            throw "QEMU start outcome is ambiguous ($startError); no abortLaunch was sent and no retry is allowed."
        }
        if (-not $abortConfirmed) { throw "QEMU start failed ($startError); QAC abortLaunch outcome is unresolved and remains fail-closed." }
        throw "QEMU start failed before child creation; QAC recorded abortLaunch: $startError"
    }

    $registered = $false
    try {
        $registerResponse = Invoke-QacRetainedIpc -Request @{ command = 'registerChild'; reservationId = $ReservationId; childProcessId = [int]$process.Id }
        $registered = [bool]$registerResponse.success -and [string]$registerResponse.reservation.state -eq 'Running' -and
            [int]$registerResponse.reservation.processId -eq [int]$process.Id
        if ($registered) {
            if ([string]$registerResponse.reservation.id -cne $ReservationId) { $registered = $false }
            else { Assert-QacReservationOwner -Reservation $registerResponse.reservation -Retained $Retained -Context 'child registration' }
        }
    } catch { }
    if (-not $registered) {
        try {
            $current = Get-QacOwnedReservation -ReservationId $ReservationId -Retained $Retained
            $registered = [string]$current.state -eq 'Running' -and $null -ne $current.processId -and
                [int]$current.processId -eq [int]$process.Id
        } catch { }
    }
    if (-not $registered) {
        $shutdownConfirmed = $false
        try {
            if (Get-Command 'Send-QacQmpQuit' -ErrorAction SilentlyContinue) {
                Send-QacQmpQuit -Port $QmpPort -TimeoutSeconds 4 | Out-Null
                $shutdownConfirmed = $process.WaitForExit(15000)
            }
        } catch { }
        $process.Dispose()
        if ($shutdownConfirmed) {
            throw 'QAC child registration remained unresolved after a graceful child shutdown; the reservation is quarantined and must not be released.'
        }
        throw 'QAC child registration remained unresolved and graceful shutdown was not confirmed; child and reservation are preserved for recovery.'
    }

    return [pscustomobject]@{
        Process = $process
        ReservationId = $ReservationId
        Retained = $Retained
        Registered = $true
        ProcessId = [int]$process.Id
        ProcessIdentity = [string]$registerResponse.reservation.processIdentity
    }
}

function ConvertTo-QacRetainedWindowsArgument {
    param([AllowEmptyString()][Parameter(Mandatory = $true)][string]$Value)
    if ($Value.Length -gt 0 -and $Value -notmatch '[\s"]') { return $Value }
    $builder = New-Object Text.StringBuilder
    [void]$builder.Append('"')
    $slashes = 0
    foreach ($character in $Value.ToCharArray()) {
        if ($character -eq [char]'\') { $slashes++; continue }
        if ($character -eq [char]'"') {
            if ($slashes -gt 0) { [void]$builder.Append(('\' * (2 * $slashes))) }
            [void]$builder.Append('\"')
            $slashes = 0
            continue
        }
        if ($slashes -gt 0) { [void]$builder.Append(('\' * $slashes)); $slashes = 0 }
        [void]$builder.Append($character)
    }
    if ($slashes -gt 0) { [void]$builder.Append(('\' * (2 * $slashes))) }
    [void]$builder.Append('"')
    return $builder.ToString()
}

function Complete-QacOwnedQemuChild {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][ValidateNotNullOrEmpty()][string]$ReservationId,
        [Parameter(Mandatory = $true)][bool]$Retained,
        [Parameter(Mandatory = $true)]$Process
    )

    if (-not $Process.HasExited) { throw "QAC child PID $($Process.Id) is still running; ownership cannot be completed." }
    $command = if ($Retained) { 'finishChild' } else { 'complete' }
    $expectedState = if ($Retained) { 'Granted' } else { 'Released' }
    try {
        $response = Invoke-QacRetainedIpc -Request @{ command = $command; reservationId = $ReservationId }
        if ([bool]$response.success -and [string]$response.reservation.state -eq $expectedState -and $null -eq $response.reservation.processId) {
            if ([string]$response.reservation.id -cne $ReservationId) { throw 'QAC completed a different reservation ID.' }
            Assert-QacReservationOwner -Reservation $response.reservation -Retained $Retained -Context 'child completion'
            return [pscustomobject]@{ Confirmed = $true; State = $expectedState; Reservation = $response.reservation }
        }
    } catch { }
    try {
        $current = Get-QacOwnedReservation -ReservationId $ReservationId -Retained $Retained
        if ([string]$current.state -eq $expectedState -and $null -eq $current.processId) {
            return [pscustomobject]@{ Confirmed = $true; State = $expectedState; Reservation = $current }
        }
    } catch { }
    return [pscustomobject]@{ Confirmed = $false; State = 'Unresolved'; Reservation = $null }
}

function Invoke-QacPhase30BSequence {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][scriptblock]$RunAttempt,
        [ValidateRange(1, 86400)][int]$AdmissionTimeoutSeconds = 1800,
        [Parameter(Mandatory = $true)][string]$EvidenceRoot,
        [hashtable]$CancellationState = @{ CancelRequested = $false }
    )

    $summary = [ordered]@{
        Contract = 'DeveloperStudio Phase30B retained-session acceptance'
        StartedAtUtc = [DateTime]::UtcNow.ToString('o')
        OwnerProcessId = $PID
        ReservationId = ''
        OwnershipTransitions = @()
        Attempts = @()
        Outcome = 'AdmissionFailure'
        AcceptedBoots = 0
        RequiredBoots = 5
        SessionRelease = 'NotAttempted'
        FinishedAtUtc = ''
    }
    $session = $null
    $shouldRelease = $false
    try {
        try {
            $session = New-QacDeveloperStudioSession -AdmissionTimeoutSeconds $AdmissionTimeoutSeconds -Retained -CancellationState $CancellationState
            $summary.ReservationId = [string]$session.id
            $shouldRelease = $true
            $summary.OwnershipTransitions += [pscustomobject]@{ AtUtc = [DateTime]::UtcNow.ToString('o'); State = 'Granted'; Detail = 'One retained acceptance reservation acquired before boot 1.' }
        } catch {
            $kind = if ($_.Exception.Message -match 'outcome unresolved|unresolved after response loss') { 'AmbiguousReservation' } else { 'AdmissionFailure' }
            $summary.Outcome = $kind
            $summary.OwnershipTransitions += [pscustomobject]@{ AtUtc = [DateTime]::UtcNow.ToString('o'); State = $kind; Detail = $_.Exception.Message }
        }

        if ($session) {
        for ($attemptNumber = 1; $attemptNumber -le 5; $attemptNumber++) {
            if ($CancellationState.CancelRequested) {
                $summary.Outcome = 'Cancelled'
                $summary.Attempts += [pscustomobject]@{ Attempt = $attemptNumber; State = 'NotStarted'; EvidencePath = ''; Detail = 'Cancellation observed before this attempt.' }
                break
            }
            $attemptRecord = $null
            try {
                $attemptRecord = & $RunAttempt $attemptNumber ([string]$session.id) $EvidenceRoot $CancellationState
                if ($null -eq $attemptRecord) { throw 'Attempt runner returned no qualification record.' }
                $current = Get-QacOwnedReservation -ReservationId ([string]$session.id) -Retained $true
                if ([string]$current.state -eq 'Failed' -and $null -eq $current.processId) {
                    $summary.Outcome = if ([string]$attemptRecord.FailureKind) { [string]$attemptRecord.FailureKind } else { 'GuestLaunchFailure' }
                    $summary.Attempts += [pscustomobject]@{ Attempt = $attemptNumber; State = [string]$summary.Outcome; EvidencePath = [string]$attemptRecord.EvidencePath; Detail = [string]$attemptRecord.Detail }
                    break
                }
                if ([string]$current.state -ne 'Granted' -or $null -ne $current.processId) {
                    $summary.Outcome = 'GuestCleanupFailure'
                    $summary.OwnershipTransitions += [pscustomobject]@{ AtUtc = [DateTime]::UtcNow.ToString('o'); State = [string]$current.state; Detail = "Attempt $attemptNumber did not finish its registered child." }
                    $summary.Attempts += [pscustomobject]@{ Attempt = $attemptNumber; State = 'CleanupFailure'; EvidencePath = [string]$attemptRecord.EvidencePath; Detail = "QAC state $($current.state), child PID $($current.processId)." }
                    $shouldRelease = $false
                    $summary.SessionRelease = 'Unresolved'
                    break
                }
                if (-not [bool]$attemptRecord.Passed -or -not [bool]$attemptRecord.MarkerObserved) {
                    $classification = if ([string]$attemptRecord.FailureKind) { [string]$attemptRecord.FailureKind } else { 'GuestQualificationFailure' }
                    $summary.Outcome = $classification
                    $summary.Attempts += [pscustomobject]@{ Attempt = $attemptNumber; State = $classification; EvidencePath = [string]$attemptRecord.EvidencePath; Detail = [string]$attemptRecord.Detail }
                    break
                }
                $summary.AcceptedBoots = [int]$summary.AcceptedBoots + 1
                $summary.Attempts += [pscustomobject]@{ Attempt = $attemptNumber; State = 'PASS'; EvidencePath = [string]$attemptRecord.EvidencePath; Detail = [string]$attemptRecord.Detail }
                $summary.OwnershipTransitions += [pscustomobject]@{ AtUtc = [DateTime]::UtcNow.ToString('o'); State = 'Granted'; Detail = "Attempt $attemptNumber child finished; retained owner remains held." }
                if ($CancellationState.CancelRequested -and $attemptNumber -lt 5) {
                    $summary.Outcome = 'Cancelled'
                    break
                }
            } catch {
                if ($_.Exception.Message -match 'ownership rejected|owner.*mismatch|ambiguous reservation|reservation lookup') {
                    $summary.Outcome = 'AmbiguousReservation'
                } elseif ($_.Exception.Message -match 'cleanup|finishChild|child.*still running|unresolved') {
                    $summary.Outcome = 'GuestCleanupFailure'
                } else {
                    $summary.Outcome = 'GuestQualificationFailure'
                }
                $summary.Attempts += [pscustomobject]@{ Attempt = $attemptNumber; State = [string]$summary.Outcome; EvidencePath = $(if ($attemptRecord) { [string]$attemptRecord.EvidencePath } else { '' }); Detail = $_.Exception.Message }
                try {
                    $current = Get-QacOwnedReservation -ReservationId ([string]$session.id) -Retained $true
                    if ([string]$current.state -ne 'Granted' -or $null -ne $current.processId) {
                        $shouldRelease = $false
                        $summary.SessionRelease = 'Unresolved'
                    }
                } catch {
                    $shouldRelease = $false
                    $summary.SessionRelease = 'Unresolved'
                }
                break
            }
        }

        if ([int]$summary.AcceptedBoots -eq 5 -and -not $CancellationState.CancelRequested) {
            $summary.Outcome = 'FullAcceptance'
        } elseif ($CancellationState.CancelRequested -and [string]$summary.Outcome -eq 'AdmissionFailure') {
            $summary.Outcome = 'Cancelled'
        }
        }
    } finally {
        if ($session -and $shouldRelease) {
            try {
                $current = Get-QacOwnedReservation -ReservationId ([string]$session.id) -Retained $true
                if ([string]$current.state -eq 'Granted' -and $null -eq $current.processId) {
                    $released = Release-QacOwnedReservation -ReservationId ([string]$session.id) -Retained $true -AllowGranted
                    $summary.SessionRelease = [string]$released.state
                    $summary.OwnershipTransitions += [pscustomobject]@{ AtUtc = [DateTime]::UtcNow.ToString('o'); State = [string]$released.state; Detail = 'Owner released after final cleanup boundary.' }
                } elseif ([string]$current.state -in @('Failed', 'Cancelled', 'Expired', 'Released')) {
                    $summary.SessionRelease = [string]$current.state
                    $summary.OwnershipTransitions += [pscustomobject]@{ AtUtc = [DateTime]::UtcNow.ToString('o'); State = [string]$current.state; Detail = 'Reservation reached a terminal state.' }
                } else {
                    $summary.SessionRelease = 'Unresolved'
                    $summary.Outcome = 'GuestCleanupFailure'
                    $summary.OwnershipTransitions += [pscustomobject]@{ AtUtc = [DateTime]::UtcNow.ToString('o'); State = 'Unresolved'; Detail = "Release withheld while QAC state is $($current.state) with child PID $($current.processId)." }
                }
            } catch {
                $summary.SessionRelease = 'Unresolved'
                $summary.Outcome = 'GuestCleanupFailure'
                $summary.OwnershipTransitions += [pscustomobject]@{ AtUtc = [DateTime]::UtcNow.ToString('o'); State = 'Unresolved'; Detail = $_.Exception.Message }
            }
        }
        $summary.FinishedAtUtc = [DateTime]::UtcNow.ToString('o')
        if (-not [string]::IsNullOrWhiteSpace($EvidenceRoot)) {
            try {
                New-Item -ItemType Directory -Force -Path $EvidenceRoot | Out-Null
                $summaryPath = Join-Path $EvidenceRoot 'phase30b-owner-summary.json'
                ConvertTo-Json -InputObject ([pscustomobject]$summary) -Depth 12 | Set-Content -LiteralPath $summaryPath -Encoding UTF8
            } catch { }
        }
    }
    return [pscustomobject]$summary
}

Export-ModuleMember -Function @(
    'Set-QacRetainedSessionTestTransport',
    'Set-QacRetainedSessionTestProcessFactory',
    'Clear-QacRetainedSessionTestTransport',
    'Invoke-QacRetainedIpc',
    'Get-QacOwnedReservation',
    'New-QacDeveloperStudioSession',
    'Release-QacOwnedReservation',
    'Start-QacOwnedQemuChild',
    'Complete-QacOwnedQemuChild',
    'Invoke-QacPhase30BSequence'
)
