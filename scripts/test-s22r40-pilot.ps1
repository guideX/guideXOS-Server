param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force $out | Out-Null
& python (Join-Path $root 'tests/fixtures/s22r40/build.py') $out
if ($LASTEXITCODE -ne 0) { throw 'Pilot build failed' }
$exe = Join-Path $out 'pilot-execution-contract.exe'
& g++ -std=c++14 -Wall -Wextra -Werror -DGXOS_S22R40_MANIFEST_VIEWER -DGXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC (Join-Path $root 'tests/protected_elf_execution_contract_test.cpp') -o $exe
if ($LASTEXITCODE -ne 0) { throw 'Pilot contract compilation failed' }
& $exe (Join-Path $out 'APP.ELF')
if ($LASTEXITCODE -ne 0) { throw 'Pilot execution contract failed' }
