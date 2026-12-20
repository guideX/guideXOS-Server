[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$compiler = (Get-Command g++.exe -ErrorAction Stop).Source
$output = Join-Path $root 'out/input3d-r17r4'
New-Item -ItemType Directory -Force $output | Out-Null
$exe = Join-Path $output 'iommu_manager_test.exe'
& $compiler -std=c++14 -Wall -Wextra -Werror -O2 -iquote (Join-Path $root 'kernel/core/include') (Join-Path $root 'tests/iommu_manager_test.cpp') -o $exe
if ($LASTEXITCODE) { throw 'IOMMU manager compilation failed' }
& $exe
if ($LASTEXITCODE) { throw 'IOMMU manager test failed' }
