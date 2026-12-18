# RECOVERY3-R3A4: offline evaluation of a guest serial log against the R3A4
# heap and Notes-input milestones. Dot-source; call Get-R3A4GuestEvaluation.
#
# It only reads the serial text the guest wrote. Host-side QMP acknowledgment
# is never evidence here: input milestones require the kernel's delivery line
# and Notes' own editor-state line for every typed character.

function ConvertFrom-R3A4Hex([string]$Value) {
    return [Convert]::ToUInt64($Value, 16)
}

function Get-R3A4HeapStats([string]$Serial) {
    $pattern = '(?m)^\[NATIVEAOT-HEAP-STAT\] phase=(?<phase>enter|return|failfast) seq=(?<seq>[0-9A-F]{16}) enters=(?<enters>[0-9A-F]{16}) returns=(?<returns>[0-9A-F]{16}) context=(?<context>arena|foreign|absent) base=(?<base>[0-9A-F]{16}) capacity=(?<capacity>[0-9A-F]{16}) cursor=(?<cursor>[0-9A-F]{16}) consumed=(?<consumed>[0-9A-F]{16}) remaining=(?<remaining>[0-9A-F]{16}) highWater=(?<high>[0-9A-F]{16}) arrayAllocations=(?<arrays>[0-9A-F]{16}) outOfMemory=(?<oom>[0-9A-F]{16}) contractFailures=(?<contract>[0-9A-F]{16}) suppressed=(?<suppressed>[0-9A-F]{16}) reason=(?<reason>[0-9A-F]{16}) live=unmeasured reclaim=none\r?$'
    return @([regex]::Matches($Serial, $pattern) | ForEach-Object {
        $g = $_.Groups
        [pscustomobject]@{
            Offset = $_.Index; Phase = $g['phase'].Value; Seq = ConvertFrom-R3A4Hex $g['seq'].Value
            Enters = ConvertFrom-R3A4Hex $g['enters'].Value; Returns = ConvertFrom-R3A4Hex $g['returns'].Value
            Context = $g['context'].Value; Base = ConvertFrom-R3A4Hex $g['base'].Value
            Capacity = ConvertFrom-R3A4Hex $g['capacity'].Value; Cursor = ConvertFrom-R3A4Hex $g['cursor'].Value
            Consumed = ConvertFrom-R3A4Hex $g['consumed'].Value; Remaining = ConvertFrom-R3A4Hex $g['remaining'].Value
            HighWater = ConvertFrom-R3A4Hex $g['high'].Value; ArrayAllocations = ConvertFrom-R3A4Hex $g['arrays'].Value
            OutOfMemory = ConvertFrom-R3A4Hex $g['oom'].Value; ContractFailures = ConvertFrom-R3A4Hex $g['contract'].Value
            Suppressed = ConvertFrom-R3A4Hex $g['suppressed'].Value; Reason = ConvertFrom-R3A4Hex $g['reason'].Value
        }
    })
}

function Get-R3A4NotesInputLines([string]$Serial) {
    $pattern = '(?m)^\[C102-MANAGED-OUTPUT\] R3A4-NOTES-INPUT seq=(?<seq>\d+) kind=(?<kind>key-char|key-down) value=(?<value>\d+) route=(?<route>[a-z]+) active=(?<active>[a-z]+) focused=(?<focused>[01]) len=(?<len>\d+) caret=(?<caret>\d+) text=(?:\[(?<text>[^\]\r\n]*)\](?<more>\+?)|unavailable)\r?$'
    return @([regex]::Matches($Serial, $pattern) | ForEach-Object {
        $g = $_.Groups
        [pscustomobject]@{
            Offset = $_.Index; Seq = [int]$g['seq'].Value; Kind = $g['kind'].Value; Value = [int]$g['value'].Value
            Route = $g['route'].Value; Active = $g['active'].Value; Focused = $g['focused'].Value -eq '1'
            Length = [int]$g['len'].Value; Caret = [int]$g['caret'].Value
            Text = if ($g['text'].Success) { $g['text'].Value } else { $null }; Truncated = $g['more'].Value -eq '+'
        }
    })
}

