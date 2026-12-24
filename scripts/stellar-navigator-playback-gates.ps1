# Run inside the coordinated acceptance runner and use only its owned session.
$PlaybackRecord = 'STELLAR_NAVIGATOR_PLAYBACK event=(?<event>[\w-]+) state=(?<state>\w+) direction=(?<direction>\w+) rate=(?<rate>\d+) et_tdb_s=(?<epoch>[+-]\d+\.\d{6}) origin=(?<origin>\d+) days_each=(?<days>\d+) samples=(?<samples>\d+) ticks_ms=(?<ticks>\d+) reason=(?<reason>\d+)'
$PlaybackFrameTail = ' elapsed_ms=(?<elapsed>\d+) eval_ms=(?<eval>\d+) build_ms=(?<build>\d+) discarded_ms=(?<discarded>\d+)'

function Read-PlaybackRecord($Match) {
    $record = [ordered]@{}
    foreach ($name in @('event','state','direction','rate','epoch','origin','days','samples','ticks','reason',
                        'elapsed','eval','build','discarded')) {
        $record[$name] = $Match.Groups[$name].Value
    }
    return $record
}

function Wait-PlaybackEvent([string]$Filter, [int]$Start) {
    $pattern = "(?=$Filter)$PlaybackRecord(?:$PlaybackFrameTail)?\r?\n"
    $text = Wait-SerialPattern -Capture $capture -Pattern $pattern -Seconds 22 -Description "SN11R5 $Filter" -StartIndex $Start
    Read-PlaybackRecord ([regex]::Match($text, $pattern))
}

function Wait-PlaybackDefaults([string]$Event, [int]$Start) {
    Wait-PlaybackEvent ("STELLAR_NAVIGATOR_PLAYBACK event=$Event state=paused direction=forward rate=86400 et_tdb_s=\+0\.000000 origin=10 days_each=0 samples=0 ") $Start
}

function Get-PlaybackFrames([int]$Start) {
    $text = Convert-GuestSerialText $capture.Snapshot().Substring($Start)
    foreach ($match in [regex]::Matches($text, "$PlaybackRecord$PlaybackFrameTail\r?\n")) {
        Read-PlaybackRecord $match
    }
}

function Assert-PlaybackTiming($Anchor, $Frame) {
    $sign = if ($Frame.direction -eq 'reverse') { -1 } else { 1 }
    $expected = [double]$Anchor.epoch + $sign * [double]$Frame.elapsed * [double]$Frame.rate / 1000
    if ($Frame.state -ne 'playing' -or [Math]::Abs($expected - [double]$Frame.epoch) -gt 0.000001 -or
        [long]$Frame.elapsed -le 0 -or [long]$Frame.elapsed % 200 -ne 0 -or
        [long]$Frame.elapsed -gt ([long]$Frame.ticks - [long]$Anchor.ticks + 20)) {
        throw "Unexpected playback timing from $($Anchor.epoch) to $($Frame.epoch)"
    }
}

function Test-PlaybackRunnerContract {
    $capture = [pscustomobject]@{
        trace = ('unrelated prefix' + [Environment]::NewLine +
            ('STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing direction=reverse rate=86400 ' +
             'et_tdb_s=+0.000000 origin=10 days_each=7 samples=129 ticks_ms=800 reason=0 ' +
             'elapsed_ms=200 eval_ms=0 build_ms=10 discarded_ms=0') + [Environment]::NewLine)
    }
    $capture | Add-Member -MemberType ScriptMethod -Name Snapshot -Value { $this.trace }
    $frame = Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame .*direction=reverse ' 16
    Assert-PlaybackTiming @{ epoch = 17280; ticks = 600 } $frame
    if ($frame.epoch -ne '+0.000000' -or $frame.samples -ne '129' -or @(Get-PlaybackFrames 16).Count -ne 1) {
        throw 'Playback frame fixture did not preserve the epoch or trail state.'
    }
    return [ordered]@{ passed = $true; parser = $frame; directionRoundTrip = $true }
}

function Save-PlaybackShot([string]$Name) {
    $shot = Save-Screenshot "playback-$Name.ppm"
    if (-not $shot.captured) { throw "Playback screenshot unavailable: $Name" }
    return $shot.path
}

