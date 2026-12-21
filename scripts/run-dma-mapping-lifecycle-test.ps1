$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
$dir = Join-Path (Get-Location) 'out/dm38-6r1-tests'
New-Item -ItemType Directory -Force -Path $dir | Out-Null
$compiler = (Get-Command g++ -ErrorAction Stop).Source
& $compiler -std=c++14 -O2 -Wall -Wextra -iquote kernel/core/include tests/dma_mapping_lifecycle_test.cpp kernel/core/dma_authority.cpp -o "$dir/lifecycle.exe"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& "$dir/lifecycle.exe"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& $compiler -std=c++14 -O2 -Wall -Wextra -iquote kernel/core/include tests/vtd_image_test.cpp -o "$dir/vtd-image.exe"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& "$dir/vtd-image.exe"
exit $LASTEXITCODE
