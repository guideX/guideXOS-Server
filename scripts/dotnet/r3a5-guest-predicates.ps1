# RECOVERY3-R3A5: offline evaluation of one guest run against the R3A5
# milestones M1-M13. Dot-source; call Get-R3A5GuestEvaluation.
#
# Evidence is only what the guest wrote to serial plus the runner's own
# execution summary (hashes, stability window, QAC release). A QMP
# acknowledgment is never input evidence. Heap readings rely on the telemetry
# contract: a [NATIVEAOT-HEAP-STAT] line is written whenever consumed changes
# (and as a heartbeat every 16 telemetry points), so the last line before any
# serial offset gives consumed at that point.

. (Join-Path $PSScriptRoot 'r3a4-guest-predicates.ps1')

function Get-R3A5DocumentLines([string]$Serial) {
    $pattern = '(?m)^\[C102-MANAGED-OUTPUT\] R3A5-NOTES-DOC n=(?<n>\d+) k=(?<k>[cd]) v=(?<v>\d+) r=(?<r>[a-z]+) a=(?<a>doc|none|ctl) f=(?<f>[01]) len=(?<len>\d+) caret=(?<caret>\d+) pre=\[(?<pre>[^\]\r\n]*)\]\r?$'
    return @([regex]::Matches($Serial, $pattern) | ForEach-Object {
        $g = $_.Groups
        [pscustomobject]@{
            Offset = $_.Index; N = [int]$g['n'].Value; Kind = $g['k'].Value; Value = [int]$g['v'].Value
            Route = $g['r'].Value; Active = $g['a'].Value; Focused = $g['f'].Value -eq '1'
            Length = [int]$g['len'].Value; Caret = [int]$g['caret'].Value; Pre = $g['pre'].Value
        }
    })
}

function Get-R3A5PointerReports([string]$Serial) {
    return @([regex]::Matches($Serial, '(?m)^\[C138-NATIVE-INPUT\] kind=pointer-move x=(?<x>[0-9A-Fa-f]+) y=(?<y>[0-9A-Fa-f]+) result=PASS\r?$') | ForEach-Object {
        [pscustomobject]@{ Offset = $_.Index; X = [Convert]::ToInt32($_.Groups['x'].Value, 16); Y = [Convert]::ToInt32($_.Groups['y'].Value, 16) }
    })
}