function Invoke-PlaybackKey([string]$Key, [string]$Event) {
    $start = $capture.Snapshot().Length
    [void](Send-OwnedGuestKey $Key 120)
    Wait-PlaybackEvent "STELLAR_NAVIGATOR_PLAYBACK event=$Event " $start
}

function Invoke-PlaybackMouse([string]$Button, [string]$Event) {
    # The desktop redraw can erase its cursor from a screendump during playback.
    # Position it while paused, then resume before the genuine mouse click.
    $snapshot = Convert-GuestSerialText $capture.Snapshot()
    $last = [regex]::Matches($snapshot, $PlaybackRecord) | Select-Object -Last 1
    $resumeAfterPosition = $last -and $last.Groups['state'].Value -eq 'playing'
    if ($resumeAfterPosition) { [void](Invoke-PlaybackKey 'spc' pause) }
    $geometry = Move-OwnedViewerCursorToButton $Button 'playback-'
    if ($resumeAfterPosition) { [void](Invoke-PlaybackKey 'spc' play) }
    $text = $capture.Snapshot()
    $start = $text.Length
    $prior = [regex]::Matches($text, $PlaybackRecord) | Select-Object -Last 1
    [void](Send-OwnedGuestMouseClick 0 600 0)
    $result = Wait-PlaybackEvent "STELLAR_NAVIGATOR_PLAYBACK event=$Event " $start
    foreach ($action in @('down','up')) {
        [void](Wait-SerialPattern -Capture $capture -Pattern (Get-NativeMouseActionPattern $firstWindowTitle $action) -Seconds 8 -Description "native mouse $action on $Button" -StartIndex $start)
    }
    return [ordered]@{ geometry = $geometry; result = $result; before = (Read-PlaybackRecord $prior) }
}

