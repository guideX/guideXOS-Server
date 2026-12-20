param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force $out | Out-Null
$exe = Join-Path $out 'protected-window-contract-test.exe'
& g++ -std=c++14 -Wall -Wextra -Werror -idirafter (Join-Path $root 'kernel/core/include') (Join-Path $root 'tests/protected_window_contract_test.cpp') -o $exe
if ($LASTEXITCODE -ne 0) { throw 'Window contract compilation failed' }
& $exe
if ($LASTEXITCODE -ne 0) { throw 'Window contract test failed' }