function Get-R3A5GuestEvaluation {
    param(
        [Parameter(Mandatory = $true)][AllowEmptyString()][string]$Serial,
        [Parameter(Mandatory = $true)][string]$TypedText,
        [int]$TargetX = 100,
        [int]$TargetY = 100,
        [object]$Summary = $null,
        [string]$ExpectedKernelSha256 = '',
        [string]$ExpectedRamdiskSha256 = '',
        [int]$RequiredStabilitySeconds = 45,
        [int]$ManifestStabilitySeconds = 0,
        [int]$MinimumExerciseReports = 8,
        [long]$ExpectedCapacity = 65536
    )
    $milestones = [ordered]@{}
    $notes = [System.Collections.Generic.List[string]]::new()
    function Set-Milestone([string]$Name, [bool]$Passed, [string]$Detail) {
        $milestones[$Name] = [ordered]@{ passed = $Passed; detail = $Detail }
    }
    function Get-Events { if ($null -eq $Summary) { @() } else { @($Summary.events | ForEach-Object { $_.event }) } }

    # M1: the staged production kernel and the new ELF (inside the ramdisk)
    # are what booted.
    $mainLoop = $Serial.Contains('[KERNEL] Entering main loop (waiting for input)...')
    $priv = $Serial.Contains('[PRIV] foundation=valid')
    $hashOk = $null -ne $Summary -and $ExpectedKernelSha256 -ne '' -and $ExpectedRamdiskSha256 -ne '' -and
        $Summary.artifactSha256.kernel -eq $ExpectedKernelSha256.ToUpperInvariant() -and
        $Summary.artifactSha256.ramdisk -eq $ExpectedRamdiskSha256.ToUpperInvariant()
    Set-Milestone 'M1' ($hashOk -and $priv -and $mainLoop) "artifactHashes=$hashOk priv=$priv mainLoop=$mainLoop"

    # M2: the NativeAOT arena initialized exactly once with the fixed size,
    # and every telemetry line is internally consistent.
    $initialize = @([regex]::Matches($Serial, '(?m)^\[NATIVEAOT-HEAP\] action=initialize count=(?<count>[0-9A-F]{16}) base=(?<base>[0-9A-F]{16}) bytes=(?<bytes>[0-9A-F]{16}) reason=initial-managed-thread-attachment\r?$'))
    $initOk = $initialize.Count -eq 1 -and (ConvertFrom-R3A4Hex $initialize[0].Groups['count'].Value) -eq 1 -and
        (ConvertFrom-R3A4Hex $initialize[0].Groups['bytes'].Value) -eq $ExpectedCapacity
    $arenaBase = if ($initialize.Count -ge 1) { ConvertFrom-R3A4Hex $initialize[0].Groups['base'].Value } else { 0 }
    $stats = @(Get-R3A4HeapStats $Serial)
    $integrity = $stats.Count -gt 0
    $previousHigh = 0; $previousSeq = 0
    foreach ($s in $stats) {
        $lineOk = $s.Context -eq 'arena' -and $s.Base -eq $arenaBase -and $s.Capacity -eq $ExpectedCapacity -and
            $s.Consumed -eq ($s.Cursor - $s.Base) -and $s.Remaining -eq ($s.Capacity - $s.Consumed) -and
            $s.HighWater -ge $s.Consumed -and $s.HighWater -ge $previousHigh -and $s.Seq -eq ($previousSeq + 1) -and
            $s.ContractFailures -eq 0
        if (-not $lineOk) { $integrity = $false; $notes.Add("inconsistent telemetry seq=$($s.Seq)") }
        $previousHigh = $s.HighWater; $previousSeq = $s.Seq
    }
    Set-Milestone 'M2' ($initOk -and $integrity) "initialize markers=$($initialize.Count) telemetryLines=$($stats.Count) integrity=$integrity"

    # M3: the ordinary Notes window was created and rendered.
    $ready = $Serial.IndexOf('C166-ORDINARY-READY app=ManagedNotes render=PASS')
    $surface = [regex]::Match($Serial, '(?m)^\[C150-SURFACE\] action=create appId=com\.guidexos\.apps\.managed\.notes .*result=PASS')
    Set-Milestone 'M3' ($surface.Success -and $ready -ge 0) 'C150 surface create and C166-ORDINARY-READY render=PASS'

    function Get-Reading([long]$Offset) {
        $line = @($stats | Where-Object { $_.Offset -lt $Offset } | Select-Object -Last 1)
        if ($line.Count -eq 1) { return $line[0] } else { return $null }
    }

    # M4: initial arena usage after the Notes launch, before any input.
    $interaction = [regex]::Match($Serial, '(?m)^\[(?:C138-NATIVE-INPUT|C116-NATIVE-INPUT|C156-NATIVE-INPUT)\]')
    $interactionOffset = if ($interaction.Success) { $interaction.Index } else { $Serial.Length }
    $afterLaunchLine = @($stats | Where-Object { $_.Offset -gt $ready -and $_.Offset -lt $interactionOffset } | Select-Object -Last 1)
    $afterLaunch = if ($afterLaunchLine.Count -eq 1) { $afterLaunchLine[0] } else { $null }
    Set-Milestone 'M4' ($integrity -and $ready -ge 0 -and $null -ne $afterLaunch) $(if ($afterLaunch) { "consumed=$($afterLaunch.Consumed) remaining=$($afterLaunch.Remaining)" } else { 'no telemetry line between Notes render and first input' })

    # M5: the last guest pointer report before the focus click is on target.
    $focusMarker = '[C102-MANAGED-OUTPUT] C120-POINTER target=document result=PASS'
    $focus = $Serial.IndexOf($focusMarker, [Math]::Max(0, $ready))
    $reports = @(Get-R3A5PointerReports $Serial)
    $beforeFocus = @($reports | Where-Object { $_.Offset -gt $ready -and ($focus -lt 0 -or $_.Offset -lt $focus) })
    $settled = if ($beforeFocus.Count -gt 0) { $beforeFocus[-1] } else { $null }
    $onTarget = $null -ne $settled -and [Math]::Abs($settled.X - $TargetX) -le 2 -and [Math]::Abs($settled.Y - $TargetY) -le 2
    Set-Milestone 'M5' $onTarget $(if ($settled) { "settled=($($settled.X),$($settled.Y)) target=($TargetX,$TargetY) reports=$($beforeFocus.Count)" } else { 'no pointer report' })

    # M6: the click focused the Notes document control.
    Set-Milestone 'M6' ($onTarget -and $focus -ge 0) "focusMarker=$($focus -ge 0)"

    # M7: the kernel delivered every typed character, in order, after focus.
    $delivered = $focus -ge 0
    $cursor = [Math]::Max(0, $focus)
    $firstKey = -1
    foreach ($character in $TypedText.ToCharArray()) {
        if (-not $delivered) { break }
        $kernel = [regex]::new(('(?m)^\[C116-NATIVE-INPUT\] kind=key-char value={0:X8} shift=[0-9A-F]{{8}} result=PASS\r?$' -f [int]$character)).Match($Serial, $cursor)
        if (-not $kernel.Success) { $delivered = $false; $notes.Add("no kernel key-char delivery for '$character'"); break }
        if ($firstKey -lt 0) { $firstKey = $kernel.Index }
        $cursor = $kernel.Index + $kernel.Length
    }
    Set-Milestone 'M7' $delivered "kernel key-char deliveries for '$TypedText'"

    # M8: Notes' document changed by exactly the typed text at the caret.
    $docLines = @(Get-R3A5DocumentLines $Serial | Where-Object { $_.Kind -eq 'c' -and $_.Offset -gt $focus })
    $changed = $delivered -and $docLines.Count -ge $TypedText.Length
    $previous = $null
    for ($i = 0; $changed -and $i -lt $TypedText.Length; $i++) {
        $l = $docLines[$i]
        $prefix = $TypedText.Substring(0, $i + 1)
        $expectedTail = if ($prefix.Length -le $l.Pre.Length) { $prefix } else { $prefix.Substring($prefix.Length - $l.Pre.Length) }
        $ok = $l.Value -eq [int]$TypedText[$i] -and $l.Route -eq 'changed' -and $l.Active -eq 'doc' -and $l.Focused -and
            $l.Pre.Length -gt 0 -and $l.Pre.EndsWith($expectedTail, [StringComparison]::Ordinal)
        if ($null -ne $previous) { $ok = $ok -and $l.Length -eq ($previous.Length + 1) -and $l.Caret -eq ($previous.Caret + 1) -and $l.N -gt $previous.N }
        if (-not $ok) { $changed = $false; $notes.Add("document line n=$($l.N) v=$($l.Value) r=$($l.Route) a=$($l.Active) len=$($l.Length) caret=$($l.Caret) pre=[$($l.Pre)]") }
        $previous = $l
    }
    $finalDoc = if ($docLines.Count -ge $TypedText.Length) { $docLines[$TypedText.Length - 1] } else { $null }
    $exactText = $changed -and $null -ne $finalDoc -and $finalDoc.Pre.EndsWith($TypedText, [StringComparison]::Ordinal)
    Set-Milestone 'M8' $exactText $(if ($finalDoc) { "final len=$($finalDoc.Length) caret=$($finalDoc.Caret) pre=[$($finalDoc.Pre)]" } else { 'no Notes document evidence' })

    # M9: pointer callbacks retain nothing. Readings at: after launch (M4),
    # after navigation (before the focus click), after typing (before the
    # first exercise report) and at the end of the log.
    $afterNavigation = if ($focus -ge 0) { Get-Reading $focus } else { $null }
    # Boundaries follow the serial order of one callback: Notes' own lines
    # are written inside the callback, its telemetry line on return, and the
    # kernel's C116/C138 line after that. Typing therefore starts at the first
    # document line and ends after the last character's kernel line.
    $firstDoc = if ($docLines.Count -gt 0) { $docLines[0].Offset } else { -1 }
    $afterFocus = if ($firstDoc -ge 0) { Get-Reading $firstDoc } else { $null }
    $typingEnd = if ($delivered -and $null -ne $finalDoc) { $cursor } else { -1 }
    $exercise = @($reports | Where-Object { $typingEnd -ge 0 -and $_.Offset -gt $typingEnd })
    $afterTyping = if ($typingEnd -ge 0) { Get-Reading $typingEnd } else { $null }
    $final = @($stats | Select-Object -Last 1)
    $finalReading = if ($final.Count -eq 1) { $final[0] } else { $null }
    $navigationCallbacks = $beforeFocus.Count
    $pointerDelta = if ($afterLaunch -and $afterNavigation) { [long]$afterNavigation.Consumed - [long]$afterLaunch.Consumed } else { $null }
    $exerciseDelta = if ($afterTyping -and $finalReading) { [long]$finalReading.Consumed - [long]$afterTyping.Consumed } else { $null }
    $typingDelta = if ($afterFocus -and $afterTyping) { [long]$afterTyping.Consumed - [long]$afterFocus.Consumed } else { $null }
    $heartbeatsAfterTyping = @($stats | Where-Object { $typingEnd -ge 0 -and $_.Offset -gt $typingEnd }).Count
    $m9 = $integrity -and $navigationCallbacks -ge 1 -and $pointerDelta -eq 0 -and
        $exercise.Count -ge $MinimumExerciseReports -and $exerciseDelta -eq 0 -and $heartbeatsAfterTyping -ge 1
    Set-Milestone 'M9' $m9 "navigationReports=$navigationCallbacks navigationDelta=$pointerDelta exerciseReports=$($exercise.Count) exerciseDelta=$exerciseDelta typingDelta=$typingDelta readingsAfterTyping=$heartbeatsAfterTyping"

    # M10: high-water and remaining recorded at the end of the log.
    $m10 = $integrity -and $null -ne $finalReading -and $finalReading.Offset -gt $interactionOffset
    Set-Milestone 'M10' $m10 $(if ($finalReading) { "consumed=$($finalReading.Consumed) remaining=$($finalReading.Remaining) highWater=$($finalReading.HighWater) enters=$($finalReading.Enters) returns=$($finalReading.Returns) arrays=$($finalReading.ArrayAllocations) suppressed=$($finalReading.Suppressed)" } else { 'no telemetry' })

    # M11: the runner held the guest for the full stability window after input.
    $eventNames = @(Get-Events)
    $interactionDone = [array]::IndexOf($eventNames, 'interaction-complete')
    $stable = [array]::IndexOf($eventNames, 'stability-window-passed')
    $m11 = $interactionDone -ge 0 -and $stable -gt $interactionDone -and $ManifestStabilitySeconds -ge $RequiredStabilitySeconds
    Set-Milestone 'M11' $m11 "interactionComplete=$($interactionDone -ge 0) stabilityPassed=$($stable -ge 0) stabilitySeconds=$ManifestStabilitySeconds"

    # M12: no fail-fast, OOM, fault marker or runner-observed reset.
    $failFast = @($stats | Where-Object { $_.Phase -eq 'failfast' -or $_.OutOfMemory -ne 0 })
    $faults = @('[PageFault]', '[GPF]', '[CPU-FATAL]', '[TLB] Unhandled', '[KERNEL] ERROR:', '[BOOT-STACK] result=FAIL') | Where-Object { $Serial.Contains($_) }
    $runnerFailure = if ($null -ne $Summary) { $Summary.failure } else { 'no execution summary' }
    Set-Milestone 'M12' ($failFast.Count -eq 0 -and @($faults).Count -eq 0 -and $integrity -and $null -eq $runnerFailure) "failfast/oom lines=$($failFast.Count) fault markers=$(@($faults).Count) runnerFailure=$runnerFailure"

    # M13: QEMU exited through the QAC-owned run and the lane was released.
    $released = $null -ne $Summary -and $Summary.qacReservationReleased -eq $true -and $Summary.qacCliExitCode -eq 0
    Set-Milestone 'M13' $released $(if ($Summary) { "released=$($Summary.qacReservationReleased) qacCliExitCode=$($Summary.qacCliExitCode)" } else { 'no execution summary' })

    $firstIncomplete = @($milestones.Keys | Where-Object { -not $milestones[$_].passed } | Select-Object -First 1)
    return [pscustomobject]@{
        Milestones = $milestones
        FirstIncomplete = if ($firstIncomplete.Count -eq 1) { $firstIncomplete[0] } else { $null }
        Readings = [ordered]@{
            AfterLaunch = $afterLaunch; AfterNavigation = $afterNavigation; AfterFocus = $afterFocus
            AfterTyping = $afterTyping; Final = $finalReading
        }
        NavigationDelta = $pointerDelta; ExerciseDelta = $exerciseDelta; TypingDelta = $typingDelta
        NavigationReports = $navigationCallbacks; ExerciseReports = $exercise.Count
        DocumentLines = $docLines
        Notes = @($notes)
    }
}
