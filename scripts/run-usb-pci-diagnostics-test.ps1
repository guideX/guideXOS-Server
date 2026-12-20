$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
$compiler = Get-Command g++.exe -ErrorAction Stop
$output = Join-Path $root 'out/usb_pci_diagnostics_test.exe'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler.Source -std=c++17 -O2 -Wall -Wextra -iquote kernel/core/include tests/usb_pci_diagnostics_test.cpp -o $output
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $output
exit $LASTEXITCODE
