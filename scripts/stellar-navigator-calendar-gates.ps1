function Get-CalendarKeyCode([char]$Character) {
    if ($Character -ge '0' -and $Character -le '9') { return [string]$Character }
    switch ([string]$Character) {
        '-' { return 'minus' }
        ' ' { return 'spc' }
        ':' { return 'shift-semicolon' }
        default { throw "Unsupported calendar key [$Character]" }
    }
}

function Send-OwnedGuestCalendarText([string]$Text) {
    if ($Text -notmatch '^\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}$') {
        throw 'Calendar input must contain exactly 19 canonical characters.'
    }
    foreach ($character in $Text.ToCharArray()) {
        $code=Get-CalendarKeyCode $character
        if ($code -ne 'shift-semicolon') {
            [void](Send-OwnedGuestKey $code 60)
            continue
        }
        [void](Get-OwnedQacReservation $script:ReservationId $script:Owned.Process.Id)
        $shiftDown=New-QmpKeyEvent 'shift' $true
        $shiftUp=New-QmpKeyEvent 'shift' $false
        try {
            $r=Invoke-QmpCommand -Session $script:QmpSession -Execute 'input-send-event' -Arguments @{ events=@($shiftDown) }
            if ($r.PSObject.Properties.Name -notcontains 'return') { throw 'Shift injection failed.' }
            [void](Send-OwnedGuestKey 'semicolon' 60)
        } finally {
            [void](Invoke-QmpCommand -Session $script:QmpSession -Execute 'input-send-event' -Arguments @{ events=@($shiftUp) })
        }
    }
}

function Wait-CalendarEvent([string]$Event, [int]$Start) {
    $pattern='STELLAR_NAVIGATOR_CALENDAR event=' + [regex]::Escape($Event) +
        ' utc=(?<utc>\S+) et_tdb_s=(?<et>[+-]\d+\.\d+) state=(?<state>\w+) conversion=(?<conversion>\w+) target_naif=(?<target>\d+) input_status=(?<status>\d+)'
    $text=Wait-SerialPattern -Capture $capture -Pattern $pattern -Seconds 45 -Description "calendar $Event" -StartIndex $Start
    $m=[regex]::Match($text,$pattern)
    if (-not $m.Success) { throw "Calendar event $Event incomplete." }
    return [ordered]@{ utc=$m.Groups['utc'].Value; epoch=$m.Groups['et'].Value
        state=$m.Groups['state'].Value; conversion=$m.Groups['conversion'].Value
        target=[int]$m.Groups['target'].Value; status=[int]$m.Groups['status'].Value }
}

function Test-CalendarRunnerContract {
    if ((Get-CalendarKeyCode '-') -ne 'minus' -or (Get-CalendarKeyCode ':') -ne 'shift-semicolon' -or
        (Get-CalendarKeyCode ' ') -ne 'spc' -or (Get-CalendarKeyCode '9') -ne '9') {
        throw 'Calendar keyboard mapping failed.'
    }
    $rejected=$false
    try { [void](Get-CalendarKeyCode '/') } catch { $rejected=$true }
    if (-not $rejected) { throw 'Calendar keyboard mapping accepted an unsupported character.' }
    return [ordered]@{ passed=$true; boundedInputCharacters=19; realKeyboardAndMouseRequired=$true
        qemuLaunched=$false; reservationRequested=$false }
}

