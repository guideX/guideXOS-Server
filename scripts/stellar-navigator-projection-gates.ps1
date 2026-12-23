$ProjectionRecord = 'STELLAR_NAVIGATOR_PROJECTION frame=(?<frame>\w+) origin_naif=(?<origin>\d+) target_naif=(?<target>\d+) et_tdb_s=(?<epoch>[+-]\d+\.\d+) units=km xyz=\((?<xyz>[^)]+)\)'

function Wait-ProjectionRecord([int]$Start, [string]$Frame, [int]$Origin, [int]$Target) {
    $pattern = "STELLAR_NAVIGATOR_PROJECTION frame=$Frame origin_naif=$Origin target_naif=$Target et_tdb_s=[^\r\n]+?\)"
    $text = Wait-SerialPattern -Capture $capture -Pattern $pattern -Seconds 30 -Description "$Frame $Target relative to $Origin" -StartIndex $Start
    $match = [regex]::Match($text, $ProjectionRecord)
    if (-not $match.Success -or $match.Groups['frame'].Value -ne $Frame -or
        [int]$match.Groups['origin'].Value -ne $Origin -or [int]$match.Groups['target'].Value -ne $Target) {
        # The substring may contain earlier records. Select the matching record.
        $match = [regex]::Matches($text, $ProjectionRecord) | Where-Object {
            $_.Groups['frame'].Value -eq $Frame -and [int]$_.Groups['origin'].Value -eq $Origin -and
            [int]$_.Groups['target'].Value -eq $Target
        } | Select-Object -First 1
    }
    if (-not $match) { throw 'Projection record was incomplete.' }
    return [ordered]@{ frame=$Frame; origin=$Origin; target=$Target;
        epoch=$match.Groups['epoch'].Value; xyz=$match.Groups['xyz'].Value }
}

function Invoke-ProjectionKey([string]$Key, [string]$Frame, [int]$Origin, [int]$Target) {
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey $Key 120)
    Wait-ProjectionRecord $start $Frame $Origin $Target
}

function Invoke-ProjectionSwitch([string]$Frame, [int]$Origin, [int]$Target, [switch]$Mouse) {
    $geometry=$null
    if ($Mouse) { $geometry=Move-OwnedViewerCursorToButton projection 'projection-' }
    $start=$capture.Snapshot().Length
    if ($Mouse) { [void](Send-OwnedGuestMouseClick 0 600 0) }
    else { [void](Send-OwnedGuestKey 'p' 120) }
    $event=Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=projection ' $start
    $record=Wait-ProjectionRecord $start $Frame $Origin $Target
    if ($event.epoch -ne $record.epoch) { throw 'Projection changed the displayed epoch.' }
    $prefix=Convert-GuestSerialText $capture.Snapshot().Substring(0,$start)
    $tail=Convert-GuestSerialText $capture.Snapshot().Substring($start)
    $projectionIndex=$tail.IndexOf('STELLAR_NAVIGATOR_PLAYBACK event=projection ')
    if ($projectionIndex -ge 0) { $prefix += $tail.Substring(0,$projectionIndex) }
    $prior=[regex]::Matches($prefix,$PlaybackRecord) | Select-Object -Last 1
    if (-not $prior -or $prior.Groups['epoch'].Value -ne $event.epoch) {
        throw 'Projection switch did not retain the previous published epoch.'
    }
    if ($Mouse) {
        foreach ($action in @('down','up')) {
            [void](Wait-SerialPattern -Capture $capture -Pattern (Get-NativeMouseActionPattern $firstWindowTitle $action) -Seconds 8 -Description "projection mouse $action" -StartIndex $start)
        }
    }
    return [ordered]@{ event=$event; record=$record; previousEpoch=$prior.Groups['epoch'].Value; mouseGeometry=$geometry }
}

