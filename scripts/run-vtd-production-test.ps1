param([string]$CapturedDmar = "")
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
$dir=Join-Path (Get-Location) 'out/dm38-6r2-tests'
New-Item -ItemType Directory -Force -Path $dir | Out-Null
$compiler=(Get-Command g++ -ErrorAction Stop).Source
foreach ($test in 'vtd_production','acpi_dmar_handoff','dma_memory') {
    $exe=Join-Path $dir "$test.exe"
    & $compiler -std=c++14 -O2 -Wall -Wextra -iquote kernel/core/include "tests/${test}_test.cpp" -o $exe
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    if ($test -eq 'vtd_production' -and $CapturedDmar) { & $exe $CapturedDmar } else { & $exe }
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
