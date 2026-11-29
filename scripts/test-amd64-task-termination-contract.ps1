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
$handoffMatch = [regex]::Match($assembly, '(?s)gxos_amd64_abandon_irq0_to_kernel_continuation:.*?(?=gxos_amd64_enter_user:)')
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

Write-Output 'PASS: cancellation identity/generation, lifecycle, eligibility, off-stack reap, and continuation contracts'
Write-Output 'PASS: assembly handoff restores kernel CR3/segments/FS/GS and enters the saved lifecycle continuation without IRETQ'
Write-Output 'LIMIT: hosted contract and source audit only; guest execution remains separate evidence'
Write-Output "TEST_EXE=$testExecutable"
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $testExecutable -Algorithm SHA256).Hash.ToLowerInvariant())"