# Returns milestone results M2-M10 that the serial log can decide, with the
# heap values in decimal bytes. M1 (toolchain) comes from the build manifest
# and M11 (QAC release) from the runner summary.
function Get-R3A4GuestEvaluation {
    param(
        [Parameter(Mandatory = $true)][AllowEmptyString()][string]$Serial,
        [Parameter(Mandatory = $true)][string]$TypedText,
        [long]$ExpectedCapacity = 65536
    )
    $milestones = [ordered]@{}
    $notes = [System.Collections.Generic.List[string]]::new()
    function Set-Milestone([string]$Name, [bool]$Passed, [string]$Detail) {
        $milestones[$Name] = [ordered]@{ passed = $Passed; detail = $Detail }
    }

    $ready = $Serial.IndexOf('C166-ORDINARY-READY app=ManagedNotes render=PASS')
    $surface = [regex]::Match($Serial, '(?m)^\[C150-SURFACE\] action=create appId=com\.guidexos\.apps\.managed\.notes .*result=PASS')
    $priv = $Serial.Contains('[PRIV] foundation=valid')
    Set-Milestone 'M2' ($priv -and $ready -ge 0 -and $surface.Success) 'production kernel foundation, Notes surface and C166 ordinary image markers'

    $initialize = @([regex]::Matches($Serial, '(?m)^\[NATIVEAOT-HEAP\] action=initialize count=(?<count>[0-9A-F]{16}) base=(?<base>[0-9A-F]{16}) bytes=(?<bytes>[0-9A-F]{16}) reason=initial-managed-thread-attachment\r?$'))
    $initOk = $initialize.Count -eq 1 -and (ConvertFrom-R3A4Hex $initialize[0].Groups['count'].Value) -eq 1 -and
        (ConvertFrom-R3A4Hex $initialize[0].Groups['bytes'].Value) -eq $ExpectedCapacity
    Set-Milestone 'M3' $initOk "initialize markers=$($initialize.Count)"
    $arenaBase = if ($initialize.Count -ge 1) { ConvertFrom-R3A4Hex $initialize[0].Groups['base'].Value } else { 0 }

    # Telemetry integrity across every line.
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

    # M4: the Notes window was created and rendered.
    Set-Milestone 'M4' ($surface.Success -and $ready -ge 0) 'C150 surface create and C166-ORDINARY-READY render=PASS'

    # M5: arena state after Notes launch: the last telemetry line after the
    # ready marker and before the first interaction (pointer or key) line.
    $interaction = [regex]::Match($Serial, '(?m)^\[(?:C138-NATIVE-INPUT|C116-NATIVE-INPUT|C156-NATIVE-INPUT)\]')
    $interactionOffset = if ($interaction.Success) { $interaction.Index } else { $Serial.Length }
    $afterLaunch = @($stats | Where-Object { $_.Offset -gt $ready -and $_.Offset -lt $interactionOffset } | Select-Object -Last 1)
    $m5 = $integrity -and $ready -ge 0 -and $afterLaunch.Count -eq 1
    Set-Milestone 'M5' $m5 $(if ($afterLaunch.Count -eq 1) { "consumed=$($afterLaunch[0].Consumed) remaining=$($afterLaunch[0].Remaining) highWater=$($afterLaunch[0].HighWater)" } else { 'no telemetry line between Notes render and first input' })

    # M6/M7: every typed character was delivered by the kernel and changed the
    # Notes document by exactly one character at the caret.
    $notesLines = @(Get-R3A4NotesInputLines $Serial | Where-Object Kind -eq 'key-char')
    $delivered = $true; $processed = $true
    $previous = $null
    $cursorSearch = 0
    for ($i = 0; $i -lt $TypedText.Length; $i++) {
        $code = [int][char]$TypedText[$i]
        $kernel = [regex]::Match($Serial.Substring($cursorSearch), ('(?m)^\[C116-NATIVE-INPUT\] kind=key-char value={0:X8} shift=[0-9A-F]{{8}} result=PASS\r?$' -f $code))
        if (-not $kernel.Success) { $delivered = $false; $notes.Add("no kernel key-char delivery for '$($TypedText[$i])'"); break }
        $cursorSearch += $kernel.Index + $kernel.Length
        $line = @($notesLines | Where-Object Value -eq $code | Where-Object { $null -eq $previous -or $_.Seq -gt $previous.Seq } | Select-Object -First 1)
        if ($line.Count -ne 1) { $processed = $false; $notes.Add("no Notes editor line for '$($TypedText[$i])'"); break }
        $l = $line[0]
        $ok = $l.Route -eq 'changed' -and $l.Active -eq 'document' -and $l.Focused
        if ($null -ne $previous) { $ok = $ok -and $l.Length -eq ($previous.Length + 1) -and $l.Caret -eq ($previous.Caret + 1) }
        elseif ($l.Caret -lt 1 -or $l.Length -lt 1) { $ok = $false }
        if (-not $ok) { $processed = $false; $notes.Add("Notes line seq=$($l.Seq) route=$($l.Route) active=$($l.Active) len=$($l.Length) caret=$($l.Caret)") }
        $previous = $l
    }
    $textOk = $false
    if ($processed -and $null -ne $previous -and $null -ne $previous.Text) {
        $textOk = $previous.Truncated -or $previous.Text.Contains($TypedText)
        if (-not $textOk) { $processed = $false; $notes.Add("final document text [$($previous.Text)] lacks '$TypedText'") }
    }
    Set-Milestone 'M6' $delivered "kernel key-char deliveries for '$TypedText'"
    Set-Milestone 'M7' ($delivered -and $processed) $(if ($null -ne $previous) { "final len=$($previous.Length) caret=$($previous.Caret) text=[$($previous.Text)]" } else { 'no Notes editor evidence' })

    # M8: high-water and remaining capacity at the end of the log.
    $final = @($stats | Select-Object -Last 1)
    $m8 = $integrity -and $final.Count -eq 1 -and $final[0].Offset -gt $interactionOffset
    Set-Milestone 'M8' $m8 $(if ($final.Count -eq 1) { "consumed=$($final[0].Consumed) remaining=$($final[0].Remaining) highWater=$($final[0].HighWater) enters=$($final[0].Enters) returns=$($final[0].Returns) arrays=$($final[0].ArrayAllocations) suppressed=$($final[0].Suppressed)" } else { 'no telemetry' })

    # M10: no allocation failure or fault markers in the serial log.
    $failFast = @($stats | Where-Object { $_.Phase -eq 'failfast' -or $_.OutOfMemory -ne 0 })
    $faults = @('[PageFault]', '[GPF]', '[CPU-FATAL]', '[TLB] Unhandled', '[KERNEL] ERROR:') | Where-Object { $Serial.Contains($_) }
    Set-Milestone 'M10' ($failFast.Count -eq 0 -and @($faults).Count -eq 0 -and $integrity) "failfast/oom lines=$($failFast.Count) fault markers=$(@($faults).Count) telemetryIntegrity=$integrity"

    $firstIncomplete = @($milestones.Keys | Where-Object { -not $milestones[$_].passed } | Select-Object -First 1)
    return [pscustomobject]@{
        Milestones = $milestones
        FirstIncomplete = if ($firstIncomplete.Count -eq 1) { $firstIncomplete[0] } else { $null }
        AfterLaunch = if ($afterLaunch.Count -eq 1) { $afterLaunch[0] } else { $null }
        Final = if ($final.Count -eq 1) { $final[0] } else { $null }
        TelemetryLines = $stats.Count
        TelemetryIntegrity = $integrity
        NotesInputLines = @(Get-R3A4NotesInputLines $Serial)
        Notes = @($notes)
    }
}
