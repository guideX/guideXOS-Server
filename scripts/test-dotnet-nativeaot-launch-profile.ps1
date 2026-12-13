<#
RECOVERY3-R3A3 hosted qualification: production NativeAOT launch profile.

Proves, without a guest:
  A. the production builder selects the C166 ordinary build, the C155 session
     feature, the persistent lifecycle and the default Primary64KiB arena, and
     runs the launch-profile gate after every build (and mutants are caught);
  B. managed and kernel C155-C163 feature selections agree;
  C. in ManagedNotes the first-launch proof suites are compiled out exactly
     when HOSTLOGPROOF_C166_ORDINARY_BUILD is defined, while the C155 arming
     path stays compiled in;
  D. the ELF/runtime-pack gate rejects the failed R3A image and the R33
     diagnostic image, rejects synthetic heap/lifecycle/proof-marker mutants,
     and (with -CandidateRoot) accepts a new production build;
  E. the hosted allocation demand of the C155 proof suite (measured with the
     real suite code) cannot fit in the arena alongside the ordinary workload;
  F. the runtime pack, kernel and runtime/ sources are unchanged from the
     R3A2 revision, and arena exhaustion still fail-fasts with reason 6.

Prints DOTNET_NATIVEAOT_LAUNCH_PROFILE_HOSTED=PASS|FAIL total_checks=N.
#>
param(
    [string]$R3AElf = 'E:\dev\guideXOSServer_DOTNET_SUPPORT\out\dotnet\c188-external-app-identity\recovery3-r3a-nativeaot-20261205T061012Z\nativeaot\artifacts\HostLogProof.elf',
    [string]$R3ARuntimePackManifest = 'E:\dev\guideXOSServer_DOTNET_SUPPORT\out\dotnet\c188-external-app-identity\recovery3-r3a-nativeaot-20261205T061012Z\runtime-pack\runtime-pack.manifest.json',
    [string]$R33Elf = 'E:\CodexArtifacts\guideXOSServerV1.1_DOTNET_SUPPORT\c188r33-settings-handoff\candidate-20261117T050157105Z-0fcf664c63df40e7ae3c8d3d759d5378\managed\nativeaot\artifacts\HostLogProof.elf',
    [string]$R33RuntimePackManifest = 'E:\CodexArtifacts\guideXOSServerV1.1_DOTNET_SUPPORT\c188r33-settings-handoff\candidate-20261117T050157105Z-0fcf664c63df40e7ae3c8d3d759d5378\runtime-pack\runtime-pack.manifest.json',
    # Optional: build root of a new production build to qualify.
    [string]$CandidateRoot = '',
    # Kernel/runtime sources must be unchanged from this revision (R3A2).
    [string]$KernelBaselineRevision = '409a95872897c146e02aabdf96edd85bce7c6f93',
    [string]$ScratchRoot = ''
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if ($PSVersionTable.PSEdition -ne 'Core') { throw 'Requires PowerShell Core.' }

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
. (Join-Path $repo 'scripts\dotnet\c188-production-profile-gate.ps1')
if ([string]::IsNullOrWhiteSpace($ScratchRoot)) {
    $ScratchRoot = Join-Path $repo ("out\dotnet\r3a3-launch-profile-hosted-" + [guid]::NewGuid().ToString('N'))
}
$null = New-Item -ItemType Directory -Force -Path $ScratchRoot

$script:checks = 0
$script:failures = [System.Collections.Generic.List[string]]::new()
function Check([string]$Name, [bool]$Condition, [string]$Detail = '') {
    $script:checks++
    if ($Condition) { Write-Output "  ok   $Name" }
    else {
        $script:failures.Add($Name)
        Write-Output "  FAIL $Name $Detail"
    }
}

# ---------------------------------------------------------------- A. builder
Write-Output 'A. production builder profile'
$productionBuilderPath = Join-Path $repo 'scripts\dotnet\build-c188-production-nativeaot.ps1'
$productionBuilder = Get-Content -LiteralPath $productionBuilderPath -Raw

function Get-BuilderArguments([string]$Text) {
    $block = [regex]::Match($Text, '(?s)\$arguments\s*=\s*@\{(?<body>.*?)\n\}')
    $set = @{}
    if (-not $block.Success) { return $set }
    foreach ($m in [regex]::Matches($block.Groups['body'].Value, '(?m)^\s*(?<k>[A-Za-z0-9]+)\s*=\s*(?<v>.+?)\s*$')) {
        $set[$m.Groups['k'].Value] = $m.Groups['v'].Value
    }
    return $set
}
function Test-ProductionBuilderText([string]$Text) {
    $a = Get-BuilderArguments $Text
    $problems = @()
    foreach ($required in @('C166OrdinaryBuild','C155ManagedNotesSession','PersistentCompositeLifecycle','ProductionApplication','UseGuideXosRuntimePack')) {
        if (-not $a.ContainsKey($required) -or $a[$required] -ne '$true') { $problems += "missing:$required" }
    }
    if (-not $a.ContainsKey('AllocationMode') -or $a['AllocationMode'] -ne "'Allocating'") { $problems += 'allocation-mode' }
    if (-not $a.ContainsKey('ManagedProjectMode') -or $a['ManagedProjectMode'] -ne "'C160Composite'") { $problems += 'project-mode' }
    foreach ($forbidden in @('HeapConfiguration','C188R12R4R5GcOwnershipProof','C188R3NotesStartupDiagnostics','C167UiFocusedBuild','C188ExternalAppIdentity')) {
        if ($a.ContainsKey($forbidden)) { $problems += "forbidden:$forbidden" }
    }
    if (-not $Text.Contains("c188-production-profile-gate.ps1") -or
        $Text -notmatch 'Test-C188ProductionLaunchProfile\s+-ElfPath\s+\$elfPath\s+-RuntimePackManifestPath\s+\$runtimePackManifestPath' -or
        $Text -notmatch 'if \(\$launchProfileViolations\.Length -ne 0\) \{\s*throw') {
        $problems += 'gate-not-enforced'
    }
    return ,$problems
}
$builderProblems = Test-ProductionBuilderText $productionBuilder
Check 'production builder selects ordinary C160 production profile with C155 and gate' ($builderProblems.Length -eq 0) ($builderProblems -join ',')

$r3aBuilder = (& git -C $repo show "${KernelBaselineRevision}:scripts/dotnet/build-c188-production-nativeaot.ps1") -join "`n"
$r3aProblems = Test-ProductionBuilderText $r3aBuilder
Check 'R3A2-revision builder is rejected (no C166 ordinary build, no gate)' (
    ($r3aProblems -contains 'missing:C166OrdinaryBuild') -and ($r3aProblems -contains 'gate-not-enforced'))

$mutants = [ordered]@{
    'drop C166OrdinaryBuild'     = { param($t) $t -replace '(?m)^\s*C166OrdinaryBuild = \$true\r?\n', '' }
    'disable C155 session'       = { param($t) $t -replace 'C155ManagedNotesSession = \$true', 'C155ManagedNotesSession = $false' }
    'override heap to 8 MiB'     = { param($t) $t -replace "(?m)^(\s*)UseGuideXosRuntimePack = \`$true", "`$1HeapConfiguration = 'Primary8MiB'`n`$1UseGuideXosRuntimePack = `$true" }
    'select GC ownership proof'  = { param($t) $t -replace "(?m)^(\s*)UseGuideXosRuntimePack = \`$true", "`$1C188R12R4R5GcOwnershipProof = `$true`n`$1UseGuideXosRuntimePack = `$true" }
    'drop lifecycle persistence' = { param($t) $t -replace 'PersistentCompositeLifecycle = \$true', 'PersistentCompositeLifecycle = $false' }
    'gate not enforced'          = { param($t) $t -replace 'if \(\$launchProfileViolations\.Length -ne 0\) \{', 'if ($false) {' }
}
foreach ($name in $mutants.Keys) {
    $mutated = & $mutants[$name] $productionBuilder
    Check "builder mutant killed: $name" (($mutated -ne $productionBuilder) -and ((Test-ProductionBuilderText $mutated).Length -gt 0))
}

# Candidate (C188 guest-UI) builder already used the ordinary build: the
# production profile now matches it on every shared production switch.
$candidateArgs = Get-BuilderArguments (Get-Content -LiteralPath (Join-Path $repo 'scripts\dotnet\build-c188-nativeaot-candidate.ps1') -Raw)
$productionArgs = Get-BuilderArguments $productionBuilder
$shared = @('AllocationMode','ManagedProjectMode','ProductionApplication','PersistentCompositeLifecycle','C166OrdinaryBuild','UseGuideXosRuntimePack',
    'C155ManagedNotesSession','C156ControlModifierShortcuts','C157ManagedNotesNewDocument','C158ManagedCalculator','C161ManagedTaskManager',
    'C162ManagedTaskManagerClose','C163ManagedFileExplorer')
$mismatch = @($shared | Where-Object { -not $candidateArgs.ContainsKey($_) -or -not $productionArgs.ContainsKey($_) -or $candidateArgs[$_] -ne $productionArgs[$_] })
Check 'production and C188 candidate builders agree on all production switches' ($mismatch.Length -eq 0) ($mismatch -join ',')

# --------------------------------------------------- B. kernel/managed agreement
Write-Output 'B. kernel/managed feature agreement'
$kernelBuilder = Get-Content -LiteralPath (Join-Path $repo 'scripts\dotnet\build-c188-production-kernel.ps1') -Raw
$kernelFeatures = @([regex]::Matches($kernelBuilder, "'GXOS_NATIVEAOT_(C1(5[5-9]|6[0-9])_[A-Z0-9_]+)'") | ForEach-Object { $_.Groups[1].Value }) | Sort-Object -Unique
$managedFeatures = @($productionArgs.Keys | Where-Object { $_ -match '^C1(5[5-9]|6[0-9])[A-Z]' -and $productionArgs[$_] -eq '$true' -and $_ -ne 'C166OrdinaryBuild' } |
    ForEach-Object { ($_ -creplace '([a-z])([A-Z])', '$1_$2' -creplace '^(C\d+)([A-Z])', '$1_$2').ToUpperInvariant() }) | Sort-Object -Unique
Check 'kernel C155-C169 features equal managed C155-C169 features' (
    ($kernelFeatures -join ',') -eq ($managedFeatures -join ',')) "kernel=[$($kernelFeatures -join ',')] managed=[$($managedFeatures -join ',')]"
Check 'kernel production build requires the C155 return session' ($kernelFeatures -contains 'C155_MANAGED_NOTES_SESSION')
Check 'kernel has no C166 proof-control dependency' (-not ($kernelBuilder -match 'GUIDEXOS_PROOF_CONTROL|C166_FILE_ASSOCIATION_PROOF'))

# ------------------------------------------------------ C. managed source gating
Write-Output 'C. ManagedNotes proof-suite gating'
function Test-Expression([string]$Expression, [hashtable]$Symbols) {
    $tokens = [regex]::Matches($Expression, '\|\||&&|!|\(|\)|[A-Za-z_][A-Za-z0-9_]*') | ForEach-Object { $_.Value }
    $script:pos = 0
    $script:tok = @($tokens)
    function Parse-Or { $v = Parse-And; while ($script:pos -lt $script:tok.Count -and $script:tok[$script:pos] -eq '||') { $script:pos++; $r = Parse-And; $v = $v -or $r }; $v }
    function Parse-And { $v = Parse-Unary; while ($script:pos -lt $script:tok.Count -and $script:tok[$script:pos] -eq '&&') { $script:pos++; $r = Parse-Unary; $v = $v -and $r }; $v }
    function Parse-Unary {
        $t = $script:tok[$script:pos]; $script:pos++
        if ($t -eq '!') { return -not (Parse-Unary) }
        if ($t -eq '(') { $v = Parse-Or; $script:pos++; return $v }
        if ($t -eq 'true') { return $true }
        if ($t -eq 'false') { return $false }
        return [bool]$Symbols[$t]
    }
    return [bool](Parse-Or)
}
function Get-ActiveLines([string[]]$Lines, [hashtable]$Symbols) {
    # Returns a bool per line: compiled in under $Symbols.
    $active = New-Object bool[] $Lines.Length
    $stack = [System.Collections.Generic.Stack[object]]::new()
    $current = $true
    for ($i = 0; $i -lt $Lines.Length; $i++) {
        $line = $Lines[$i].Trim()
        if ($line -match '^#if\s+(.+)$') {
            $cond = Test-Expression $Matches[1] $Symbols
            $stack.Push([pscustomobject]@{ parent = $current; taken = $cond })
            $current = $current -and $cond
        } elseif ($line -match '^#elif\s+(.+)$') {
            $frame = $stack.Peek()
            $cond = (-not $frame.taken) -and (Test-Expression $Matches[1] $Symbols)
            if ($cond) { $frame.taken = $true }
            $current = $frame.parent -and $cond
        } elseif ($line -match '^#else\b') {
            $frame = $stack.Peek()
            $current = $frame.parent -and (-not $frame.taken)
            $frame.taken = $true
        } elseif ($line -match '^#endif\b') {
            $frame = $stack.Pop()
            $current = $frame.parent
        } else {
            $active[$i] = $current
        }
    }
    return ,$active
}
# Conservative symbol sets: every HOSTLOGPROOF_/GUIDEXOS_ symbol on, except the
# two build selectors under test. A suite that is compiled out here is
# compiled out for every production symbol combination.
function New-Symbols([bool]$Ordinary) {
    $symbols = @{}
    $symbols.PSObject.Properties | Out-Null
    $script:allSymbols | ForEach-Object { $symbols[$_] = $true }
    $symbols['HOSTLOGPROOF_C167_UI_FOCUSED_BUILD'] = $false
    $symbols['HOSTLOGPROOF_C166_ORDINARY_BUILD'] = $Ordinary
    return $symbols
}
$notesFiles = @('samples\managed\HostLogProof\Applications\ManagedNotes.cs', 'samples\managed\HostLogProof\Applications\ManagedNotesC155.cs')
$script:allSymbols = @()
foreach ($rel in $notesFiles) {
    $text = Get-Content -LiteralPath (Join-Path $repo $rel) -Raw
    $script:allSymbols += @([regex]::Matches($text, '\b(HOSTLOGPROOF_[A-Z0-9_]+|GUIDEXOS_[A-Z0-9_]+)\b') | ForEach-Object { $_.Value })
}
$script:allSymbols = @($script:allSymbols | Sort-Object -Unique)
$notesLines = Get-Content -LiteralPath (Join-Path $repo $notesFiles[0])
$ordinaryActive = Get-ActiveLines $notesLines (New-Symbols $true)
$proofActive = Get-ActiveLines $notesLines (New-Symbols $false)
$suiteCalls = @('RunC155SessionTests(host)', 'RunC155RestorationTests(host)', 'GuideXosInputTransportC156Tests.Run(host)',
    'GuideXosNotesShortcutC156Tests.Run(host)', 'GuideXosClipboardC154Tests.Run(host)', 'GuideXosTextAreaC176Tests.RunStress(host)',
    'GuideXosTextAreaC177Tests.RunStress(host)')
foreach ($call in $suiteCalls) {
    $indices = @(0..($notesLines.Length - 1) | Where-Object { $notesLines[$_].Contains($call) -and $notesLines[$_] -notmatch '^\s*private ' })
    Check "proof suite call site present: $call" ($indices.Length -gt 0)
    Check "ordinary build compiles out: $call" ($indices.Length -gt 0 -and @($indices | Where-Object { $ordinaryActive[$_] }).Length -eq 0)
    Check "proof build compiles in: $call" ($indices.Length -gt 0 -and @($indices | Where-Object { $proofActive[$_] }).Length -eq $indices.Length)
}
$readyIndex = @(0..($notesLines.Length - 1) | Where-Object { $notesLines[$_].Contains('C166-ORDINARY-READY') })
Check 'ordinary readiness marker compiled in only in the ordinary build' (
    $readyIndex.Length -eq 1 -and $ordinaryActive[$readyIndex[0]] -and -not $proofActive[$readyIndex[0]])
$c155Lines = Get-Content -LiteralPath (Join-Path $repo $notesFiles[1])
$c155Ordinary = Get-ActiveLines $c155Lines (New-Symbols $true)
$armIndices = @(0..($c155Lines.Length - 1) | Where-Object { $c155Lines[$_].Contains('C155-SESSION-ARMED generation=') })
Check 'C155 session arming path stays compiled in under the ordinary build' (
    $armIndices.Length -ge 1 -and @($armIndices | Where-Object { -not $c155Ordinary[$_] }).Length -eq 0)
$csproj = Get-Content -LiteralPath (Join-Path $repo 'samples\managed\HostLogProof\HostLogProof.csproj') -Raw
Check 'HostLogProofC166OrdinaryBuild maps to HOSTLOGPROOF_C166_ORDINARY_BUILD' (
    $csproj -match "(?s)<PropertyGroup Condition=`"'\`$\(HostLogProofC166OrdinaryBuild\)' == 'true'`">\s*<DefineConstants>\`$\(DefineConstants\);HOSTLOGPROOF_C166_ORDINARY_BUILD</DefineConstants>")
$managedBuilder = Get-Content -LiteralPath (Join-Path $repo 'scripts\dotnet\build-managed-hostlog-proof.ps1') -Raw
Check 'shared builder forwards C166OrdinaryBuild as a publish property' ($managedBuilder.Contains('$publishProperties += "-p:HostLogProofC166OrdinaryBuild=true"'))
$ordinaryUses = @(Get-ChildItem -LiteralPath (Join-Path $repo 'samples\managed\HostLogProof') -Recurse -Filter *.cs |
    Where-Object { $_.FullName -notmatch '\\(bin|obj)\\' } |
    Where-Object { (Get-Content -LiteralPath $_.FullName -Raw).Contains('HOSTLOGPROOF_C166_ORDINARY_BUILD') } | ForEach-Object { $_.Name })
Check 'C166 ordinary define is confined to ManagedNotes.cs' (($ordinaryUses -join ',') -eq 'ManagedNotes.cs') ($ordinaryUses -join ',')

# --------------------------------------------------------------- D. ELF gate
Write-Output 'D. launch-profile gate'
function Get-Sha([string]$Path) { (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash }
Check 'R3A failed image identity' ((Test-Path -LiteralPath $R3AElf) -and (Get-Sha $R3AElf) -eq '8E8572543DA6991164ACC9394B554DFDADF3CA3F29CA4CC1C60EC517BEC11558')
Check 'R33 candidate image identity' ((Test-Path -LiteralPath $R33Elf) -and (Get-Sha $R33Elf) -eq '14C61298B00665B9981C7FE177670C529C69B4F8AF2D9EA96BF4C53F888C40C8')
$r3a = @(Test-C188ProductionLaunchProfile -ElfPath $R3AElf -RuntimePackManifestPath $R3ARuntimePackManifest)
Check 'gate rejects R3A: ordinary marker missing' ($r3a -contains 'elf-missing-marker:C166-ORDINARY-READY')
foreach ($marker in $script:C188ProductionForbiddenElfMarkers) {
    Check "gate rejects R3A: proof suite $marker linked" ($r3a -contains "elf-proof-suite-marker:$marker")
}
Check 'R3A runtime pack itself is the intended production arena profile' (@($r3a | Where-Object { $_ -like 'runtime-pack:*' }).Length -eq 0) ($r3a -join ',')
Check 'R3A keeps the C155 arming path (feature contract was right)' (-not ($r3a -contains 'elf-missing-marker:C155-SESSION-ARMED'))
$r33 = @(Test-C188ProductionLaunchProfile -ElfPath $R33Elf -RuntimePackManifestPath $R33RuntimePackManifest)
Check 'gate rejects R33: diagnostic GC-ownership runtime' ($r33 -contains 'runtime-pack:c188r12r4r5GcOwnershipProof=true')
Check 'gate rejects R33: no Primary64KiB arena' ($r33 -contains 'runtime-pack:managedHeapConfiguration=None')
Check 'gate rejects R33: C155 arming path absent (R36 contract defect)' ($r33 -contains 'elf-missing-marker:C155-SESSION-ARMED')
Check 'R33 is an ordinary build with no proof suites' (-not ($r33 -contains 'elf-missing-marker:C166-ORDINARY-READY') -and
    @($r33 | Where-Object { $_ -like 'elf-proof-suite-marker:*' }).Length -eq 0)

# Synthetic mutants on the runtime-pack manifest.
$baseManifest = Get-Content -LiteralPath $R3ARuntimePackManifest -Raw | ConvertFrom-Json
$manifestMutants = [ordered]@{
    'heap 4 KiB fallback'      = @{ managedHeapConfiguration = 'Small4KiB'; managedHeapBytes = 4096 }
    'heap bytes drift'         = @{ managedHeapBytes = 32768 }
    'lifecycle not persistent' = @{ persistentCompositeLifecycle = $false }
    'collecting strategy'      = @{ allocationStrategy = 'experimental-nativeaot-workstation-gc-object-and-array-allocation-no-c188-arena' }
    'non-allocating'           = @{ allocationMode = 'NonAllocating' }
    'foreign identity'         = @{ identity = 'guidexos-nativeaot-runtime-pack-amd64-c188r30-thread-attachment-trace-v1' }
}
$i = 0
foreach ($name in $manifestMutants.Keys) {
    $copy = $baseManifest | ConvertTo-Json -Depth 32 | ConvertFrom-Json
    foreach ($k in $manifestMutants[$name].Keys) { $copy.$k = $manifestMutants[$name][$k] }
    $path = Join-Path $ScratchRoot ("manifest-mutant-$i.json"); $i++
    $copy | ConvertTo-Json -Depth 32 | Set-Content -LiteralPath $path -Encoding utf8
    $v = @(Test-C188ProductionLaunchProfile -ElfPath $R33Elf -RuntimePackManifestPath $path)
    Check "manifest mutant rejected: $name" (@($v | Where-Object { $_ -like 'runtime-pack:*' }).Length -gt 0)
}
$cleanManifest = Join-Path $ScratchRoot 'manifest-clean.json'
$baseManifest | ConvertTo-Json -Depth 32 | Set-Content -LiteralPath $cleanManifest -Encoding utf8
Check 'unmutated production manifest passes the runtime-pack half of the gate' (
    @(Test-C188ProductionLaunchProfile -ElfPath $R33Elf -RuntimePackManifestPath $cleanManifest | Where-Object { $_ -like 'runtime-pack:*' }).Length -eq 0)

if (-not [string]::IsNullOrWhiteSpace($CandidateRoot)) {
    $candidateElf = Join-Path $CandidateRoot 'nativeaot\artifacts\HostLogProof.elf'
    $candidateManifest = Join-Path $CandidateRoot 'runtime-pack\runtime-pack.manifest.json'
    $c = @(Test-C188ProductionLaunchProfile -ElfPath $candidateElf -RuntimePackManifestPath $candidateManifest)
    Check 'gate accepts the new production candidate' ($c.Length -eq 0) ($c -join ',')
    foreach ($marker in $script:C188ProductionForbiddenElfMarkers) {
        $mutantElf = Join-Path $ScratchRoot "elf-mutant-$marker.elf"
        $bytes = [System.IO.File]::ReadAllBytes($candidateElf) + [System.Text.Encoding]::ASCII.GetBytes($marker)
        [System.IO.File]::WriteAllBytes($mutantElf, $bytes)
        $v = @(Test-C188ProductionLaunchProfile -ElfPath $mutantElf -RuntimePackManifestPath $candidateManifest)
        Check "ELF mutant rejected: $marker appended" ($v -contains "elf-proof-suite-marker:$marker")
    }
    $qual = Get-Content -LiteralPath (Join-Path $CandidateRoot 'production-nativeaot-qualification.json') -Raw | ConvertFrom-Json
    Check 'candidate qualification manifest records the ordinary arena profile' (
        $qual.result -eq 'PASS' -and $qual.c166OrdinaryBuild -and $qual.c155ManagedNotesSession -and
        $qual.persistentCompositeLifecycle -and $qual.managedHeapConfiguration -eq 'Primary64KiB' -and
        $qual.launchProfileGate -eq 'PASS' -and $qual.elfSha256 -eq (Get-Sha $candidateElf))
}

# --------------------------------------------------- E. hosted allocation budget
Write-Output 'E. hosted allocation budget'
$budgetProject = Join-Path $repo 'samples\host\NotesStartupBudgetR3A3\NotesStartupBudgetR3A3.csproj'
$budgetArtifacts = Join-Path $repo 'out\dotnet\r3a3-notes-startup-budget-host'
$budgetOut = (& dotnet run --project $budgetProject -c Release --artifacts-path $budgetArtifacts 2>&1 | Out-String)
$budgetExit = $LASTEXITCODE
$m = [regex]::Match($budgetOut, 'R3A3-C155-SESSION-CORE firstRunBytes=(?<first>\d+) steadyRunBytes=(?<steady>\d+) arenaBytes=(?<arena>\d+) cases=(?<cases>\d+) suite=(?<suite>PASS|FAIL)')
Check 'C155 proof suite runs hosted and passes all 31 cases' ($budgetExit -eq 0 -and $m.Success -and $m.Groups['suite'].Value -eq 'PASS' -and $m.Groups['cases'].Value -eq '31') $budgetOut
if ($m.Success) {
    $first = [long]$m.Groups['first'].Value
    $steady = [long]$m.Groups['steady'].Value
    Write-Output "  info C155 proof suite allocates first=$first steady=$steady bytes per run (arena 65536, never collected)"
    # Measured guest facts (R3A1 attempt 5 and C188R12R3, see the R3A3 report):
    #   - arena already used before Notes in the R3A image: 0x3610 = 13,840 B;
    #   - ordinary production workload left 5,752 B of the 64 KiB arena free.
    Check 'every repeated run allocates again (no amortization in a non-collecting arena)' ($steady -ge [long]($first * 0.9))
    Check 'C155 proof suite exceeds the measured ordinary-profile headroom (5,752 B)' ($first -gt 5752)
    Check 'C155 proof suite exceeds half of the arena left at Notes entry (65,536 - 13,840 B)' ($first -gt ((65536 - 13840) / 2))
}

# ------------------------------------------------ F. unchanged runtime/kernel
Write-Output 'F. runtime and kernel provenance'
foreach ($path in @('tools/dotnet/runtime-pack', 'kernel', 'runtime', 'guideXOSBootLoader')) {
    & git -C $repo diff --quiet $KernelBaselineRevision -- $path
    $clean = $LASTEXITCODE -eq 0
    $untracked = @(& git -C $repo ls-files --others --exclude-standard -- $path)
    Check "unchanged since R3A2 ($KernelBaselineRevision): $path" ($clean -and $untracked.Length -eq 0)
}
$platform = Get-Content -LiteralPath (Join-Path $repo 'tools\dotnet\runtime-pack\src\platform\guidexos_nativeaot_platform.cpp') -Raw
$baselinePlatform = (& git -C $repo show "${KernelBaselineRevision}:tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_platform.cpp") -join "`n"
$failFastSites = [regex]::Matches($platform, 'guideXosFailFast\(6u\);').Count
Check "arena exhaustion still fail-fasts with reason 6 ($failFastSites sites, as at R3A2)" (
    $failFastSites -gt 0 -and $failFastSites -eq [regex]::Matches($baselinePlatform, 'guideXosFailFast\(6u\);').Count)
Check 'persistent lifecycle still prints one [NATIVEAOT-HEAP] initialize per boot' (
    $platform.Contains('[NATIVEAOT-HEAP] action=initialize count=') -and $platform.Contains('g_persistentManagedHeapInitialized = true;'))

Remove-Item -LiteralPath $ScratchRoot -Recurse -Force
$result = if ($script:failures.Count -eq 0) { 'PASS' } else { 'FAIL' }
Write-Output "DOTNET_NATIVEAOT_LAUNCH_PROFILE_HOSTED=$result total_checks=$($script:checks) failures=$($script:failures.Count)"
if ($script:failures.Count -ne 0) { exit 1 }