function Invoke-PlaybackGates {
    $gates = [ordered]@{ A = $null; B = $null; C = $null; D = $null; E = $null; F = $null; G = $null }
    $overall.checks.playback = $gates
    $runningGate = 'A'
    try {
        $launch = Wait-PlaybackDefaults launch 0
        if (-not $overall.checks.screenshotWhileOpen.captured -or
            $capture.Snapshot() -notmatch 'STELLAR_NAVIGATOR_STAGE name=authentication-complete-bytes') {
            throw 'Initial capture or DE440s authentication evidence is missing.'
        }
        $gates.A = [ordered]@{ passed = $true; launch = $launch; screenshot = $overall.checks.screenshotWhileOpen.path }

        $runningGate = 'B'
        foreach ($id in @(301,4,5)) {
            $start = $capture.Snapshot().Length
            [void](Send-OwnedGuestKey 'right' 120)
            [void](Wait-SerialPattern -Capture $capture -Pattern "STELLAR_NAVIGATOR_EPHEMERIS status=available body=[^\r\n]+ target_naif=$id " -Seconds 10 -Description "select NAIF $id" -StartIndex $start)
        }
        $start = $capture.Snapshot().Length
        [void](Send-OwnedGuestKey 't' 120)
        [void](Wait-GuestTrail 5 '+0.000000' 7 10 $start)
        $forwardStart = $capture.Snapshot().Length
        $play = Invoke-PlaybackKey 'spc' play
        $first = Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing direction=forward rate=86400 ' $forwardStart
        Assert-PlaybackTiming $play $first
        $firstShot = Save-PlaybackShot 'jupiter-forward'
        $latest = Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing direction=forward rate=86400 ' ($capture.Snapshot().Length)
        Assert-PlaybackTiming $play $latest
        if ($latest.samples -ne '129' -or $latest.origin -ne '10' -or $latest.days -ne '7' -or
            [double]$latest.epoch -le [double]$first.epoch) { throw 'Jupiter did not advance with a complete Overview trail.' }
        $gates.B = [ordered]@{ passed = $true; first = $first; later = $latest; screenshots = @($firstShot,(Save-PlaybackShot 'jupiter-later')) }

        $runningGate = 'C'
        $mousePause = Invoke-PlaybackMouse play pause
        $stableStart = $capture.Snapshot().Length
        Start-Sleep -Milliseconds 850
        if (@(Get-PlaybackFrames $stableStart).Count -ne 0) { throw 'Paused playback published another frame.' }
        $resumeStart = $capture.Snapshot().Length
        $resume = Invoke-PlaybackKey 'spc' play
        $resumed = Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame ' $resumeStart
        Assert-PlaybackTiming $resume $resumed
        if ($mousePause.result.epoch -ne $resume.epoch -or [double]$resumed.epoch -le [double]$resume.epoch) {
            throw 'Resume did not start at the paused epoch.'
        }
        $gates.C = [ordered]@{ passed = $true; mousePause = $mousePause; resume = $resume; resumed = $resumed }

        $runningGate = 'D'
        $reverseStart = $capture.Snapshot().Length
        $reverse = Invoke-PlaybackKey 'b' direction
        $forward = @(Get-PlaybackFrames $forwardStart | Where-Object { $_.direction -eq 'forward' })
        $known = ($forward | Where-Object { [double]$_.epoch -lt [double]$reverse.epoch } |
            ForEach-Object { $_.epoch } | Select-Object -Unique | ForEach-Object { [regex]::Escape($_) }) -join '|'
        if (-not $known) { throw 'No prior forward frame is available for the round trip.' }
        $roundTrip = Wait-PlaybackEvent "STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing direction=reverse rate=86400 et_tdb_s=(?:$known) " $reverseStart
        Assert-PlaybackTiming $reverse $roundTrip
        if ($roundTrip.samples -ne '129' -or $roundTrip.origin -ne '10') { throw 'Reverse Overview trail was not preserved.' }
        $gates.D = [ordered]@{ passed = $true; reverse = $reverse; roundTrip = $roundTrip; screenshot = (Save-PlaybackShot 'jupiter-reverse') }

        $runningGate = 'E'
        $rateStart = $capture.Snapshot().Length
        $rate = Invoke-PlaybackKey 'equal' rate
        $faster = Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing direction=reverse rate=604800 ' $rateStart
        Assert-PlaybackTiming $rate $faster
        $prior = @(Get-PlaybackFrames $reverseStart | Where-Object { [long]$_.ticks -le [long]$rate.ticks -and $_.rate -eq '86400' })[-1]
        if ($prior.epoch -ne $rate.epoch) { throw 'Changing the rate shifted the displayed epoch.' }
        $fastStart = $capture.Snapshot().Length
        $fastestRate = Invoke-PlaybackKey 'equal' rate
        $fastest = Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing direction=reverse rate=2592000 ' $fastStart
        Assert-PlaybackTiming $fastestRate $fastest
        $fastPrior = @(Get-PlaybackFrames $rateStart | Where-Object { [long]$_.ticks -le [long]$fastestRate.ticks -and $_.rate -eq '604800' })[-1]
        if (-not $fastPrior -or $fastPrior.epoch -ne $fastestRate.epoch) { throw 'Fastest rate change shifted the displayed epoch.' }
        $fastPause = Invoke-PlaybackKey 'spc' pause
        if ($fastPause.state -ne 'paused') { throw 'Pause did not respond at the fastest rate.' }
        $gates.E = [ordered]@{ passed = $true; previous = $prior; change = $rate; faster = $faster;
            fastestChange = $fastestRate; fastest = $fastest; fastestPause = $fastPause }
    } catch {
        $gates[$runningGate] = [ordered]@{ passed = $false; error = $_.Exception.Message }
        Write-Warning "Playback gate $runningGate failed. Continuing with Focus and lifecycle checks."
    }

    try {
        [void](Invoke-PlaybackKey 'spc' play)
        $text = $capture.Snapshot()
        $prior = [regex]::Matches($text, $PlaybackRecord) | Select-Object -Last 1
        $start = $text.Length
        [void](Send-OwnedGuestKey 'r' 120)
        $keyboardReset = Wait-PlaybackDefaults reset $start
        [void](Invoke-PlaybackKey 'm' view)
        [void](Invoke-PlaybackKey 'right' view)
        $start = $capture.Snapshot().Length
        [void](Send-OwnedGuestKey 't' 120)
        [void](Wait-GuestTrail 301 '+0.000000' 7 3 $start)
        [void](Invoke-PlaybackKey 'minus' rate)
        $start = $capture.Snapshot().Length
        $focus = Invoke-PlaybackKey 'spc' play
        $moon = Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing direction=forward rate=3600 ' $start
        Assert-PlaybackTiming $focus $moon
        if ($moon.origin -ne '3' -or $moon.samples -ne '129') { throw 'Moon Focus trail geometry was unavailable.' }
        $gates.F = [ordered]@{ passed = $true; focusFrame = $moon; screenshot = (Save-PlaybackShot 'moon-focus') }

        $start = $capture.Snapshot().Length
        $mouseReset = Invoke-PlaybackMouse reset reset
        $reset = Wait-PlaybackDefaults reset $start
        $gates.G = [ordered]@{ passed = $false; keyboardReset = $keyboardReset;
            keyboardResetWhilePlaying = ($prior -and $prior.Groups['state'].Value -eq 'playing');
            mouseReset = $mouseReset; defaults = $reset }
    } catch {
        $gate = if ($gates.F) { 'G' } else { 'F' }
        $gates[$gate] = [ordered]@{ passed = $false; error = $_.Exception.Message }
        Write-Warning "Playback gate $gate failed. Continuing with the normal lifecycle checks."
    }
    [void](Invoke-PlaybackKey 'r' reset)
}

