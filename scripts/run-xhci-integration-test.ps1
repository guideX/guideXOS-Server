$ErrorActionPreference='Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
$dir='out/dm38-6r4-tests'
New-Item -ItemType Directory -Force $dir | Out-Null
& g++ -std=c++14 -O2 -Wall -Wextra -pthread -iquote kernel/core/include tests/xhci_integration_test.cpp kernel/core/xhci_live_transport.cpp -o "$dir/xhci_integration.exe"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& "$dir/xhci_integration.exe"
exit $LASTEXITCODE
