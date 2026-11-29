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
$testExecutable = Join-Path $outputPath 'amd64_timer_preemption_contract_test.exe'
$testSource = Join-Path $repoRoot 'tests\amd64_timer_preemption_contract_test.cpp'

& $compiler.Source -std=c++14 -O2 -Wall -Wextra -fno-exceptions -fno-rtti `
    '-I' (Join-Path $repoRoot 'kernel\core\include') `
    $testSource -o $testExecutable
if ($LASTEXITCODE -ne 0) {
    throw "AMD64 timer-preemption contract compile failed with exit code $LASTEXITCODE"
}

& $testExecutable
if ($LASTEXITCODE -ne 0) {
    throw "AMD64 timer-preemption contract regression failed with check code $LASTEXITCODE"
}

Write-Output 'PASS: IRQ0 frame layout, CPL3 eligibility, task-state transitions, and IF restoration policy'
Write-Output 'LIMIT: hosted contract test only; it does not establish hardware interrupt delivery or guest preemption'
Write-Output "TEST_EXE=$testExecutable"
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $testExecutable -Algorithm SHA256).Hash.ToLowerInvariant())"