function Start-PlaybackCloseProbe([switch]$RestoreDefaults) {
    try {
        if ($RestoreDefaults) { [void](Invoke-PlaybackKey 'r' reset) }
        $start = $capture.Snapshot().Length
        [void](Invoke-PlaybackKey 'spc' play)
        $frame = Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing ' $start
        return [ordered]@{ passed = $true; frame = $frame }
    } catch {
        Write-Warning 'Playback before close was unverified. Continuing with normal shutdown.'
        return [ordered]@{ passed = $false; error = $_.Exception.Message }
    }
}

function Complete-PlaybackGates([string]$FirstClose, [string]$SecondClose) {
    $gates = $overall.checks.playback
    if ($gates.G -and $gates.G.keyboardResetWhilePlaying -and $gates.G.mouseReset.before.state -eq 'playing' -and $gates.G.reopened -and
        $overall.checks.playbackFirstCloseProbe.passed -and $overall.checks.playbackSecondCloseProbe.passed -and
        $FirstClose -match 'STELLAR_NAVIGATOR_PLAYBACK event=close state=paused ' -and
        $SecondClose -match 'STELLAR_NAVIGATOR_PLAYBACK event=close state=paused ' -and
        $overall.checks.normalClose.passed -and $overall.checks.secondClose.passed -and
        $overall.checks.desktopPostCloseInput.passed) {
        $gates.G.passed = $true
    }
    $referenceScript = Join-Path $PSScriptRoot 'stellar-navigator-playback-reference.py'
    $referenceReport = Join-Path $script:RunRoot 'playback-cspice.json'
    $spk = 'E:\bkup\artifacts\SN11R4_20261219\de440s.bsp'
    & python $referenceScript $spk (Join-Path $script:RunRoot 'guest-serial.log') $referenceReport
    if ($LASTEXITCODE -ne 0) { throw 'Independent playback CSPICE verification failed.' }
    $overall.checks.playbackCspice = $referenceReport
    $cspice = Get-Content -LiteralPath $referenceReport -Raw | ConvertFrom-Json
    if ($gates.D.passed -and -not ($cspice.round_trips | Where-Object {
            $_.target -eq 5 -and $_.et_tdb_s -eq [double]$gates.D.roundTrip.epoch })) {
        $gates.D.passed = $false
        $gates.D.error = 'Jupiter round trip was absent from the independent reference report.'
    }
    if ($gates.F.passed -and -not ($cspice.comparisons | Where-Object {
            $_.event -eq 'frame' -and $_.target -eq 301 -and $_.et_tdb_s -eq [double]$gates.F.focusFrame.epoch })) {
        $gates.F.passed = $false
        $gates.F.error = 'Moon Focus frame was absent from the independent reference report.'
    }
    foreach ($gate in $gates.Keys) {
        if (-not $gates[$gate] -or -not $gates[$gate].passed) { throw "SN11R5 guest gate $gate remains open." }
    }
}
