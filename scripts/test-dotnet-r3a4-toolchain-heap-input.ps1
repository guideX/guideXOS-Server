<#
RECOVERY3-R3A4 hosted qualification: MSVC toolset pinning, arena telemetry
and Notes input evidence.

  A. Toolset selection: the lock names 14.51.36231; discovery uses vswhere;
     the generated environment selects it even when VCToolsVersion names
     another toolset; nested cmd/pwsh children inherit it.
  B. Fail-closed: a missing toolset, a toolset directory without binaries,
     an environment script whose expectations do not hold, a vcvars rejection,
     malformed locks and a linker/compiler version mismatch are all rejected
     with a clear message; there is no fallback.
  C. Post-build PE evidence: the R3A3 executable (linked by 14.51) passes;
     linker-version and Rich-header mutants fail.
  D. Builder wiring: the production builder passes the lock, telemetry and
     input evidence; the other builders keep their defaults; no builder
     hardcodes the toolset version; nothing touches global VS configuration.
  E. Runtime pack: telemetry is compiled only under its define, is refused
     for non-persistent/real-GC profiles, allocates nothing, and with the
     telemetry blocks removed the platform source is byte-identical to R3A2.
  F. Telemetry and guest predicates: a synthetic serial log is accepted, and
     each mutant (arithmetic drift, foreign context, OOM, fail-fast, second
     initialize, missing delivery, ignored route, length drift, missing
     post-launch sample) is rejected at the right milestone.
  G. Notes input: the evidence hook is compiled only under its define, after
     the real C120 routing; it is allocation-free; the production kernel keeps
     the C116/C138 input transport; the hosted editor route check passes.
  H. With -CandidateRoot: the R3A4 build gate accepts the candidate and the
     R3A3 launch-profile gate still accepts it; seven candidate mutants and
     the unpinned R3A3 candidate are rejected.