function Invoke-ProjectionGates {
    $g=[ordered]@{}
    $overall.checks.projection=$g
    $g.A=Wait-ProjectionRecord 0 equatorial 10 399
    $g.initialScreenshot=$overall.checks.screenshotWhileOpen.path
    $g.B=Invoke-ProjectionSwitch ecliptic 10 399
    $g.overviewScreenshot=(Save-Screenshot 'projection-ecliptic-overview.ppm').path
    [void](Invoke-ProjectionKey 'right' ecliptic 10 301)
    [void](Invoke-ProjectionKey 'right' ecliptic 10 4)
    $jupiter=Invoke-ProjectionKey 'right' ecliptic 10 5
    $g.C=@{ passed=$true; jupiter=$jupiter }
    $back=Invoke-ProjectionSwitch equatorial 10 5
    $again=Invoke-ProjectionSwitch ecliptic 10 5 -Mouse
    $g.D=@{ passed=$true; keyboard=$back; mouse=$again }
    foreach ($days in @(7,30,365)) {
        $start=$capture.Snapshot().Length
        [void](Send-OwnedGuestKey 't' 120)
        [void](Wait-GuestTrail 5 '+0.000000' $days 10 $start)
    }
    $g.jupiterScreenshot=(Save-Screenshot 'projection-jupiter-trail.ppm').path
    [void](Invoke-PlaybackKey 'r' reset)
    [void](Invoke-ProjectionSwitch ecliptic 10 399)
    [void](Invoke-ProjectionKey 'm' ecliptic 3 399)
    [void](Invoke-ProjectionKey 'right' ecliptic 3 301)
    $start=$capture.Snapshot().Length
    [void](Send-OwnedGuestKey 't' 120)
    [void](Wait-GuestTrail 301 '+0.000000' 7 3 $start)
    $g.focusScreenshot=(Save-Screenshot 'projection-moon-focus.ppm').path
    [void](Invoke-ProjectionSwitch equatorial 3 301)
    [void](Invoke-ProjectionSwitch ecliptic 3 301)
    $g.E=@{ passed=$true; target=301; origin=3; samples=129 }
    [void](Invoke-PlaybackKey 'r' reset)
    [void](Invoke-ProjectionSwitch ecliptic 10 399)
    [void](Invoke-ProjectionKey 'right' ecliptic 10 301)
    [void](Invoke-ProjectionKey 'right' ecliptic 10 4)
    [void](Invoke-ProjectionKey 'right' ecliptic 10 5)
    [void](Invoke-PlaybackKey 't' view)
    $start=$capture.Snapshot().Length
    [void](Invoke-PlaybackKey 'spc' play)
    $frame=Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing ' $start
    $activeSwitch=Invoke-ProjectionSwitch equatorial 10 5
    if ($activeSwitch.event.state -ne 'playing') { throw 'Projection switch stopped playback.' }
    [void](Invoke-PlaybackKey 'b' direction)
    $start=$capture.Snapshot().Length
    [void](Invoke-ProjectionSwitch ecliptic 10 5)
    $reverse=Wait-PlaybackEvent 'STELLAR_NAVIGATOR_PLAYBACK event=frame state=playing direction=reverse ' $start
    [void](Invoke-PlaybackKey 'equal' rate)
    [void](Invoke-PlaybackKey 'spc' pause)
    $g.F=@{ passed=$true; forward=$frame; switching=$activeSwitch; reverse=$reverse }
    [void](Invoke-PlaybackKey 'spc' play)
    $start=$capture.Snapshot().Length
    $keyboard=Invoke-PlaybackKey 'r' reset
    $default=Wait-ProjectionRecord $start equatorial 10 399
    [void](Invoke-ProjectionSwitch ecliptic 10 399)
    [void](Invoke-PlaybackKey 'spc' play)
    $start=$capture.Snapshot().Length
    $mouse=Invoke-PlaybackMouse reset reset
    $mouseDefault=Wait-ProjectionRecord $start equatorial 10 399
    if ($keyboard.state -ne 'paused' -or $mouse.result.state -ne 'paused') { throw 'Reset did not pause.' }
    $g.G=@{ passed=$true; keyboard=$keyboard; default=$default; mouse=$mouse; mouseDefault=$mouseDefault }
    $g.A=@{ passed=$true; record=$g.A }
    $g.B=@{ passed=$true; switch=$g.B }
}

function Complete-ProjectionGates {
    $scriptPath=Join-Path $PSScriptRoot 'stellar-navigator-projection-reference.py'
    $report=Join-Path $script:RunRoot 'projection-cspice.json'
    & python $scriptPath 'E:\bkup\artifacts\SN11R4_20261219\de440s.bsp' (Join-Path $script:RunRoot 'guest-serial.log') $report
    if ($LASTEXITCODE -ne 0) { throw 'Independent projection CSPICE verification failed.' }
    $overall.checks.projection.reference=$report
    $overall.checks.projection.passed=$true
}
