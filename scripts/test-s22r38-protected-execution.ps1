param([Parameter(Mandatory)][string]$OutputDirectory, [Parameter(Mandatory)][string]$ElfPath)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force $out | Out-Null
$exe = Join-Path $out 'protected-elf-execution-contract-test.exe'
& g++ -std=c++14 -Wall -Wextra -Werror (Join-Path $root 'tests/protected_elf_execution_contract_test.cpp') -o $exe
if ($LASTEXITCODE -ne 0) { throw 'Execution contract compilation failed' }
& $exe $ElfPath
if ($LASTEXITCODE -ne 0) { throw 'Execution contract failed' }