Prints DOTNET_R3A4_HOSTED=PASS|FAIL total_checks=N failures=M.
#>
param(
    [string]$CandidateRoot = '',
    [string]$R3A3CandidateRoot = '',
    [string]$KernelBaselineRevision = '409a95872897c146e02aabdf96edd85bce7c6f93',
    [string]$ScratchRoot = ''
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if ($PSVersionTable.PSEdition -ne 'Core') { throw 'Requires PowerShell Core.' }

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if ([string]::IsNullOrWhiteSpace($R3A3CandidateRoot)) {
    $R3A3CandidateRoot = Join-Path $repo 'out\dotnet\c188-external-app-identity\recovery3-r3a3-nativeaot-msvc1451-20261213T050000Z'
}
. (Join-Path $repo 'scripts\dotnet\msvc-toolset-pin.ps1')
. (Join-Path $repo 'scripts\dotnet\r3a4-production-build-gate.ps1')
. (Join-Path $repo 'scripts\dotnet\r3a4-guest-predicates.ps1')
. (Join-Path $repo 'scripts\dotnet\c188-production-profile-gate.ps1')
if ([string]::IsNullOrWhiteSpace($ScratchRoot)) {
    $ScratchRoot = Join-Path $repo ('out\dotnet\r3a4-hosted-' + [guid]::NewGuid().ToString('N'))
}
$null = New-Item -ItemType Directory -Force -Path $ScratchRoot

$script:checks = 0
$script:failures = [System.Collections.Generic.List[string]]::new()
function Check([string]$Name, [bool]$Condition, [string]$Detail = '') {
    $script:checks++
    if ($Condition) { Write-Output "  ok   $Name" }
    else { $script:failures.Add($Name); Write-Output "  FAIL $Name $Detail" }
}
function Throws([scriptblock]$Body, [string[]]$MessageParts) {
    try { & $Body; return [pscustomobject]@{ Threw = $false; Message = '' } }
    catch {
        $message = $_.Exception.Message
        $ok = $true
        foreach ($part in $MessageParts) { if (-not $message.Contains($part)) { $ok = $false } }
        return [pscustomobject]@{ Threw = $ok; Message = $message }
    }
}
function Write-Lock([string]$Path, [hashtable]$Overrides) {
    $lock = Get-Content -LiteralPath $lockPath -Raw | ConvertFrom-Json -AsHashtable
    foreach ($key in $Overrides.Keys) { $lock[$key] = $Overrides[$key] }
    $lock | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $Path -Encoding utf8
    return $Path
}

$lockPath = Join-Path $repo 'tools\dotnet\msvc-toolset.lock.json'

# ------------------------------------------------------------ A. selection
Write-Output 'A. pinned toolset selection'
$lock = Get-MsvcToolsetLock $lockPath
Check 'lock names exactly 14.51.36231 for x64/x64' ($lock.vcToolsVersion -eq '14.51.36231' -and $lock.hostArchitecture -eq 'x64' -and $lock.targetArchitecture -eq 'x64')
$installations = @(Get-VisualStudioInstallationPaths)
Check 'vswhere reports at least one VC-tools installation' ($installations.Count -ge 1) ($installations -join ';')
$toolset = Resolve-PinnedMsvcToolset -Lock $lock
Check 'resolved cl.exe/link.exe lie in the 14.51.36231 Hostx64\x64 directory' (
    $toolset.ClPath -like '*\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\cl.exe' -and
    $toolset.LinkPath -like '*\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\link.exe')
Check "binary versions are compiler 19.51 / linker 14.51 (cl $($toolset.ClFileVersion), link $($toolset.LinkFileVersion))" (
    $toolset.ClFileVersion -like '19.51.*' -and $toolset.LinkFileVersion -like '14.51.*')
$pinDir = Join-Path $ScratchRoot 'pin'
$pin = Initialize-PinnedMsvcToolset -LockPath $lockPath -OutputDirectory $pinDir -Label 'hosted'
Check 'environment probe selects VCToolsVersion=14.51.36231' ($pin.Provenance.environmentProbe -match '(?m)^VCToolsVersion=14\.51\.36231\s*$')
Check 'provenance records cl/link paths, versions and hashes' (
    $pin.Provenance.clPath -eq $toolset.ClPath -and $pin.Provenance.linkPath -eq $toolset.LinkPath -and
    $pin.Provenance.clSha256 -match '^[0-9A-F]{64}$' -and $pin.Provenance.linkSha256 -match '^[0-9A-F]{64}$')

$nested = Join-Path $ScratchRoot 'nested.bat'
@(
    '@echo off'
    'setlocal'
    'set "VCToolsVersion=14.52.37025"'
    "call `"$($pin.EnvironmentScript)`" >nul"
    'if errorlevel 1 exit /b 1'
    'cmd /d /c "where link.exe"'
    'pwsh -NoProfile -Command "Write-Output (''child-VCToolsVersion='' + $env:VCToolsVersion); (& link.exe /? 2>&1 | Select-Object -First 1)"'
    'cl.exe 2>&1 | findstr /C:"Version"'
    'exit /b 0'
) | Set-Content -LiteralPath $nested -Encoding ASCII
$nestedOutput = (& cmd.exe /d /c "`"`"$nested`" 2>&1`"" | Out-String)
$nestedCode = $LASTEXITCODE
$firstLink = @($nestedOutput -split "`r?`n" | Where-Object { $_ -match '\\link\.exe\s*$' } | Select-Object -First 1)
Check 'a preset VCToolsVersion=14.52.37025 does not override the pin' ($nestedCode -eq 0 -and $nestedOutput -match 'child-VCToolsVersion=14\.51\.36231')
Check 'a nested cmd child resolves the pinned link.exe first' ($firstLink.Count -eq 1 -and $firstLink[0].Trim() -eq $toolset.LinkPath) ($firstLink -join '')
Check 'a nested pwsh child runs linker 14.51 and cl reports 19.51' (
    $nestedOutput -match 'Incremental Linker Version 14\.51\.' -and $nestedOutput -match 'Compiler Version 19\.51\.')

# ----------------------------------------------------------- B. fail closed
Write-Output 'B. fail-closed selection'
$missing = Throws { Resolve-PinnedMsvcToolset -Lock (Get-MsvcToolsetLock (Write-Lock (Join-Path $ScratchRoot 'missing.json') @{ vcToolsVersion = '14.99.99999' })) } @('14.99.99999', 'is not installed', 'Installed MSVC toolsets:', '14.51.36231', 'does not fall back')
Check 'an uninstalled toolset is rejected with the installed list and no fallback' $missing.Threw $missing.Message
$fakeInstall = Join-Path $ScratchRoot 'fake-vs'
$null = New-Item -ItemType Directory -Force -Path (Join-Path $fakeInstall 'VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64'), (Join-Path $fakeInstall 'VC\Auxiliary\Build')
Set-Content -LiteralPath (Join-Path $fakeInstall 'VC\Auxiliary\Build\vcvars64.bat') -Value '@exit /b 0' -Encoding ASCII
$empty = Throws { Resolve-PinnedMsvcToolset -Lock $lock -InstallationPaths @($fakeInstall) } @('is not installed', '14.51.36231 (')
Check 'a toolset directory without cl.exe/link.exe is rejected' $empty.Threw $empty.Message
$none = Throws { Resolve-PinnedMsvcToolset -Lock $lock -InstallationPaths @() } @('Installed MSVC toolsets: none')
Check 'no Visual Studio installation is rejected' $none.Threw $none.Message
$schema = Throws { Get-MsvcToolsetLock (Write-Lock (Join-Path $ScratchRoot 'schema.json') @{ schema = 'OTHER' }) } @('unsupported schema')
Check 'a lock with another schema is rejected' $schema.Threw $schema.Message
$inexact = Throws { Get-MsvcToolsetLock (Write-Lock (Join-Path $ScratchRoot 'inexact.json') @{ vcToolsVersion = '14.51' }) } @('exact toolset version')
Check 'a lock without an exact toolset version is rejected' $inexact.Threw $inexact.Message
$arch = Throws { Get-MsvcToolsetLock (Write-Lock (Join-Path $ScratchRoot 'arch.json') @{ targetArchitecture = 'arm64' }) } @('x64')
Check 'a non-x64 lock is rejected' $arch.Threw $arch.Message
$linkerMismatch = Throws { Resolve-PinnedMsvcToolset -Lock (Get-MsvcToolsetLock (Write-Lock (Join-Path $ScratchRoot 'linker.json') @{ expectedLinkerMajorMinor = '14.52' })) } @('requires linker 14.52')
Check 'a linker major.minor that disagrees with the lock is rejected' $linkerMismatch.Threw $linkerMismatch.Message
$compilerMismatch = Throws { Resolve-PinnedMsvcToolset -Lock (Get-MsvcToolsetLock (Write-Lock (Join-Path $ScratchRoot 'compiler.json') @{ expectedCompilerMajorMinor = '19.44' })) } @('requires compiler 19.44')
Check 'a compiler major.minor that disagrees with the lock is rejected' $compilerMismatch.Threw $compilerMismatch.Message

$installedDirs = @(Get-ChildItem -LiteralPath (Join-Path $toolset.Installation 'VC\Tools\MSVC') -Directory | ForEach-Object Name)
$other = @($installedDirs | Where-Object { $_ -ne '14.51.36231' } | Sort-Object -Descending | Select-Object -First 1)
if ($other.Count -eq 1) {
    $otherDir = Join-Path $toolset.Installation "VC\Tools\MSVC\$($other[0])\bin\Hostx64\x64"
    $wrong = [pscustomobject]@{ VcToolsVersion = '14.51.36231'; VcVars64 = $toolset.VcVars64; ToolsDir = $toolset.ToolsDir; ClPath = (Join-Path $otherDir 'cl.exe'); LinkPath = $toolset.LinkPath }
    $wrongProbe = Test-PinnedMsvcEnvironmentScript (New-PinnedMsvcEnvironmentScript -Toolset $wrong -Path (Join-Path $ScratchRoot 'wrong-cl.bat'))
    Check "an environment whose cl.exe is not the expected one fails (expected $($other[0]))" ($wrongProbe.ExitCode -ne 0 -and $wrongProbe.Output -match 'reason=cl-resolves-to-') $wrongProbe.Output
    $wrongLink = [pscustomobject]@{ VcToolsVersion = '14.51.36231'; VcVars64 = $toolset.VcVars64; ToolsDir = $toolset.ToolsDir; ClPath = $toolset.ClPath; LinkPath = (Join-Path $otherDir 'link.exe') }
    $wrongLinkProbe = Test-PinnedMsvcEnvironmentScript (New-PinnedMsvcEnvironmentScript -Toolset $wrongLink -Path (Join-Path $ScratchRoot 'wrong-link.bat'))
    Check 'an environment whose link.exe is not the expected one fails' ($wrongLinkProbe.ExitCode -ne 0 -and $wrongLinkProbe.Output -match 'reason=link-resolves-to-') $wrongLinkProbe.Output
} else {
    Check 'a second installed MSVC toolset exists for the wrong-binary cases' $false ($installedDirs -join ',')
}
$rejected = [pscustomobject]@{ VcToolsVersion = '14.99.99999'; VcVars64 = $toolset.VcVars64; ToolsDir = $toolset.ToolsDir; ClPath = $toolset.ClPath; LinkPath = $toolset.LinkPath }
$rejectedProbe = Test-PinnedMsvcEnvironmentScript (New-PinnedMsvcEnvironmentScript -Toolset $rejected -Path (Join-Path $ScratchRoot 'rejected.bat'))
Check 'vcvars64 rejecting the requested version fails the environment' ($rejectedProbe.ExitCode -ne 0 -and $rejectedProbe.Output -match 'reason=vcvars-rejected-14\.99\.99999') $rejectedProbe.Output
$metachar = Throws { New-PinnedMsvcEnvironmentScript -Toolset ([pscustomobject]@{ VcToolsVersion = '14.51.36231'; VcVars64 = 'C:\a%b\vcvars64.bat'; ToolsDir = 'C:\x'; ClPath = 'C:\x\cl.exe'; LinkPath = 'C:\x\link.exe' }) -Path (Join-Path $ScratchRoot 'meta.bat') } @('metacharacters')
Check 'paths with batch metacharacters are refused' $metachar.Threw $metachar.Message
$initFail = Throws { Initialize-PinnedMsvcToolset -LockPath (Join-Path $ScratchRoot 'missing.json') -OutputDirectory (Join-Path $ScratchRoot 'init-fail') } @('is not installed')
Check 'builder initialization stops before writing an environment script' ($initFail.Threw -and -not (Test-Path -LiteralPath (Join-Path $ScratchRoot 'init-fail\msvc-pinned-env.bat'))) $initFail.Message

# ----------------------------------------------------------- C. PE evidence
Write-Output 'C. post-build PE evidence'
$r3a3Exe = Join-Path $R3A3CandidateRoot 'nativeaot\artifacts\HostLogProof.exe'
if (Test-Path -LiteralPath $r3a3Exe -PathType Leaf) {
    $peOk = Test-PinnedMsvcPeImage -Path $r3a3Exe -Provenance $pin.Provenance
    Check "the R3A3 executable carries linker 14.51 and Rich build $($toolset.LinkBuild)" ($peOk.Violations.Count -eq 0 -and $peOk.Evidence.LinkerVersion -eq '14.51') ($peOk.Violations -join ',')
    $bytes = [System.IO.File]::ReadAllBytes($r3a3Exe)
    $peOffset = [BitConverter]::ToInt32($bytes, 0x3C)
    $mutant = [byte[]]$bytes.Clone(); $mutant[$peOffset + 24 + 3] = 52
    $mutantPath = Join-Path $ScratchRoot 'linker-mutant.exe'; [System.IO.File]::WriteAllBytes($mutantPath, $mutant)
    $peBad = Test-PinnedMsvcPeImage -Path $mutantPath -Provenance $pin.Provenance
    Check 'a PE whose linker version reads 14.52 is rejected' (@($peBad.Violations | Where-Object { $_ -like 'pe-linker-version-14.52*' }).Count -eq 1)
    $noRich = [byte[]]$bytes.Clone()
    for ($i = 0x40; $i -lt $peOffset - 4; $i++) { if ($noRich[$i] -eq 0x52 -and $noRich[$i + 1] -eq 0x69 -and $noRich[$i + 2] -eq 0x63 -and $noRich[$i + 3] -eq 0x68) { $noRich[$i] = 0x58 } }
    $noRichPath = Join-Path $ScratchRoot 'norich-mutant.exe'; [System.IO.File]::WriteAllBytes($noRichPath, $noRich)
    Check 'a PE without a Rich header is rejected' (@((Test-PinnedMsvcPeImage -Path $noRichPath -Provenance $pin.Provenance).Violations) -contains 'pe-rich-header-missing')
    $otherBuild = $pin.Provenance | ConvertTo-Json | ConvertFrom-Json
    $otherBuild.linkFileVersion = '14.51.37025.0'
    Check 'a PE without the pinned linker build in its Rich header is rejected' (@((Test-PinnedMsvcPeImage -Path $r3a3Exe -Provenance $otherBuild).Violations) -contains 'pe-rich-missing-linker-build-37025')
} else {
    Check 'R3A3 executable available for PE evidence checks' $false $r3a3Exe
}

# --------------------------------------------------------- D. builder wiring
Write-Output 'D. builder wiring and profile isolation'
$production = Get-Content -LiteralPath (Join-Path $repo 'scripts\dotnet\build-c188-production-nativeaot.ps1') -Raw
$hostlog = Get-Content -LiteralPath (Join-Path $repo 'scripts\dotnet\build-managed-hostlog-proof.ps1') -Raw
$runtimeBuilder = Get-Content -LiteralPath (Join-Path $repo 'tools\dotnet\runtime-pack\build-runtime-pack.ps1') -Raw
$pinText = Get-Content -LiteralPath (Join-Path $repo 'scripts\dotnet\msvc-toolset-pin.ps1') -Raw
Check 'production builder passes the lock, heap telemetry and Notes input evidence' (
    $production -match "msvcLockPath = Join-Path \`$repo 'tools\\dotnet\\msvc-toolset\.lock\.json'" -and
    $production -match 'MsvcToolsetLockPath = \$msvcLockPath' -and $production -match 'HeapTelemetry = \$true' -and
    $production -match 'R3A4NotesInputEvidence = \$true')
Check 'production builder runs the R3A4 gate and keeps the R3A3 launch-profile gate' (
    $production.Contains('Test-R3A4ProductionBuild -BuildRoot $root -LockPath $msvcLockPath') -and
    $production.Contains('Test-C188ProductionLaunchProfile -ElfPath $elfPath'))
Check 'production builder records the toolset in the qualification manifest' ($production -match 'msvcToolset=\[ordered\]@\{' -and $production -match 'peLinkerVersion=')
Check 'production arena, lifecycle and C166/C155 switches are unchanged' (
    $production -match 'C166OrdinaryBuild = \$true' -and $production -match 'C155ManagedNotesSession = \$true' -and
    $production -match 'PersistentCompositeLifecycle = \$true' -and $production -notmatch '(?m)^\s*HeapConfiguration\s*=')
Check 'hostlog builder swaps vcvars64 for the pinned script only when a lock is given' (
    $hostlog -match '\[string\]\$MsvcToolsetLockPath = ""' -and
    $hostlog -match '(?s)if \(-not \[string\]::IsNullOrWhiteSpace\(\$MsvcToolsetLockPath\)\) \{.*?\$vcvars64 = \$msvcPin\.EnvironmentScript')
Check 'hostlog builder forwards the lock and telemetry to the runtime-pack build' (
    $hostlog.Contains('$runtimePackBuildArguments += @("-MsvcToolsetLockPath"') -and $hostlog.Contains('$runtimePackBuildArguments += "-HeapTelemetry"'))
Check 'pinned publishes disable reusable build servers' ($hostlog -match '(?s)if \(\$msvcPin\) \{.*?--disable-build-servers')
Check 'runtime-pack builder swaps vcvars64 for the pinned script only when a lock is given' (
    $runtimeBuilder -match '(?s)if \(-not \[string\]::IsNullOrWhiteSpace\(\$MsvcToolsetLockPath\)\) \{.*?\$vcvars = \$msvcPin\.EnvironmentScript.*?\} else \{\s*\$vcvars = Find-VcVars64')
$callSites = [regex]::Matches($runtimeBuilder, 'call `"\$vcvars`" >nul"?,?\r?\n\s*[''"]if errorlevel 1 exit /b %errorlevel%').Count
Check "every runtime-pack vcvars call ($callSites) fails on a non-zero environment exit" ($callSites -ge 10 -and $callSites -eq [regex]::Matches($runtimeBuilder, 'call `"\$vcvars`"').Count)
Check 'hostlog publish batch fails on a non-zero environment exit' ($hostlog -match 'call `"\$vcvars64`" >nul"\r?\n\s*"if errorlevel 1 exit /b %errorlevel%"')
foreach ($builder in @('build-c188-nativeaot-candidate.ps1', 'build-c188r12r4r5-gc-ownership-candidate.ps1', 'build-c188-candidate-kernel.ps1')) {
    $path = Join-Path $repo "scripts\dotnet\$builder"
    if (Test-Path -LiteralPath $path) {
        $text = Get-Content -LiteralPath $path -Raw
        Check "unrelated profile $builder does not request pinning or R3A4 instrumentation" (
            $text -notmatch 'MsvcToolsetLockPath|HeapTelemetry|R3A4NotesInputEvidence')
    }
}
$versionMentions = @(Get-ChildItem -LiteralPath (Join-Path $repo 'scripts\dotnet') -Filter '*.ps1' | Where-Object { (Get-Content -LiteralPath $_.FullName -Raw).Contains('14.51.36231') } | ForEach-Object Name)
Check 'no build script hardcodes 14.51.36231 (only the lock names it)' ($versionMentions.Count -eq 0) ($versionMentions -join ',')
Check 'pinning never writes Visual Studio configuration, the registry or the installer' (
    $pinText -notmatch '(?i)Set-ItemProperty|New-ItemProperty|HKLM:|HKCU:|setup\.exe|vs_installer|vs_setup|\[Environment\]::SetEnvironmentVariable')
Check 'pinning uses documented vswhere discovery, not machine paths' (
    $pinText -match "-requires 'Microsoft\.VisualStudio\.Component\.VC\.Tools\.x86\.x64'" -and $pinText -notmatch 'Program Files\\Microsoft Visual Studio\\18')

# --------------------------------------------------------- E. runtime pack
Write-Output 'E. runtime-pack heap telemetry'
$platform = [System.IO.File]::ReadAllText((Join-Path $repo 'tools\dotnet\runtime-pack\src\platform\guidexos_nativeaot_platform.cpp')).Replace("`r`n", "`n")
$baseline = ((& git -C $repo show "${KernelBaselineRevision}:tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_platform.cpp") -join "`n") + "`n"
# Remove each "#if defined(GUIDEXOS_NATIVEAOT_HEAP_TELEMETRY)" block up to its
# matching #endif (nested conditionals counted). A block that stands alone
# between blank lines also takes one of those blank lines with it.
function Remove-TelemetryBlocks([string]$Text) {
    $lines = $Text.Split("`n")
    $kept = [System.Collections.Generic.List[string]]::new()
    for ($i = 0; $i -lt $lines.Length; $i++) {
        if ($lines[$i] -ne '#if defined(GUIDEXOS_NATIVEAOT_HEAP_TELEMETRY)') { $kept.Add($lines[$i]); continue }
        $depth = 0
        for (; $i -lt $lines.Length; $i++) {
            if ($lines[$i] -match '^#if') { $depth++ }
            elseif ($lines[$i] -match '^#endif') { $depth--; if ($depth -eq 0) { break } }
        }
        if ($kept.Count -gt 0 -and $kept[$kept.Count - 1] -eq '' -and $i + 1 -lt $lines.Length -and $lines[$i + 1] -eq '') { $i++ }
    }
    return ($kept -join "`n")
}
$stripped = Remove-TelemetryBlocks $platform
$blocks = [regex]::Matches($platform, '(?m)^#if defined\(GUIDEXOS_NATIVEAOT_HEAP_TELEMETRY\)$').Count
Check "platform source minus its $blocks telemetry blocks equals the R3A2 source byte for byte" ($stripped -eq $baseline) "stripped=$($stripped.Length) baseline=$($baseline.Length)"
$impl = [regex]::Match($platform, '(?ms)^constexpr uint32_t kHeapTelemetryLineLimit.*?^void guideXosHeapTelemetryOnFailFast.*?^}\n').Value
Check 'telemetry implementation found' ($impl.Length -gt 1000)
Check 'telemetry never allocates or enters the allocator' (
    $impl -notmatch '\bnew\b|malloc|RhpNew|guideXosStock|RhpGcAlloc|Alloc\(|managed' -or
    ($impl -replace '(?m)//.*$', '') -notmatch '\bnew\b|malloc|RhpNew|guideXosStock|RhpGcAlloc|Alloc\(')
Check 'telemetry only reads the allocation context and writes COM1' (
    ($impl -replace '(?m)//.*$', '') -notmatch '\*reinterpret_cast<void\*\*>\([^)]*\)\s*=[^=]')
Check 'telemetry refuses non-persistent, real-GC and C108 profiles at compile time' (
    $platform -match '(?s)#if !defined\(GUIDEXOS_NATIVEAOT_MANAGED_ALLOCATION\) \|\| \\\n    defined\(GUIDEXOS_NATIVEAOT_REAL_GC_ALLOCATION\) \|\| \\\n    !defined\(GUIDEXOS_NATIVEAOT_PERSISTENT_COMPOSITE_LIFECYCLE\) \|\| \\\n    defined\(GUIDEXOS_NATIVEAOT_C108_TLS_LIFECYCLE\)\n#error')
Check 'entry telemetry runs after initializeRuntimeState and before the stock transition' (
    $platform -match '(?s)    initializeRuntimeState\(block\);\n#if defined\(GUIDEXOS_NATIVEAOT_C188R12R4R5R2R3_MANAGED_ENTRY_PROBE\).*?#endif\n#if defined\(GUIDEXOS_NATIVEAOT_HEAP_TELEMETRY\)\n    guideXosHeapTelemetryOnEnter\(block\);\n#endif\n#if defined\(GUIDEXOS_NATIVEAOT_C188R12R4R5R4_THREADSTORE_READINESS\)')
Check 'return telemetry runs before the transition frame is restored' (
    $platform -match '(?s)guideXosFailFast\(4u\);\n    \}\n#if defined\(GUIDEXOS_NATIVEAOT_HEAP_TELEMETRY\)\n    guideXosHeapTelemetryOnReturn\(currentTlsBlock\(\)\);\n#endif\n    \*reinterpret_cast<void\*\*>\(cell \+ kRuntimeCellTransitionFrameOffset\) = transitionFrame\[0\];')
Check 'fail-fast reports the arena before stopping' ($platform -match '(?s)\[\[noreturn\]\] void guideXosFailFast\(gx_uint32 reason\) \{\n#endif\n#if defined\(GUIDEXOS_NATIVEAOT_HEAP_TELEMETRY\)\n    guideXosHeapTelemetryOnFailFast\(reason\);')
Check 'telemetry output is bounded (256 lines, change-driven after 4)' ($impl -match 'kHeapTelemetryLineLimit = 256u' -and $impl -match 'kHeapTelemetryAlwaysReport = 4u')
Check 'runtime-pack builder defines telemetry only with -HeapTelemetry' ($runtimeBuilder.Contains("`$(if (`$HeapTelemetry) { '/DGUIDEXOS_NATIVEAOT_HEAP_TELEMETRY' } else { '' })"))
Check 'runtime-pack builder refuses telemetry outside the persistent allocating arena' ($runtimeBuilder -match 'if \(\$HeapTelemetry -and \(-not \$ManagedAllocation -or -not \$PersistentCompositeLifecycle -or \$C188R12R4R5GcOwnershipProof -or \$ThreadStaticLifecycleDiagnostics\)\)')
Check 'runtime-pack manifest records heapTelemetry and msvcToolset' ($runtimeBuilder -match 'heapTelemetry = \[bool\]\$HeapTelemetry' -and $runtimeBuilder -match 'msvcToolset = if \(\$msvcPin\)')
Check 'Primary64KiB remains the runtime-pack default' ($runtimeBuilder -match '\[string\]\$HeapConfiguration = "Primary64KiB"')
$failFastSites = [regex]::Matches($platform, 'guideXosFailFast\(6u\);').Count
Check "arena exhaustion still fail-fasts with reason 6 ($failFastSites sites)" ($failFastSites -eq [regex]::Matches($baseline, 'guideXosFailFast\(6u\);').Count)
foreach ($path in @('kernel', 'runtime', 'guideXOSBootLoader')) {
    $null = & git -C $repo diff --quiet $KernelBaselineRevision -- $path
    $clean = $LASTEXITCODE -eq 0
    $untracked = @(& git -C $repo ls-files --others --exclude-standard -- $path)
    Check "unchanged since R3A2: $path" ($clean -and $untracked.Length -eq 0)
}

# ------------------------------------------------- F. telemetry predicates
Write-Output 'F. guest telemetry and input predicates'
function Stat([string]$Phase, [int]$Seq, [uint64]$Consumed, [uint64]$High, [int]$Enters, [int]$Returns, [string]$Context = 'arena', [uint64]$Oom = 0, [uint64]$Base = 0x1001E9580) {
    $cursor = $Base + $Consumed
    return ('[NATIVEAOT-HEAP-STAT] phase={0} seq={1:X16} enters={2:X16} returns={3:X16} context={4} base={5:X16} capacity={6:X16} cursor={7:X16} consumed={8:X16} remaining={9:X16} highWater={10:X16} arrayAllocations={11:X16} outOfMemory={12:X16} contractFailures={13:X16} suppressed={14:X16} reason={15:X16} live=unmeasured reclaim=none' -f
        $Phase, $Seq, $Enters, $Returns, $Context, $Base, 65536, $cursor, $Consumed, (65536 - $Consumed), $High, 12, $Oom, 0, 0, 0)
}
$good = @(
    '[PRIV] foundation=valid cpu=0 gdt=7'
    '[NATIVEAOT-HEAP] action=initialize count=0000000000000001 base=00000001001E9580 bytes=0000000000010000 reason=initial-managed-thread-attachment'
    (Stat 'enter' 1 0 0 1 0)
    (Stat 'return' 2 13832 13832 1 1)
    '[C150-SURFACE] action=create appId=com.guidexos.apps.managed.notes generation=00000001 window=000003E8 result=PASS'
    '[C102-MANAGED-OUTPUT] C166-ORDINARY-READY app=ManagedNotes render=PASS'
    (Stat 'return' 3 30000 30000 2 2)
    '[C138-NATIVE-INPUT] kind=pointer-move x=00000064 y=00000064 result=PASS'
    '[C102-MANAGED-OUTPUT] C120-POINTER target=document result=PASS'
    '[C102-MANAGED-OUTPUT] R3A4-NOTES-INPUT seq=1 kind=key-char value=103 route=changed active=document focused=1 len=1 caret=1 text=[g]'
    (Stat 'return' 4 30100 30100 4 4)
    '[C116-NATIVE-INPUT] kind=key-char value=00000067 shift=00000000 result=PASS'
    '[C102-MANAGED-OUTPUT] R3A4-NOTES-INPUT seq=2 kind=key-char value=120 route=changed active=document focused=1 len=2 caret=2 text=[gx]'
    (Stat 'return' 5 30200 30200 5 5)
    '[C116-NATIVE-INPUT] kind=key-char value=00000078 shift=00000000 result=PASS'
    '[KERNEL] Entering main loop (waiting for input)...'
) -join "`n"
$eval = Get-R3A4GuestEvaluation -Serial $good -TypedText 'gx'
Check 'a consistent synthetic guest log passes M2-M8 and M10' ($null -eq $eval.FirstIncomplete) (($eval.Notes) -join '; ')
Check 'post-launch sample is the last line between render and first input' ($null -ne $eval.AfterLaunch -and $eval.AfterLaunch.Consumed -eq 30000 -and $eval.AfterLaunch.Remaining -eq 35536)
Check 'final sample reports high-water and remaining capacity' ($null -ne $eval.Final -and $eval.Final.HighWater -eq 30200 -and $eval.Final.Remaining -eq 35336)
function Expect-Mutant([string]$Name, [string]$Serial, [string]$Milestone, [string]$Typed = 'gx') {
    $result = Get-R3A4GuestEvaluation -Serial $Serial -TypedText $Typed
    Check "mutant rejected at $Milestone : $Name" ($result.FirstIncomplete -eq $Milestone) "first=$($result.FirstIncomplete) $($result.Notes -join '; ')"
}
Expect-Mutant 'second heap initialize' ($good + "`n[NATIVEAOT-HEAP] action=initialize count=0000000000000002 base=00000001001E9580 bytes=0000000000010000 reason=initial-managed-thread-attachment") 'M3'
Expect-Mutant 'remaining drifts from capacity - consumed' ($good.Replace((Stat 'return' 3 30000 30000 2 2), (Stat 'return' 3 30000 30000 2 2).Replace('remaining=0000000000008AD0', 'remaining=0000000000008AD8'))) 'M5'
Expect-Mutant 'foreign allocation context' ($good.Replace((Stat 'return' 3 30000 30000 2 2), (Stat 'return' 3 30000 30000 2 2 'foreign'))) 'M5'
Expect-Mutant 'high-water decreases' ($good.Replace((Stat 'return' 5 30200 30200 5 5), (Stat 'return' 5 30200 30199 5 5))) 'M5'
Expect-Mutant 'no telemetry between render and first input' ($good.Replace((Stat 'return' 3 30000 30000 2 2) + "`n", '').Replace('seq=0000000000000004', 'seq=0000000000000003').Replace('seq=0000000000000005', 'seq=0000000000000004')) 'M5'
Expect-Mutant 'kernel never delivered x' ($good.Replace('[C116-NATIVE-INPUT] kind=key-char value=00000078 shift=00000000 result=PASS', '[C116-NATIVE-INPUT] kind=key-char value=00000078 shift=00000000 result=IGNORED')) 'M6'
Expect-Mutant 'Notes ignored the character' ($good.Replace('value=120 route=changed', 'value=120 route=ignored')) 'M7'
Expect-Mutant 'Notes length did not advance' ($good.Replace('len=2 caret=2 text=[gx]', 'len=1 caret=2 text=[gx]')) 'M7'
Expect-Mutant 'input routed to another control' ($good.Replace('value=103 route=changed active=document', 'value=103 route=changed active=control')) 'M7'
Expect-Mutant 'document text lacks the typed string' ($good.Replace('text=[gx]', 'text=[gy]')) 'M7'
Expect-Mutant 'allocation fail-fast reported' ($good + "`n" + (Stat 'failfast' 6 65530 65530 6 5 'arena' 1)) 'M10'
Expect-Mutant 'page fault in the log' ($good + "`n[PageFault] at 0x0") 'M10'

# ------------------------------------------------------------ G. Notes input
Write-Output 'G. Notes input evidence'
$notesSource = [System.IO.File]::ReadAllText((Join-Path $repo 'samples\managed\HostLogProof\Applications\ManagedNotes.cs')).Replace("`r`n", "`n")
$evidence = [System.IO.File]::ReadAllText((Join-Path $repo 'samples\managed\HostLogProof\Applications\ManagedNotesR3A4.cs')).Replace("`r`n", "`n")
$csproj = Get-Content -LiteralPath (Join-Path $repo 'samples\managed\HostLogProof\HostLogProof.csproj') -Raw
Check 'evidence hook follows the real C120 routing call, under its define only' (
    $notesSource.Contains("        GuideXosControlHostResult routeResult = _mainControlHost.HandleInput(input);`n#if HOSTLOGPROOF_R3A4_NOTES_INPUT_EVIDENCE`n        LogR3A4NotesInput(host, input, routeResult);`n#endif`n"))
Check 'the hook is the only R3A4 change to ManagedNotes.cs' (
    ((& git -C $repo diff --numstat $KernelBaselineRevision -- samples/managed/HostLogProof/Applications/ManagedNotes.cs) -join '') -match '^3\s+0\s')
Check 'the evidence file compiles only under HOSTLOGPROOF_R3A4_NOTES_INPUT_EVIDENCE' ($evidence.StartsWith('#if HOSTLOGPROOF_R3A4_NOTES_INPUT_EVIDENCE') -and $evidence.TrimEnd().EndsWith('#endif'))
$code = ($evidence -replace '(?m)//.*$', '')
Check 'evidence is allocation-free (stackalloc + TryCopyUtf8To; no string, new, ToString or ToUtf8)' (
    $code -match 'stackalloc byte\[224\]' -and $code.Contains('TryCopyUtf8To(text, out int written)') -and
    $code -notmatch '\bnew\b|\.Text\b|ToString\(|ToUtf8\(|\$"|string\s|Encoding\.' )
Check 'evidence is bounded to 32 keyboard events and 48 text bytes' ($code -match 'R3A4InputEvidenceLimit = 32' -and $code -match 'R3A4InputEvidenceTextBytes = 48')
Check 'evidence never changes Notes state or routing' ($code -notmatch '_textArea\.(Handle|Set|Focus|Blur|Insert|Delete)|_mainControlHost\.(Handle|Try|Focus)')
Check 'csproj maps the property to the define' ($csproj -match "(?s)'\`$\(HostLogProofR3A4NotesInputEvidence\)' == 'true'.*?HOSTLOGPROOF_R3A4_NOTES_INPUT_EVIDENCE")
Check 'hostlog builder requires the C166 ordinary build for the evidence' ($hostlog -match '(?s)if \(\$R3A4NotesInputEvidence\) \{\s*if \(-not \$C166OrdinaryBuild\)')
$kernelBuilder = Get-Content -LiteralPath (Join-Path $repo 'scripts\dotnet\build-c188-production-kernel.ps1') -Raw
Check 'production kernel keeps the C116 text-input and C138 pointer transports' ($kernelBuilder.Contains("'GXOS_NATIVEAOT_C116_MANAGED_TEXT_INPUT'") -and $kernelBuilder.Contains("'GXOS_NATIVEAOT_C138_REUSABLE_SCROLLBAR'"))
$nativeApp = Get-Content -LiteralPath (Join-Path $repo 'kernel\core\nativeaot_application.cpp') -Raw
Check 'kernel reports key-char delivery with the managed result' ($nativeApp -match '(?s)invokeManagedInput\(\s*m_selector, kLaunchFlagInput \| kLaunchFlagInputKeyChar \| inputPayload\);.*?\[C116-NATIVE-INPUT\] kind=key-char value=')
Check 'kernel reports pointer-move in client coordinates' ($nativeApp.Contains('[C138-NATIVE-INPUT] kind=pointer-move x='))
Check 'Notes document hit region contains the runner click target (100,100)' ($notesSource -match '(?s)if \(x >= 20 && x < 20 \+ documentColumns \* 8 &&\s*y >= 72 && y < 72 \+ 4 \* 18\)')
$runner = Get-Content -LiteralPath (Join-Path $repo 'scripts\dotnet\run-recovery3-qac-guest.py') -Raw
Check 'runner accepts input only on guest serial evidence (kernel line and Notes line per key)' (
    $runner.Contains('kind=key-char value=%08X shift=[0-9A-F]{8} result=PASS') -and $runner.Contains('R3A4-NOTES-INPUT seq=\d+ kind=key-char value=%d'))
Check 'runner interaction is opt-in (manifests without it are unchanged)' ($runner.Contains('if manifest.get("interaction"):'))
# R3A4 guest finding: a split relative move produces one C138 report per step
# inside the client area; steering from the first report overshot the window.
Check 'runner steers from the settled (last) pointer report, never the first' (
    $runner.Contains('def wait_pointer_settled(') -and
    ([regex]::Matches($runner, 'wait_pointer_settled\("interaction-pointer-(calibrated|moved)"')).Count -eq 2 -and
    -not $runner.Contains('wait_serial("interaction-pointer-'))
$moveReports = @('0000012D 0000009C', '0000012D 0000009D', '00000105 0000009D', '000000DD 0000009D', '000000B5 0000009D',
    '0000008D 0000009D', '00000065 0000009D', '00000064 0000009D', '00000064 00000075', '00000064 00000065') |
    ForEach-Object { $p = $_ -split ' '; [pscustomobject]@{ X = [Convert]::ToInt32($p[0], 16); Y = [Convert]::ToInt32($p[1], 16) } }
$calibrated = $moveReports[1]
$settledAfterMove = $moveReports[-1]
Check 'guest pointer replay: settled calibration (301,157) and one move reach the (100,100) target within 2' (
    $calibrated.X -eq 301 -and $calibrated.Y -eq 157 -and [Math]::Abs($settledAfterMove.X - 100) -le 2 -and
    [Math]::Abs($settledAfterMove.Y - 100) -le 2 -and $moveReports[2].X -ne $settledAfterMove.X)
$hostedOut = Join-Path $ScratchRoot 'notes-input-host'
$hosted = (& dotnet run --project (Join-Path $repo 'samples\host\NotesInputR3A4\NotesInputR3A4.csproj') -c Release --artifacts-path $hostedOut 2>&1 | Out-String)
$hostedLine = [regex]::Match($hosted, 'R3A4-NOTES-INPUT-HOSTED .*')
Check 'hosted Notes editor route: unfocused input ignored, focused input exact, no per-character allocation' (
    $LASTEXITCODE -eq 0 -and $hostedLine.Success -and $hostedLine.Value -match 'maxRouteBytesPerChar=0 evidenceReadBytes=0 text=\[gx r3a4\] cases=16 failures=0 result=PASS') $hostedLine.Value
Write-Output "  $($hostedLine.Value.Trim())"

# ---------------------------------------------------------------- H. build
Write-Output 'H. candidate build gate'
if (-not [string]::IsNullOrWhiteSpace($CandidateRoot)) {
    $violations = @(Test-R3A4ProductionBuild -BuildRoot $CandidateRoot -LockPath $lockPath)
    Check 'R3A4 build gate accepts the candidate' ($violations.Count -eq 0) ($violations -join ',')
    $launch = @(Test-C188ProductionLaunchProfile -ElfPath (Join-Path $CandidateRoot 'nativeaot\artifacts\HostLogProof.elf') -RuntimePackManifestPath (Join-Path $CandidateRoot 'runtime-pack\runtime-pack.manifest.json'))
    Check 'R3A3 launch-profile gate still accepts the candidate' ($launch.Count -eq 0) ($launch -join ',')
    $qual = Get-Content -LiteralPath (Join-Path $CandidateRoot 'production-nativeaot-qualification.json') -Raw | ConvertFrom-Json
    Check 'qualification manifest records the pinned toolset, both gates and the 64 KiB arena' (
        $qual.result -eq 'PASS' -and $qual.launchProfileGate -eq 'PASS' -and $qual.r3a4BuildGate -eq 'PASS' -and
        $qual.msvcToolset.vcToolsVersion -eq '14.51.36231' -and $qual.msvcToolset.peLinkerVersion -eq '14.51' -and
        [long]$qual.managedHeapBytes -eq 65536 -and $qual.managedHeapConfiguration -eq 'Primary64KiB' -and
        $qual.elfSha256 -eq (Get-FileHash -LiteralPath (Join-Path $CandidateRoot 'nativeaot\artifacts\HostLogProof.elf') -Algorithm SHA256).Hash)

    function New-MutantRoot([string]$Name) {
        $root = Join-Path $ScratchRoot "mutant-$Name"
        foreach ($relative in @('nativeaot\artifacts\msvc-toolset.json', 'nativeaot\artifacts\build-native-hostlog.log',
                                'nativeaot\artifacts\HostLogProof.exe', 'nativeaot\artifacts\HostLogProof.elf',
                                'runtime-pack\runtime-pack.manifest.json')) {
            $target = Join-Path $root $relative
            $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target)
            Copy-Item -LiteralPath (Join-Path $CandidateRoot $relative) -Destination $target
        }
        return $root
    }
    function Expect-BuildMutant([string]$Name, [scriptblock]$Mutate, [string]$Expected) {
        $root = New-MutantRoot $Name
        & $Mutate $root
        $found = @(Test-R3A4ProductionBuild -BuildRoot $root -LockPath $lockPath)
        Check "build mutant rejected: $Name" (@($found | Where-Object { $_ -like $Expected }).Count -ge 1) ($found -join ',')
    }
    Expect-BuildMutant 'managed toolset recorded as 14.52.37025' { param($r) $p = Join-Path $r 'nativeaot\artifacts\msvc-toolset.json'; (Get-Content $p -Raw).Replace('"vcToolsVersion": "14.51.36231"', '"vcToolsVersion": "14.52.37025"') | Set-Content $p } 'managed-toolset-14.52.37025'
    Expect-BuildMutant 'runtime pack built without the pin' { param($r) $p = Join-Path $r 'runtime-pack\runtime-pack.manifest.json'; $m = Get-Content $p -Raw | ConvertFrom-Json; $m.msvcToolset = $null; $m | ConvertTo-Json -Depth 12 | Set-Content $p } 'runtime-pack-toolset-unrecorded'
    Expect-BuildMutant 'log shows another MSVC toolset' { param($r) Add-Content -LiteralPath (Join-Path $r 'nativeaot\artifacts\build-native-hostlog.log') -Value 'C:\VS\VC\Tools\MSVC\14.52.37025\bin\Hostx64\x64\link.exe /OUT:x' } 'log-mentions-msvc-14.52.37025'
    Expect-BuildMutant 'first link.exe on PATH is not the pinned one' { param($r) $p = Join-Path $r 'nativeaot\artifacts\build-native-hostlog.log'; "C:\Program Files\Git\usr\bin\link.exe`r`n" + (Get-Content $p -Raw) | Set-Content $p -NoNewline } 'log-first-link-not-pinned'
    Expect-BuildMutant 'PE linked by 14.52' { param($r) $p = Join-Path $r 'nativeaot\artifacts\HostLogProof.exe'; $b = [System.IO.File]::ReadAllBytes($p); $o = [BitConverter]::ToInt32($b, 0x3C); $b[$o + 27] = 52; [System.IO.File]::WriteAllBytes($p, $b) } 'pe-linker-version-14.52*'
    Expect-BuildMutant 'heap telemetry disabled' { param($r) $p = Join-Path $r 'runtime-pack\runtime-pack.manifest.json'; $m = Get-Content $p -Raw | ConvertFrom-Json; $m.heapTelemetry = $false; $m | ConvertTo-Json -Depth 12 | Set-Content $p } 'runtime-pack-heap-telemetry-disabled'
    Expect-BuildMutant 'arena enlarged to 128 KiB' { param($r) $p = Join-Path $r 'runtime-pack\runtime-pack.manifest.json'; $m = Get-Content $p -Raw | ConvertFrom-Json; $m.managedHeapBytes = 131072; $m | ConvertTo-Json -Depth 12 | Set-Content $p } 'arena-not-primary64kib'
    Expect-BuildMutant 'ELF without Notes input evidence' { param($r) $p = Join-Path $r 'nativeaot\artifacts\HostLogProof.elf'; $b = [System.IO.File]::ReadAllBytes($p); $s = [System.Text.Encoding]::ASCII.GetString($b); $i = $s.IndexOf('R3A4-NOTES-INPUT seq='); $b[$i] = 0x58; [System.IO.File]::WriteAllBytes($p, $b) } 'elf-missing-R3A4-NOTES-INPUT*'
    $r3a3Violations = @(Test-R3A4ProductionBuild -BuildRoot $R3A3CandidateRoot -LockPath $lockPath)
    Check 'the unpinned R3A3 candidate is rejected by the R3A4 gate' ($r3a3Violations.Count -gt 0) ($r3a3Violations -join ',')
} else {
    Write-Output '  (no -CandidateRoot: candidate checks not run)'
}

Remove-Item -LiteralPath $ScratchRoot -Recurse -Force
$result = if ($script:failures.Count -eq 0) { 'PASS' } else { 'FAIL' }
Write-Output "DOTNET_R3A4_HOSTED=$result total_checks=$($script:checks) failures=$($script:failures.Count)"
if ($script:failures.Count -ne 0) { exit 1 }
