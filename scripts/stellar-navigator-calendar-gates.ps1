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

function Invoke-CalendarKeyboardEntry([string]$Text, [string]$ExpectedEvent) {
    $openStart=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'd' 120)
    $opened=Wait-CalendarEvent 'date-open' $openStart
    Send-OwnedGuestCalendarText $Text
    $submitStart=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'ret' 120)
    $event=Wait-CalendarEvent $ExpectedEvent $submitStart
    return [ordered]@{ input=$Text; opened=$opened; start=$submitStart; event=$event }
}

function Get-CalendarViewerProof([int]$Start, $Event, [string]$ExpectedFrame='ecliptic', [int]$ExpectedOrigin=3) {
    $text=$capture.Snapshot().Substring($Start)
    $positionPattern='(?m)STELLAR_NAVIGATOR_EPHEMERIS status=available body=[^\r\n]+? target_naif=(?<target>\d+) [^\r\n]+? et_tdb_s=(?<epoch>[+-]\d+\.\d+) frame=J2000_SSB units=km position_km=\((?<x>[+-]?\d+\.\d+),(?<y>[+-]?\d+\.\d+),(?<z>[+-]?\d+\.\d+)\)'
    $positions=[regex]::Matches($text,$positionPattern)
    $projectionPattern='(?m)STELLAR_NAVIGATOR_PROJECTION frame=(?<frame>equatorial|ecliptic) origin_naif=(?<origin>\d+) target_naif=(?<target>\d+) et_tdb_s=(?<epoch>[+-]\d+\.\d+) units=km xyz=\((?<xyz>[^\r\n]+)\)'
    $projections=[regex]::Matches($text,$projectionPattern)
    if ($positions.Count -eq 0 -or $projections.Count -eq 0) {
        throw 'Calendar operation did not publish matching ephemeris and projection records.'
    }
    $position=$positions[$positions.Count-1]
    $projection=$projections[$projections.Count-1]
    if ([int]$position.Groups['target'].Value -ne $Event.target -or
        $position.Groups['epoch'].Value -cne $Event.epoch -or
        [int]$projection.Groups['target'].Value -ne $Event.target -or
        $projection.Groups['epoch'].Value -cne $Event.epoch -or
        $projection.Groups['frame'].Value -cne $ExpectedFrame -or
        [int]$projection.Groups['origin'].Value -ne $ExpectedOrigin) {
        throw 'Calendar operation changed target, projection, focus origin, or mixed epoch records.'
    }
    return [ordered]@{
        positionLine=$position.Value
        projectionLine=$projection.Value
        targetNaif=[int]$position.Groups['target'].Value
        epoch=$position.Groups['epoch'].Value
        positionKm=@([double]::Parse($position.Groups['x'].Value,[Globalization.CultureInfo]::InvariantCulture),
                     [double]::Parse($position.Groups['y'].Value,[Globalization.CultureInfo]::InvariantCulture),
                     [double]::Parse($position.Groups['z'].Value,[Globalization.CultureInfo]::InvariantCulture))
        projection=$projection.Groups['frame'].Value
        originNaif=[int]$projection.Groups['origin'].Value
    }
}

