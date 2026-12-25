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
$testExecutable = Join-Path $outputPath 'amd64_protected_resource_syscall_contract_test.exe'
$testSource = Join-Path $repoRoot 'tests\amd64_protected_resource_syscall_contract_test.cpp'

& $compiler.Source -std=c++14 -O2 -Wall -Wextra -fno-exceptions -fno-rtti `
    '-I' (Join-Path $repoRoot 'kernel\core\include') `
    $testSource -o $testExecutable
if ($LASTEXITCODE -ne 0) {
    throw "Protected resource syscall contract compile failed with exit code $LASTEXITCODE"
}

& $testExecutable
if ($LASTEXITCODE -ne 0) {
    throw "Protected resource syscall contract regression failed with check code $LASTEXITCODE"
}

Write-Output 'PASS: versioned int 0x80 arguments, preserved legacy EXIT number, user bounds/permissions, CPL3 origin, and owner/generation checks'
Write-Output 'LIMIT: hosted contract checks do not prove page-table walks or guest execution'
Write-Output "TEST_EXE=$testExecutable"
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $testExecutable -Algorithm SHA256).Hash.ToLowerInvariant())"
