<#
RECOVERY3-R3A5 hosted qualification: per-event managed allocation repair,
Notes document evidence, pointer-runner settling and guest predicates.

  A. Surface reuse: GuideXosHost.TryGetSurface returns one bounded, per-window
     surface reset to its fresh state; nothing else changes ownership.
  B. Hosted arena accounting on the real ManagedMain entry with the production
     feature set: pointer moves, clicks and key characters retain 0 bytes and
     the document changes exactly. Unless -SkipBaseline, the same harness on
     the R3A4 source (temporary detached worktree) shows the 64 bytes per
     callback the R3A4 guest measured.
  C. Notes document evidence: compiled only under the R3A4 evidence define,
     called from the R3A4 hook (ManagedNotes.cs unchanged), allocation-free,
     at most 127 bytes, read-only.
  D. Telemetry heartbeat: bounded, inside the telemetry block, never
     allocates; the R3A4 limits are unchanged.
  E. Pointer runner: synthetic settle/missing-report/bounds/key tests, and
     the runner uses them.
  F. R3A5 guest predicates: a consistent synthetic run passes M1-M13 and
     each mutant is rejected at the expected milestone.
  G. With -CandidateRoot: the R3A4 build gate and R3A3 launch-profile gate
     accept the candidate, the ELF carries the R3A5 evidence, and the
     qualification manifest records the pinned toolset and 64 KiB arena.

