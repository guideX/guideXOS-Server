[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$output = Join-Path $root 'out/input3d-r17r7'
New-Item -ItemType Directory -Force $output | Out-Null
$exe = Join-Path $output 'ahci_observation_test.exe'
& g++ -std=c++14 -Wall -Wextra -Werror -O2 -iquote (Join-Path $root 'kernel/core/include') (Join-Path $root 'tests/ahci_observation_test.cpp') -o $exe
if ($LASTEXITCODE) { throw 'AHCI observation test compilation failed' }
& $exe
if ($LASTEXITCODE) { throw 'AHCI observation test failed' }
