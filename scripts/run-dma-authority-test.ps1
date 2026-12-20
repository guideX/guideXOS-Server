$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
New-Item -ItemType Directory -Force -Path out | Out-Null
& (Get-Command g++ -ErrorAction Stop).Source -std=c++14 -O2 -Wall -Wextra -iquote kernel/core/include tests/dma_authority_test.cpp kernel/core/dma_authority.cpp -o out/dma_authority_test.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& ./out/dma_authority_test.exe
exit $LASTEXITCODE