function Invoke-CalendarGates {
    $g=[ordered]@{}
    $overall.checks.calendar=$g
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'r' 120)
    $g.A=Wait-CalendarEvent 'reset' $start
    if ($g.A.epoch -ne '+0.000000' -or $g.A.utc -ne '2000-01-01T11:58:55' -or $g.A.state -ne 'paused') {
        throw 'Calendar default state failed.'
    }
    [void](Invoke-ProjectionKey 'right' equatorial 10 301)
    [void](Invoke-ProjectionSwitch ecliptic 10 301)
    [void](Invoke-ProjectionKey 'm' ecliptic 3 301)
    [void](Invoke-PlaybackKey 't' view)
    [void](Invoke-PlaybackKey 'b' direction)
    [void](Invoke-PlaybackKey 'equal' rate)
    [void](Invoke-PlaybackKey 'spc' play)
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'd' 120)
    [void](Wait-CalendarEvent 'date-open' $start)
    Send-OwnedGuestCalendarText '2016-12-31 23:59:60'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'ret' 120)
    $g.B=Wait-CalendarEvent 'date-jump' $start
    if ($g.B.utc -ne '2016-12-31T23:59:60' -or $g.B.state -ne 'paused' -or $g.B.target -ne 301) {
        throw 'Leap-second jump did not preserve selection and pause.'
    }
    $g.E=@{ passed=$true; leap=$g.B }
    $geometry=Move-OwnedViewerCursorToButton 'date' 'calendar-'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestMouseClick 0 120 0)
    [void](Wait-CalendarEvent 'date-open' $start)
    Send-OwnedGuestCalendarText '2016-12-30 23:59:60'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'ret' 120)
    $g.D=Wait-CalendarEvent 'date-rejected' $start
    if ($g.D.epoch -ne $g.B.epoch -or $g.D.status -ne 4 -or $g.D.state -ne 'paused') {
        throw 'Invalid leap second changed viewer state.'
    }
    $cancelGeometry=Move-OwnedViewerCursorToButton 'dateCancel' 'calendar-'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestMouseClick 0 120 0)
    $cancel=Wait-CalendarEvent 'date-cancel' $start
    if ($cancel.epoch -ne $g.B.epoch) { throw 'Cancel changed epoch.' }
    $g.D=@{ passed=$true; rejection=$g.D; openGeometry=$geometry; cancelGeometry=$cancelGeometry; cancel=$cancel }
    $openGeometry=Move-OwnedViewerCursorToButton 'date' 'calendar-future-'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestMouseClick 0 120 0)
    [void](Wait-CalendarEvent 'date-open' $start)
    Send-OwnedGuestCalendarText '2026-12-31 23:59:59'
    $goGeometry=Move-OwnedViewerCursorToButton 'dateGo' 'calendar-'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestMouseClick 0 120 0)
    $future=Wait-CalendarEvent 'date-jump' $start
    if ($future.utc -ne '2026-12-31T23:59:59' -or $future.target -ne 301 -or $future.state -ne 'paused') {
        throw 'Mouse calendar jump failed.'
    }
    $g.B=@{ passed=$true; leap=$g.B; future=$future; openGeometry=$openGeometry; goGeometry=$goGeometry }
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'd' 120)
    [void](Wait-CalendarEvent 'date-open' $start)
    Send-OwnedGuestCalendarText '2027-01-01 00:00:00'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'ret' 120)
    $outside=Wait-CalendarEvent 'date-rejected' $start
    if ($outside.status -ne 5 -or $outside.epoch -ne $future.epoch) { throw 'UTC coverage rejection failed.' }
    [void](Send-OwnedGuestKey 'esc' 120)
    [void](Invoke-ProjectionSwitch equatorial 3 301)
    [void](Invoke-PlaybackKey 'spc' play)
    $start=$capture.Snapshot().Length
    $reverse=Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing direction=reverse ' $start
    [void](Invoke-PlaybackKey 'spc' pause)
    [void](Invoke-PlaybackKey 'f' direction)
    [void](Invoke-PlaybackKey 'spc' play)
    $start=$capture.Snapshot().Length
    $forward=Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing direction=forward ' $start
    [void](Invoke-PlaybackKey 'spc' pause)
    $g.F=@{ passed=$true; reverse=$reverse; forward=$forward; outside=$outside }
    $start=$capture.Snapshot().Length
    $mouse=Invoke-PlaybackMouse reset reset
    $reset=Wait-CalendarEvent 'reset' $start
    if ($reset.epoch -ne '+0.000000' -or $reset.utc -ne '2000-01-01T11:58:55') { throw 'Calendar Reset failed.' }
    $g.G=@{ reset=$reset; mouse=$mouse; lifecyclePending=$true }
}

function Complete-CalendarGates {
    $report=Join-Path $script:RunRoot 'calendar-cspice.json'
    & python (Join-Path $PSScriptRoot 'stellar-navigator-calendar-reference.py') `
        'E:\bkup\artifacts\SN11R4_20261219\de440s.bsp' (Join-Path $script:RunRoot 'guest-serial.log') $report
    if ($LASTEXITCODE -ne 0) { throw 'Independent calendar CSPICE verification failed.' }
    $g=$overall.checks.calendar
    $g.C=@{ passed=$true; reference=$report }
    $g.G.lifecyclePending=$false
    $g.G.lifecyclePassed=($overall.checks.normalClose.passed -and $overall.checks.secondClose.passed -and
        $overall.checks.desktopPostCloseInput.passed)
    if (-not $g.G.lifecyclePassed) { throw 'Calendar lifecycle acceptance failed.' }
    $g.passed=$true
}
