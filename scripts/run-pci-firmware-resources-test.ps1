$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$output = Join-Path $root 'out/input3d-r17r9/pci_firmware_resources_test.exe'
New-Item -ItemType Directory -Force (Split-Path -Parent $output) | Out-Null
& g++ -std=c++14 -Wall -Wextra -Werror -O2 -pthread (Join-Path $root 'tests/pci_firmware_resources_test.cpp') -o $output
if ($LASTEXITCODE) { throw 'PCI firmware test compilation failed' }
& $output
if ($LASTEXITCODE) { throw 'PCI firmware tests failed' }