Prints DOTNET_R3A5_HOSTED=PASS|FAIL total_checks=N failures=M.
#>
param(
    [string]$CandidateRoot = '',
    [string]$BaselineRevision = 'eb6c94a425da901ff0cc472dc5a4c0a466582e8e',
    [switch]$SkipBaseline,
    [string]$ScratchRoot = ''
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if ($PSVersionTable.PSEdition -ne 'Core') { throw 'Requires PowerShell Core.' }

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
. (Join-Path $repo 'scripts\dotnet\r3a5-guest-predicates.ps1')
. (Join-Path $repo 'scripts\dotnet\r3a4-production-build-gate.ps1')
. (Join-Path $repo 'scripts\dotnet\c188-production-profile-gate.ps1')
if ([string]::IsNullOrWhiteSpace($ScratchRoot)) {
    $ScratchRoot = Join-Path ([System.IO.Path]::GetTempPath()) ('r3a5-hosted-' + [guid]::NewGuid().ToString('N'))
}
$null = New-Item -ItemType Directory -Force -Path $ScratchRoot

$script:checks = 0
$script:failures = [System.Collections.Generic.List[string]]::new()
function Check([string]$Name, [bool]$Condition, [string]$Detail = '') {
    $script:checks++
    if ($Condition) { Write-Output "  ok   $Name" }
    else { $script:failures.Add($Name); Write-Output "  FAIL $Name $Detail" }
}
function Read-Source([string]$Relative) {
    return [System.IO.File]::ReadAllText((Join-Path $repo $Relative)).Replace("`r`n", "`n")
}

# ------------------------------------------------------- A. surface reuse
Write-Output 'A. per-window surface reuse'
$hostSource = Read-Source 'samples\managed\HostLogProof\GuideXos\GuideXosHost.cs'
$surfaceSource = Read-Source 'samples\managed\HostLogProof\GuideXos\GuideXosSurface.cs'
$tryGet = [regex]::Match($hostSource, '(?s)public GuideXosResult TryGetSurface\(ulong window, out GuideXosSurface surface\)\n    \{.*?\n    \}\n').Value
Check 'TryGetSurface found' ($tryGet.Length -gt 0)
Check 'TryGetSurface allocates only on a cache miss' (
    ([regex]::Matches($tryGet, '\bnew\b')).Count -eq 1 -and $tryGet -match '(?s)for \(int index = 0; index < SurfaceCacheCapacity; index\+\+\).*?return GuideXosResult\.Success;.*?surface = new GuideXosSurface\(this, window\);')
Check 'a cached surface is reset before it is handed out' ($tryGet -match '(?s)surface = _surfaces\[index\];\s*surface\.ResetRenderState\(\);\s*return GuideXosResult\.Success;')
Check 'the cache is bounded (8 windows, oldest slot replaced)' (
    $hostSource -match 'private const int SurfaceCacheCapacity = 8;' -and
    $tryGet -match '_surfaceReplaceIndex = \(slot \+ 1\) % SurfaceCacheCapacity;')
Check 'capability and zero-window checks still precede any reuse' ($tryGet -match '(?s)if \(!HasCapability\(GuideXosCapability\.Surface\) \|\| window == 0u\)\s*\{\s*return GuideXosResult\.CapabilityUnavailable;\s*\}\s*for')
$reset = [regex]::Match($surfaceSource, '(?s)internal void ResetRenderState\(\)\n    \{.*?\n    \}\n').Value
$fields = @([regex]::Matches($surfaceSource, '(?m)^    private (?!readonly)(?:bool|int) (_[A-Za-z]+);') | ForEach-Object { $_.Groups[1].Value })
Check "ResetRenderState restores every mutable render field ($($fields.Count))" (
    $fields.Count -eq 7 -and @($fields | Where-Object { $reset -notmatch [regex]::Escape($_) + ' = (false|0);' }).Count -eq 0)
Check 'ResetRenderState clears the proof-only render trace' ($reset -match '(?s)#if GUIDEXOS_PROOF_CONTROL\s*C171RenderTrace = false;\s*#endif')
Check 'TryCreateSurface still returns a new, uncached surface' ($hostSource -match '(?s)public GuideXosResult TryCreateSurface\(.*?surface = new GuideXosSurface\(this, window\);\s*return GuideXosResult\.Success;')
Check 'GuideXosHost remains a private-constructor singleton' ($hostSource -match 'private GuideXosHost\(\)' -and ([regex]::Matches($hostSource, 'new\(\);')).Count -eq 2)
$callers = @(Get-ChildItem -LiteralPath (Join-Path $repo 'samples\managed\HostLogProof') -Recurse -Filter *.cs |
    Where-Object { $_.Name -notlike '*Tests.cs' } | Select-String -CaseSensitive -Pattern 'TryGetSurface\(' | Where-Object { $_.Line -notmatch 'public GuideXosResult TryGetSurface' })
Check "every production TryGetSurface caller obtains it at a callback entry (input, action, resize; $($callers.Count) sites)" (
    $callers.Count -eq 21 -and @($callers | Where-Object { $_.Line -notmatch '^\s*(if \()?\s*host\.TryGetSurface\((s_window|_window), out GuideXosSurface surface\)' }).Count -eq 0)

# ---------------------------------------------- B. hosted arena accounting
Write-Output 'B. hosted per-callback arena accounting (ManagedMain, production feature set)'
function Invoke-ArenaHarness([string]$Root, [string]$Name, [string[]]$Arguments) {
    $artifacts = Join-Path $ScratchRoot $Name
    $output = (& dotnet run --project (Join-Path $Root 'samples\host\NotesArenaR3A5\NotesArenaR3A5.csproj') -c Release --artifacts-path $artifacts -- @Arguments 2>&1 | Out-String)
    return [pscustomobject]@{ Exit = $LASTEXITCODE; Output = $output }
}
function Get-HarnessValue([string]$Output, [string]$Pattern) {
    $m = [regex]::Match($Output, $Pattern)
    if ($m.Success) { return $m.Groups[1].Value } else { return $null }
}
$current = Invoke-ArenaHarness $repo 'arena-current' @('--expect-allocation-free-pointer')
$o = $current.Output
Write-Output (($o -split "`n" | Where-Object { $_ -match '^R3A5-NOTES-ARENA' }) -join "`n" | ForEach-Object { $_ -replace '(?m)^', '    ' })
Check 'harness passes on the repaired source' ($current.Exit -eq 0 -and $o -match 'R3A5-NOTES-ARENA-HOSTED cases=\d+ failures=0 result=PASS')
Check 'Notes launches through ManagedMain with one window' ($o -match 'launch rc=0 bytes=\d+ windows=1')
Check '64 pointer moves retain 0 bytes' ($o -match 'pointerMove events=64 totalBytes=0 minBytes=0 maxBytes=0')
Check 'editor click (down/up) retains 0 bytes and focuses the document' ($o -match 'click downBytes=0 upBytes=0' -and $o -notmatch 'FAIL click-focused-document')
Check '16 key characters retain 0 bytes, including the document change' ($o -match 'keyChar events=16 totalBytes=0 minBytes=0 maxBytes=0')
Check 'pointer moves after typing retain 0 bytes' ($o -match 'postTypingPointerMove events=16 totalBytes=0')
Check 'document evidence shows the exact typed text at the caret within the 127-byte log bound' (
    $o -match 'lastEvidence=R3A5-NOTES-DOC n=16 k=c v=116 r=changed a=doc f=1 len=\d+ caret=\d+ pre=\[[^\]]*R3A5 Notes Input\] bytes=(\d+)' -and [int]$Matches[1] -le 127)
Check 'the R3A4 evidence line never reaches the host log on the fixture document' ($o -match 'r3a4EvidenceLines=0 ')
Check 'a relaunched Notes window costs one surface (64 B) on its first callback, then nothing' ($o -match 'postRelaunchPointerMove rc=0 bytes=64')
$relaunch = Get-HarnessValue $o 'relaunchBytes=(\d+)'
Check 'per-instance launch cost is measured' ($null -ne $relaunch -and [long]$relaunch -gt 30000) "relaunchBytes=$relaunch"
if (-not $SkipBaseline) {
    $worktree = Join-Path $ScratchRoot 'baseline-worktree'
    $null = & git -C $repo worktree add --detach $worktree $BaselineRevision 2>&1
    try {
        $harnessTarget = Join-Path $worktree 'samples\host\NotesArenaR3A5'
        $null = New-Item -ItemType Directory -Force -Path $harnessTarget
        Copy-Item -LiteralPath (Join-Path $repo 'samples\host\NotesArenaR3A5\NotesArenaR3A5.csproj'), (Join-Path $repo 'samples\host\NotesArenaR3A5\Program.cs') -Destination $harnessTarget
        $baseline = Invoke-ArenaHarness $worktree 'arena-baseline' @()
        $b = $baseline.Output
        Write-Output (($b -split "`n" | Where-Object { $_ -match '^R3A5-NOTES-ARENA-HOSTED (pointerMove|click|keyChar|postTyping)' }) -join "`n" | ForEach-Object { $_ -replace '(?m)^', '    baseline ' })
        Check 'baseline (R3A4 source): every pointer move retains exactly 64 bytes' ($b -match 'pointerMove events=64 totalBytes=4096 minBytes=64 maxBytes=64')
        Check 'baseline (R3A4 source): click and every key character retain 64 bytes each' ($b -match 'click downBytes=64 upBytes=64' -and $b -match 'keyChar events=16 totalBytes=1024 minBytes=64 maxBytes=64')
        Check 'baseline (R3A4 source): no caret-relative document evidence exists' ($b -match 'FAIL doc-line-per-char')
    } finally {
        $null = & git -C $repo worktree remove --force $worktree 2>&1
    }
    Check 'baseline worktree removed' (-not (Test-Path -LiteralPath $worktree))
} else {
    Write-Output '  (-SkipBaseline: R3A4 A/B not run)'
}

# ---------------------------------------------- C. Notes document evidence
Write-Output 'C. Notes document evidence'
$r3a5 = Read-Source 'samples\managed\HostLogProof\Applications\ManagedNotesR3A5.cs'
$r3a4 = Read-Source 'samples\managed\HostLogProof\Applications\ManagedNotesR3A4.cs'
$code5 = $r3a5 -replace '(?m)//.*$', ''
Check 'evidence compiles only under HOSTLOGPROOF_R3A4_NOTES_INPUT_EVIDENCE' ($r3a5.StartsWith('#if HOSTLOGPROOF_R3A4_NOTES_INPUT_EVIDENCE') -and $r3a5.TrimEnd().EndsWith('#endif'))
Check 'evidence is called first from the R3A4 hook' ($r3a4 -match '(?s)GuideXosControlHostResult routeResult\)\n    \{\n(?:\s*//[^\n]*\n)*\s*LogR3A5NotesDocument\(host, input, routeResult\);')
Check 'ManagedNotes.cs keeps only the R3A4 hook (diff vs R3A2 is 3+/0-)' (
    ((& git -C $repo diff --numstat '409a95872897c146e02aabdf96edd85bce7c6f93' -- samples/managed/HostLogProof/Applications/ManagedNotes.cs) -join '') -match '^3\s+0\s')
Check 'evidence is allocation-free' ($code5 -match 'stackalloc byte\[R3A5DocumentEvidenceLineBytes\]' -and $code5.Contains('TryCopyUtf8To(text, out int written)') -and
    $code5 -notmatch '\bnew\b|\.Text\b|ToString\(|ToUtf8\(|\$"|string\s|Encoding\.')
Check 'evidence line is bounded to the 127-byte host log limit' ($code5 -match 'R3A5DocumentEvidenceLineBytes = 127' -and $code5 -match 'int room = R3A5DocumentEvidenceLineBytes - position - 7;')
Check 'evidence is bounded to 48 keyboard events and 32 bytes before the caret' ($code5 -match 'R3A5DocumentEvidenceLimit = 48' -and $code5 -match 'R3A5DocumentEvidencePreBytes = 32')
Check 'evidence never changes Notes state or routing' ($code5 -notmatch '_textArea\.(Handle|Set|Focus|Blur|Insert|Delete|Paste|Cut|Undo|Redo)|_mainControlHost\.(Handle|Try|Focus)')
$hostLimit = [regex]::Match($hostSource, '(?s)#else\s*const int maximumMessageLength = (\d+);')
Check 'production host log bound is 127 bytes' ($hostLimit.Success -and $hostLimit.Groups[1].Value -eq '127')

# ------------------------------------------------- D. telemetry heartbeat
Write-Output 'D. heap telemetry heartbeat'
$platform = Read-Source 'tools\dotnet\runtime-pack\src\platform\guidexos_nativeaot_platform.cpp'
$impl = [regex]::Match($platform, '(?ms)^constexpr uint32_t kHeapTelemetryLineLimit.*?^void guideXosHeapTelemetryOnFailFast.*?^}\n').Value
Check 'heartbeat every 16 telemetry points, with the R3A4 limits unchanged' (
    $impl -match 'kHeapTelemetryHeartbeatPoints = 16u' -and $impl -match 'kHeapTelemetryLineLimit = 256u' -and $impl -match 'kHeapTelemetryAlwaysReport = 4u')
Check 'heartbeat only relaxes suppression and stays under the line limit' (
    $impl -match '(?s)const bool heartbeat =\s*\(g_heapTelemetryEnters \+ g_heapTelemetryReturns\) %\s*kHeapTelemetryHeartbeatPoints == 0u;\s*if \(g_heapTelemetryLines >= kHeapTelemetryLineLimit \|\|\s*\(!changed && !heartbeat &&')
Check 'heartbeat code does not allocate' (($impl -replace '(?m)//.*$', '') -notmatch '\bnew\b|malloc|RhpNew|RhpGcAlloc|Alloc\(')
$telemetryStart = $platform.IndexOf('constexpr uint32_t kHeapTelemetryHeartbeatPoints')
$blockStart = $platform.LastIndexOf('#if defined(GUIDEXOS_NATIVEAOT_HEAP_TELEMETRY)', $telemetryStart)
$blockEnd = $platform.IndexOf("#endif", $platform.IndexOf('void guideXosHeapTelemetryOnFailFast', $telemetryStart))
Check 'heartbeat lies inside the heap-telemetry block' ($blockStart -ge 0 -and $blockStart -lt $telemetryStart -and $blockEnd -gt $telemetryStart)

# ------------------------------------------------------- E. pointer runner
Write-Output 'E. pointer runner'
$pointerTest = (& python (Join-Path $repo 'scripts\dotnet\test-recovery3-pointer.py') 2>&1 | Out-String)
$pointerLine = [regex]::Match($pointerTest, 'R3A5-POINTER-RUNNER cases=(\d+) failures=(\d+) result=(\w+)')
Check 'synthetic pointer/key runner tests pass' ($LASTEXITCODE -eq 0 -and $pointerLine.Success -and $pointerLine.Groups[3].Value -eq 'PASS') $pointerTest
Write-Output "    $($pointerLine.Value)"
$runner = Read-Source 'scripts\dotnet\run-recovery3-qac-guest.py'
Check 'runner imports the tested pointer module' ($runner.Contains('import recovery3_pointer as rp'))
Check 'runner steers only from settled reports with an expected end' (
    $runner.Contains('wait_pointer_settled("interaction-pointer-moved", start, 20, quiet, expected)') -and
    $runner.Contains('dx, dy = rp.plan_move(cursor, target)') -and $runner.Contains('rp.settle_state(reports, expected)'))
Check 'runner never clicks unless the settled guest report is on target' ($runner -match '(?s)require\(rp\.within\(cursor, target\).*?\n    start = len\(serial_text\(\)\)\n    input_events\(\[\{"type": "btn"')
Check 'runner corrections are bounded (3 attempts, bounded delta)' ($runner.Contains('for _attempt in range(3):') -and $runner.Contains('rp.plan_move('))
Check 'runner types capitals as Shift chords and waits for Notes document evidence' (
    $runner.Contains('input_events(rp.key_events(character))') -and $runner.Contains('pattern = rp.document_evidence_pattern(character)'))
Check 'runner pointer exercise is bounded and settles each move' ($runner -match 'require\(0 < moves <= 32 and 0 < step <= rp\.STEP' -and
    $runner.Contains('wait_pointer_settled(f"interaction-exercise-{index}", start, 20, quiet, expected)'))

# ------------------------------------------------- F. R3A5 guest predicates
Write-Output 'F. R3A5 guest predicates (M1-M13)'
$base = 0x1001EA580
function Stat([string]$Phase, [int]$Seq, [uint64]$Consumed, [uint64]$High, [int]$Enters, [int]$Returns, [string]$Context = 'arena', [uint64]$Oom = 0) {
    $cursor = $base + $Consumed
    return ('[NATIVEAOT-HEAP-STAT] phase={0} seq={1:X16} enters={2:X16} returns={3:X16} context={4} base={5:X16} capacity={6:X16} cursor={7:X16} consumed={8:X16} remaining={9:X16} highWater={10:X16} arrayAllocations={11:X16} outOfMemory={12:X16} contractFailures={13:X16} suppressed={14:X16} reason={15:X16} live=unmeasured reclaim=none' -f
        $Phase, $Seq, $Enters, $Returns, $Context, $base, 65536, $cursor, $Consumed, (65536 - $Consumed), $High, 79, $Oom, 0, 0, 0)
}
function Pointer([int]$X, [int]$Y) { return ('[C138-NATIVE-INPUT] kind=pointer-move x={0:X8} y={1:X8} result=PASS' -f $X, $Y) }
$typed = 'R3A5 Notes Input'
function Add-Stat([string]$Phase) {
    $script:sSeq++
    if ($script:sValue -gt $script:sHigh) { $script:sHigh = $script:sValue }
    $script:sLines.Add((Stat $Phase $script:sSeq $script:sValue $script:sHigh $script:sEnters $script:sReturns))
}
# One managed callback: enter/return points; a telemetry line when consumed
# changes or on the 16-point heartbeat (the runtime's emission contract).
function Add-Callback([uint64]$Growth) {
    $script:sEnters++; $script:sReturns++
    $script:sValue += $Growth
    if ($Growth -ne 0 -or (($script:sEnters + $script:sReturns) % 16) -eq 0) { Add-Stat 'return' }
}
function New-SyntheticRun([uint64]$PointerGrowth = 0, [uint64]$KeyGrowth = 0, [int]$ExerciseMoves = 24) {
    $script:sLines = [System.Collections.Generic.List[string]]::new()
    $script:sSeq = 0; $script:sHigh = [uint64]0; $script:sValue = [uint64]0; $script:sEnters = 0; $script:sReturns = 0
    $script:sLines.Add('[PRIV] foundation=valid cpu=0 gdt=7')
    $script:sLines.Add('[NATIVEAOT-HEAP] action=initialize count=0000000000000001 base=00000001001EA580 bytes=0000000000010000 reason=initial-managed-thread-attachment')
    $script:sEnters = 1; Add-Stat 'enter'
    $script:sReturns = 1; $script:sValue = 13832; Add-Stat 'return'
    $script:sLines.Add('[C150-SURFACE] action=create appId=com.guidexos.apps.managed.notes generation=00000001 window=000003E8 result=PASS')
    $script:sLines.Add('[C102-MANAGED-OUTPUT] C166-ORDINARY-READY app=ManagedNotes render=PASS')
    $script:sEnters = 2; $script:sReturns = 2; $script:sValue = 58608; Add-Stat 'return'
    $script:sLines.Add('[KERNEL] Entering main loop (waiting for input)...')
    foreach ($p in @(@(301, 156), @(301, 157), @(261, 157), @(221, 157), @(181, 157), @(141, 157), @(101, 157), @(100, 157), @(100, 117), @(100, 100))) {
        Add-Callback $PointerGrowth; $script:sLines.Add((Pointer $p[0] $p[1]))
    }
    # Click: Notes logs focus inside the pointer-down callback, before its
    # telemetry return line; then pointer-up.
    $script:sLines.Add('[C102-MANAGED-OUTPUT] C120-POINTER target=document result=PASS')
    Add-Callback $PointerGrowth
    Add-Callback $PointerGrowth
    $len = 95; $caret = 15; $pre = 'Line 00.Line 01'
    for ($i = 0; $i -lt $typed.Length; $i++) {
        $c = $typed[$i]; $len++; $caret++; $pre = $pre + $c
        if ($pre.Length -gt 32) { $pre = $pre.Substring($pre.Length - 32) }
        $script:sLines.Add(('[C102-MANAGED-OUTPUT] R3A5-NOTES-DOC n={0} k=c v={1} r=changed a=doc f=1 len={2} caret={3} pre=[{4}]' -f ($i + 1), [int]$c, $len, $caret, $pre))
        Add-Callback $KeyGrowth
        $script:sLines.Add(('[C116-NATIVE-INPUT] kind=key-char value={0:X8} shift={1:X8} result=PASS' -f [int]$c, $(if ([char]::IsUpper($c)) { 1 } else { 0 })))
    }
    for ($i = 0; $i -lt $ExerciseMoves; $i++) {
        Add-Callback $PointerGrowth; $script:sLines.Add((Pointer $(if ($i % 2 -eq 0) { 120 } else { 100 }) 100))
    }
    $script:sEnters++; $script:sReturns++; Add-Stat 'return'
    return ($script:sLines -join "`n")
}
$summaryGood = [pscustomobject]@{
    artifactSha256 = [pscustomobject]@{ kernel = 'AA'; ramdisk = 'BB' }
    events = @('exclusive-qac-lane-verified', 'guest-resumed', 'interaction-start', 'interaction-complete', 'stability-window-passed', 'host-qmp-quit-sent') | ForEach-Object { [pscustomobject]@{ event = $_ } }
    failure = $null; qacReservationReleased = $true; qacCliExitCode = 0
}
function Evaluate([string]$Serial, [object]$Summary = $summaryGood, [int]$Stability = 45) {
    return Get-R3A5GuestEvaluation -Serial $Serial -TypedText $typed -Summary $Summary -ExpectedKernelSha256 'aa' -ExpectedRamdiskSha256 'bb' -ManifestStabilitySeconds $Stability
}
$good = New-SyntheticRun
$eval = Evaluate $good
Check 'a consistent synthetic run passes M1-M13' ($null -eq $eval.FirstIncomplete) ("first=$($eval.FirstIncomplete) " + (($eval.Notes) -join '; '))
Check 'readings: after launch 58,608 B, navigation and exercise deltas 0' (
    $null -ne $eval.Readings.AfterLaunch -and $eval.Readings.AfterLaunch.Consumed -eq 58608 -and $eval.NavigationDelta -eq 0 -and
    $eval.ExerciseDelta -eq 0 -and $eval.TypingDelta -eq 0 -and $eval.ExerciseReports -eq 24 -and $eval.NavigationReports -eq 10)
function Expect-Mutant([string]$Name, [string]$Milestone, [string]$Serial, [object]$Summary = $summaryGood, [int]$Stability = 45) {
    $result = Evaluate $Serial $Summary $Stability
    Check "mutant rejected at $Milestone : $Name" ($result.FirstIncomplete -eq $Milestone) "first=$($result.FirstIncomplete) $($result.Notes -join '; ')"
}
Expect-Mutant 'staged kernel hash differs' 'M1' $good ([pscustomobject]@{ artifactSha256 = [pscustomobject]@{ kernel = 'CC'; ramdisk = 'BB' }; events = $summaryGood.events; failure = $null; qacReservationReleased = $true; qacCliExitCode = 0 })
Expect-Mutant 'second heap initialize' 'M2' ($good + "`n[NATIVEAOT-HEAP] action=initialize count=0000000000000002 base=00000001001EA580 bytes=0000000000010000 reason=initial-managed-thread-attachment")
Expect-Mutant 'Notes never rendered' 'M3' ($good.Replace('C166-ORDINARY-READY app=ManagedNotes render=PASS', 'C166-ORDINARY-READY app=ManagedNotes render=FAIL'))
Expect-Mutant 'pointer settled off target (101,104)' 'M5' ([regex]::new([regex]::Escape((Pointer 100 100))).Replace($good, (Pointer 101 104), 1))
Expect-Mutant 'click did not focus the document' 'M6' ($good.Replace('C120-POINTER target=document result=PASS', 'C120-POINTER result=FAIL'))
Expect-Mutant 'kernel ignored a key' 'M7' ($good.Replace('kind=key-char value=00000020 shift=00000000 result=PASS', 'kind=key-char value=00000020 shift=00000000 result=IGNORED'))
Expect-Mutant 'a character was ignored by the editor' 'M8' ($good.Replace('n=3 k=c v=65 r=changed', 'n=3 k=c v=65 r=ignored'))
Expect-Mutant 'document length did not advance' 'M8' ([regex]::Replace($good, 'n=5 k=c v=32 r=changed a=doc f=1 len=(\d+)', { param($m) 'n=5 k=c v=32 r=changed a=doc f=1 len=' + ([int]$m.Groups[1].Value - 1) }))
Expect-Mutant 'wrong character inserted' 'M8' ($good.Replace('Notes Input]', 'Notes Inpvt]'))
Expect-Mutant 'input routed to another control' 'M8' ($good.Replace('n=1 k=c v=82 r=changed a=doc', 'n=1 k=c v=82 r=changed a=ctl'))
Expect-Mutant 'pointer callbacks retain 64 bytes each (R3A4 behavior)' 'M9' (New-SyntheticRun -PointerGrowth 64)
Expect-Mutant 'no pointer exercise after typing' 'M9' (New-SyntheticRun -ExerciseMoves 0)
Expect-Mutant 'stability window not completed' 'M11' $good ([pscustomobject]@{ artifactSha256 = $summaryGood.artifactSha256; events = @($summaryGood.events | Where-Object { $_.event -ne 'stability-window-passed' }); failure = $null; qacReservationReleased = $true; qacCliExitCode = 0 })
Expect-Mutant 'stability window shorter than 45 s' 'M11' $good $summaryGood 30
$lastSeq = ([regex]::Matches($good, 'NATIVEAOT-HEAP-STAT\] phase=\w+ seq=([0-9A-F]{16})') | Select-Object -Last 1).Groups[1].Value
Expect-Mutant 'allocation fail-fast reported' 'M12' ($good + "`n" + (Stat 'failfast' ([Convert]::ToInt32($lastSeq, 16) + 1) 58608 58608 90 89 'arena' 1))
Expect-Mutant 'page fault in the log' 'M12' ($good + "`n[PageFault] at 0x0")
Expect-Mutant 'QAC lane not released' 'M13' $good ([pscustomobject]@{ artifactSha256 = $summaryGood.artifactSha256; events = $summaryGood.events; failure = $null; qacReservationReleased = $false; qacCliExitCode = 0 })
$keyGrowth = Evaluate (New-SyntheticRun -KeyGrowth 32)
Check 'per-character growth is measured and reported, not hidden in M9' ($keyGrowth.TypingDelta -eq (32 * $typed.Length) -and $keyGrowth.ExerciseDelta -eq 0 -and $keyGrowth.Milestones['M9'].passed)

# ---------------------------------------------------------- G. candidate
Write-Output 'G. candidate'
if (-not [string]::IsNullOrWhiteSpace($CandidateRoot)) {
    $lockPath = Join-Path $repo 'tools\dotnet\msvc-toolset.lock.json'
    $elf = Join-Path $CandidateRoot 'nativeaot\artifacts\HostLogProof.elf'
    $violations = @(Test-R3A4ProductionBuild -BuildRoot $CandidateRoot -LockPath $lockPath)
    Check 'R3A4 build gate (pinned 14.51.36231, telemetry, 64 KiB) accepts the candidate' ($violations.Count -eq 0) ($violations -join ',')
    $launch = @(Test-C188ProductionLaunchProfile -ElfPath $elf -RuntimePackManifestPath (Join-Path $CandidateRoot 'runtime-pack\runtime-pack.manifest.json'))
    Check 'R3A3 launch-profile gate accepts the candidate' ($launch.Count -eq 0) ($launch -join ',')
    $ascii = [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($elf))
    Check 'ELF carries the R3A5 document evidence and the R3A4 line' ($ascii.Contains('R3A5-NOTES-DOC n=') -and $ascii.Contains('R3A4-NOTES-INPUT seq='))
    $qual = Get-Content -LiteralPath (Join-Path $CandidateRoot 'production-nativeaot-qualification.json') -Raw | ConvertFrom-Json
    Check 'qualification manifest: PASS, both gates, pinned toolset, 64 KiB arena, ELF hash' (
        $qual.result -eq 'PASS' -and $qual.launchProfileGate -eq 'PASS' -and $qual.r3a4BuildGate -eq 'PASS' -and
        $qual.msvcToolset.vcToolsVersion -eq '14.51.36231' -and $qual.msvcToolset.peLinkerVersion -eq '14.51' -and
        [long]$qual.managedHeapBytes -eq 65536 -and $qual.managedHeapConfiguration -eq 'Primary64KiB' -and
        $qual.elfSha256 -eq (Get-FileHash -LiteralPath $elf -Algorithm SHA256).Hash)
} else {
    Write-Output '  (no -CandidateRoot: candidate checks not run)'
}

Remove-Item -LiteralPath $ScratchRoot -Recurse -Force -ErrorAction SilentlyContinue
$result = if ($script:failures.Count -eq 0) { 'PASS' } else { 'FAIL' }
Write-Output "DOTNET_R3A5_HOSTED=$result total_checks=$($script:checks) failures=$($script:failures.Count)"
if ($script:failures.Count -ne 0) { exit 1 }