function Get-CalendarTrailLine {
    $matches=[regex]::Matches($capture.Snapshot(),'(?m)STELLAR_NAVIGATOR_TRAIL status=[^\r\n]+')
    if ($matches.Count -eq 0) { throw 'Calendar viewer has no recorded trail state.' }
    return $matches[$matches.Count-1].Value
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
    $validDates=[System.Collections.Generic.List[object]]::new()
    foreach ($inputText in @(
        '2000-01-01 12:00:00',
        '2016-12-31 23:59:59',
        '2016-12-31 23:59:60',
        '2017-01-01 00:00:00')) {
        $submission=Invoke-CalendarKeyboardEntry $inputText 'date-jump'
        $event=$submission.event
        $expectedUtc=$inputText.Replace(' ','T')
        if ($event.utc -cne $expectedUtc -or $event.state -cne 'paused' -or
            $event.conversion -cne 'valid' -or $event.target -ne 301 -or $event.status -ne 0) {
            throw "Calendar jump failed for $inputText."
        }
        [void](Wait-GuestTrail 301 $event.epoch 7 3 $submission.start)
        $proof=Get-CalendarViewerProof $submission.start $event
        $validDates.Add([ordered]@{ input=$input; event=$event; viewer=$proof; trail=(Get-CalendarTrailLine) })
        if ($inputText -ceq '2000-01-01 12:00:00') { $g.B2000=Save-Screenshot 'calendar-utc-2000-jump.ppm' }
        if ($inputText -ceq '2016-12-31 23:59:60') { $g.CLeap=Save-Screenshot 'calendar-leap-second-jump.ppm' }
    }
    $g.B=[ordered]@{ passed=$true; validDateJumps=$validDates.ToArray() }
    $g.C=[ordered]@{
        passed=$true
        beforeLeap=$validDates[1].event
        leap=$validDates[2].event
        afterLeap=$validDates[3].event
        monotonicEt=([double]$validDates[1].event.epoch -lt [double]$validDates[2].event.epoch -and
                     [double]$validDates[2].event.epoch -lt [double]$validDates[3].event.epoch)
        oneSecondTransition=([Math]::Abs(([double]$validDates[2].event.epoch-[double]$validDates[1].event.epoch)-1.0) -lt 0.000002 -and
                            [Math]::Abs(([double]$validDates[3].event.epoch-[double]$validDates[2].event.epoch)-1.0) -lt 0.000002)
    }
    if (-not $g.C.monotonicEt -or -not $g.C.oneSecondTransition) { throw 'Leap-second ET/TDB progression is not a one-second UTC transition.' }
    $geometry=Move-OwnedViewerCursorToButton 'date' 'calendar-'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestMouseClick 0 120 0)
    [void](Wait-CalendarEvent 'date-open' $start)
    Send-OwnedGuestCalendarText '2016-12-30 23:59:60'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'ret' 120)
    $g.D=Wait-CalendarEvent 'date-rejected' $start
    if ($g.D.epoch -ne $validDates[3].event.epoch -or $g.D.status -ne 4 -or $g.D.state -ne 'paused' -or $g.D.target -ne 301) {
        throw 'Invalid leap second changed viewer state.'
    }
    $leapRejectProof=Get-CalendarViewerProof $start $g.D
    $leapTrailAfter=Get-CalendarTrailLine
    if ($leapTrailAfter -cne $validDates[3].trail) { throw 'Invalid leap-second input changed trail state.' }
    $cancelGeometry=Move-OwnedViewerCursorToButton 'dateCancel' 'calendar-'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestMouseClick 0 120 0)
    $cancel=Wait-CalendarEvent 'date-cancel' $start
    if ($cancel.epoch -ne $validDates[3].event.epoch) { throw 'Cancel changed epoch.' }
    $invalidCases=[System.Collections.Generic.List[object]]::new()
    $invalidCases.Add([ordered]@{ input='2016-12-30 23:59:60'; status=4; event=$g.D; viewer=$leapRejectProof; trailPreserved=$true })
    $openGeometry=Move-OwnedViewerCursorToButton 'date' 'calendar-future-'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestMouseClick 0 120 0)
    [void](Wait-CalendarEvent 'date-open' $start)
    Send-OwnedGuestCalendarText '2026-12-31 23:59:59'
    $goGeometry=Move-OwnedViewerCursorToButton 'dateGo' 'calendar-'
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestMouseClick 0 120 0)
    $future=Wait-CalendarEvent 'date-jump' $start
    if ($future.utc -ne '2026-12-31T23:59:59' -or $future.target -ne 301 -or $future.state -ne 'paused' -or $future.status -ne 0) {
        throw 'Mouse calendar jump failed.'
    }
    [void](Wait-GuestTrail 301 $future.epoch 7 3 $start)
    $futureProof=Get-CalendarViewerProof $start $future
    $futureTrail=Get-CalendarTrailLine
    $g.B['mouseFuture']=[ordered]@{ input='2026-12-31 23:59:59'; event=$future; viewer=$futureProof; trail=$futureTrail; openGeometry=$openGeometry; goGeometry=$goGeometry }
    foreach ($case in @(
        [ordered]@{ input='2016-13-01 00:00:00'; status=2 },
        [ordered]@{ input='2016-12-32 00:00:00'; status=2 },
        [ordered]@{ input='2016-12-31 24:00:00'; status=3 },
        [ordered]@{ input='1969-07-20 20:17:40'; status=5 },
        [ordered]@{ input='2027-01-01 00:00:00'; status=5 })) {
        $trailBefore=Get-CalendarTrailLine
        $submission=Invoke-CalendarKeyboardEntry $case.input 'date-rejected'
        $event=$submission.event
        if ($event.status -ne $case.status -or $event.epoch -cne $future.epoch -or
            $event.state -cne 'paused' -or $event.conversion -cne 'valid' -or $event.target -ne 301) {
            throw "Rejected calendar input changed viewer state: $($case.input)."
        }
        $proof=Get-CalendarViewerProof $submission.start $event
        $trailAfter=Get-CalendarTrailLine
        if ($trailAfter -cne $trailBefore) { throw "Rejected calendar input changed trail state: $($case.input)." }
        $invalidCases.Add([ordered]@{ input=$case.input; status=$event.status; event=$event; viewer=$proof; trailPreserved=$true })
        if ($case.input -ceq '1969-07-20 20:17:40') { $g['DPre1972']=Save-Screenshot 'calendar-invalid-pre1972.ppm' }
        [void](Send-OwnedGuestKey 'esc' 120)
    }
    $g.D=[ordered]@{ passed=$true; rejections=$invalidCases.ToArray(); invalidLeapMouseGeometry=$geometry; cancelGeometry=$cancelGeometry; cancel=$cancel }
    $g.C.referencePending=$true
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
    $g.E=@{ passed=$true; reverse=$reverse; forward=$forward }
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'r' 120)
    $keyboardReset=Wait-CalendarEvent 'reset' $start
    if ($keyboardReset.epoch -ne '+0.000000' -or $keyboardReset.utc -ne '2000-01-01T11:58:55' -or
        $keyboardReset.target -ne 399 -or $keyboardReset.state -ne 'paused') { throw 'Keyboard Reset did not restore defaults.' }
    $keyboardResetProof=Get-CalendarViewerProof $start $keyboardReset 'equatorial' 10
    $keyboardResetText=$capture.Snapshot().Substring($start)
    if ($keyboardResetText -notmatch '(?m)STELLAR_NAVIGATOR_PLAYBACK event=reset state=paused direction=forward rate=1 et_tdb_s=\+0\.000000 origin=10 days_each=0 samples=0' -or
        (Get-CalendarTrailLine) -cne 'STELLAR_NAVIGATOR_TRAIL status=off target_naif=399 et_tdb_s=+0.000000 days_each=0 origin_naif=10 samples=0') {
        throw 'Keyboard Reset did not restore playback or trail defaults.'
    }
    [void](Invoke-ProjectionKey 'right' equatorial 10 301)
    [void](Invoke-ProjectionSwitch ecliptic 10 301)
    [void](Invoke-ProjectionKey 'm' ecliptic 3 301)
    [void](Invoke-PlaybackKey 't' view)
    [void](Invoke-PlaybackKey 'b' direction)
    [void](Invoke-PlaybackKey 'equal' rate)
    [void](Invoke-PlaybackKey 'spc' play)
    $pendingStart=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'd' 120)
    [void](Wait-CalendarEvent 'date-open' $pendingStart)
    Send-OwnedGuestCalendarText '2026-12-31 23:59:59'
    $mouseStart=$capture.Snapshot().Length
    $mouse=Invoke-PlaybackMouse reset reset
    $reset=Wait-CalendarEvent 'reset' $mouseStart
    if ($reset.epoch -ne '+0.000000' -or $reset.utc -ne '2000-01-01T11:58:55' -or
        $reset.target -ne 399 -or $reset.state -ne 'paused') { throw 'Mouse Reset did not restore defaults.' }
    $mouseResetProof=Get-CalendarViewerProof $mouseStart $reset 'equatorial' 10
    $mouseResetText=$capture.Snapshot().Substring($mouseStart)
    if ($mouseResetText -notmatch '(?m)STELLAR_NAVIGATOR_PLAYBACK event=reset state=paused direction=forward rate=1 et_tdb_s=\+0\.000000 origin=10 days_each=0 samples=0' -or
        (Get-CalendarTrailLine) -cne 'STELLAR_NAVIGATOR_TRAIL status=off target_naif=399 et_tdb_s=+0.000000 days_each=0 origin_naif=10 samples=0') {
        throw 'Mouse Reset did not restore playback or trail defaults.'
    }
    $clearStart=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'd' 120)
    $reopenedDate=Wait-CalendarEvent 'date-open' $clearStart
    if ($reopenedDate.utc -ne '2000-01-01T11:58:55' -or $reopenedDate.epoch -ne '+0.000000') {
        throw 'Mouse Reset left stale Date dialog input.'
    }
    $cancelStart=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 'esc' 120)
    [void](Wait-CalendarEvent 'date-cancel' $cancelStart)
    $g.F=[ordered]@{
        keyboardReset=[ordered]@{ event=$keyboardReset; viewer=$keyboardResetProof; playbackDefault=$true; trailDefault=$true }
        mouseReset=[ordered]@{ event=$reset; viewer=$mouseResetProof; evidence=$mouse; playbackDefault=$true; trailDefault=$true }
        pendingDateCleared=($reopenedDate.utc -eq '2000-01-01T11:58:55')
        lifecyclePending=$true
    }
    $g.G=[ordered]@{ lifecyclePending=$true }
}

function Complete-CalendarGates {
    $report=Join-Path $script:RunRoot 'calendar-cspice.json'
    & python (Join-Path $PSScriptRoot 'stellar-navigator-calendar-reference.py') `
        'E:\bkup\artifacts\SN11R4_20261219\de440s.bsp' (Join-Path $script:RunRoot 'guest-serial.log') $report
    if ($LASTEXITCODE -ne 0) { throw 'Independent calendar CSPICE verification failed.' }
    $g=$overall.checks.calendar
    $g.C.reference=$report
    $g.C.referencePending=$false
    $g.F.lifecyclePending=$false
    $g.G.lifecyclePassed=($overall.checks.normalClose.passed -and $overall.checks.secondClose.passed -and
        $overall.checks.desktopPostCloseInput.passed)
    $g.G.lifecyclePending=$false
    if (-not $g.G.lifecyclePassed) { throw 'Calendar lifecycle acceptance failed.' }
    $g.passed=$true
}
