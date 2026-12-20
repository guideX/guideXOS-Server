$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$output = Join-Path $root 'out/input3d-r17r5'
New-Item -ItemType Directory -Force $output | Out-Null
$exe = Join-Path $output 'iommu_service_test.exe'
& g++ -std=c++14 -Wall -Wextra -Werror -O2 -DGXOS_IOMMU_HOSTED_TEST -iquote (Join-Path $root 'kernel/core/include') (Join-Path $root 'tests/iommu_service_test.cpp') (Join-Path $root 'kernel/core/iommu_service.cpp') -o $exe
if ($LASTEXITCODE) { throw 'IOMMU service test compilation failed' }
& $exe
if ($LASTEXITCODE) { throw 'IOMMU service test failed' }
