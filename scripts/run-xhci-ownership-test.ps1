$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
$dir='out/dm38-6r3-tests'
New-Item -ItemType Directory -Force $dir | Out-Null
$compiler=(Get-Command g++ -ErrorAction Stop).Source
& $compiler -std=c++14 -O2 -Wall -Wextra -iquote kernel/core/include tests/xhci_ownership_test.cpp -o "$dir/xhci_ownership.exe"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& "$dir/xhci_ownership.exe"
exit $LASTEXITCODE
