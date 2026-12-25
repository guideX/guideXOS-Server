param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$compiler = Get-Command g++.exe -ErrorAction SilentlyContinue
if (-not $compiler) { $compiler = Get-Command g++ -ErrorAction Stop }
$testExecutable = Join-Path $outputPath 'amd64_task_termination_contract_test.exe'
$testSource = Join-Path $repoRoot 'tests\amd64_task_termination_contract_test.cpp'

& $compiler.Source -std=c++14 -O2 -Wall -Wextra -fno-exceptions -fno-rtti `
    '-I' (Join-Path $repoRoot 'kernel\core\include') `
    $testSource -o $testExecutable
if ($LASTEXITCODE -ne 0) {
    throw "AMD64 task-termination contract compile failed with exit code $LASTEXITCODE"
}

& $testExecutable
if ($LASTEXITCODE -ne 0) {
    throw "AMD64 task-termination contract regression failed with check code $LASTEXITCODE"
}

$assemblyPath = Join-Path $repoRoot 'kernel\arch\amd64\protected_task.asm'
$assembly = [IO.File]::ReadAllText($assemblyPath)
$handoffMatch = [regex]::Match($assembly, '(?s)gxos_amd64_abandon_irq0_to_kernel_continuation:.*?(?=\.s22r31_bad_kernel_cr3:)')
if (-not $handoffMatch.Success) {
    throw 'No dedicated IRQ-to-lifecycle continuation handoff was found.'
}
$handoff = $handoffMatch.Value
foreach ($required in @('mov cr3,', 'gxos_protected_task_kernel_fs_base',
                        'gxos_protected_task_kernel_gs_base',
                        'gxos_protected_task_kernel_resume_rsp',
                        'gxos_protected_task_kernel_resume_rflags',
                        'gxos_amd64_user_kernel_resume')) {
    if ($handoff -notmatch [regex]::Escape($required)) {
        throw "The continuation handoff is missing '$required'."
    }
}
$handoffInstructions = ($handoff -split "`r?`n" | ForEach-Object { ($_ -split ';', 2)[0] }) -join "`n"
if ($handoffInstructions -match '(?i)\biretq\b') {
    throw 'The cancellation handoff must not return through an interrupt frame.'
}

$mainSource = [IO.File]::ReadAllText((Join-Path $repoRoot 'kernel\core\main.cpp'))
$earlyDiagnosticMatch = [regex]::Match(
    $mainSource,
    '(?s)#if defined\(GXOS_ENABLE_CPL3_DIAGNOSTIC\).*?run_cpl3_diagnostic\(\).*?#endif')
if (-not $earlyDiagnosticMatch.Success -or
    $earlyDiagnosticMatch.Value -notmatch 'GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC') {
    throw 'The early diagnostic path must exclude S22R31 before storage and UserDataVolume initialization.'
}
$startupGate = [regex]::Match(
    $mainSource,
    '(?s)const bool s22r31StartupReady = cpl3_diagnostic_readiness\(.*?\);(?<gate>.*?)#endif')
if (-not $startupGate.Success -or
    $startupGate.Groups['gate'].Value -notmatch '(?s)if \(s22r31StartupReady\).*?run_cpl3_diagnostic\(\)') {
    throw 'S22R31 must enter CPL3 only after its post-mount/package readiness gate passes.'
}
$discoveryIndex = $mainSource.IndexOf('kernel::native_elf::discover();', [StringComparison]::Ordinal)
$startupIndex = $mainSource.IndexOf('const bool s22r31StartupReady', [StringComparison]::Ordinal)
if ($discoveryIndex -lt 0 -or $startupIndex -le $discoveryIndex) {
    throw 'S22R31 startup readiness must follow VFS mount and Native ELF package discovery.'
}

$taskSource = [IO.File]::ReadAllText((Join-Path $repoRoot 'kernel\core\protected_task.cpp'))
$cycleStart = $taskSource.IndexOf('static void run_diagnostic_cycles(void*)', [StringComparison]::Ordinal)
$cycleEnd = $taskSource.IndexOf('static void run_fault_recovery_stage(void* context)', [StringComparison]::Ordinal)
if ($cycleStart -lt 0 -or $cycleEnd -le $cycleStart) {
    throw 'Could not locate the diagnostic task sequencing implementation.'
}
$cycleSequence = $taskSource.Substring($cycleStart, $cycleEnd - $cycleStart)
$normalCyclesIndex = $cycleSequence.IndexOf('for (uint32_t cycle', [StringComparison]::Ordinal)
$timerPreemptionIndex = $cycleSequence.IndexOf('DiagnosticKind::TimerPreemption', [StringComparison]::Ordinal)
$gatePassIndex = $cycleSequence.IndexOf('[S22R31-GATE-A] mounts=PASS', [StringComparison]::Ordinal)
$terminationIndex = $cycleSequence.IndexOf('DiagnosticKind::TimerTermination', [StringComparison]::Ordinal)
if ($normalCyclesIndex -lt 0 -or $timerPreemptionIndex -le $normalCyclesIndex -or
    $gatePassIndex -le $timerPreemptionIndex -or $terminationIndex -le $gatePassIndex) {
    throw 'The non-cooperative task must remain behind three normal cycles, timer-preemption success, and Gate A.'
}

Write-Output 'PASS: cancellation identity/generation, lifecycle, eligibility, off-stack reap, and continuation contracts'
Write-Output 'PASS: assembly handoff restores kernel CR3/segments/FS/GS and enters the saved lifecycle continuation without IRETQ'
Write-Output 'PASS: S22R31 boot gate waits for post-mount/package readiness and normal task baselines before non-cooperative entry'
Write-Output 'LIMIT: hosted contract and source audit only; guest execution remains separate evidence'
Write-Output "TEST_EXE=$testExecutable"
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $testExecutable -Algorithm SHA256).Hash.ToLowerInvariant())"
