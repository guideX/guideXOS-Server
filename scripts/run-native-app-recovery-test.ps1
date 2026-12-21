[CmdletBinding()]
param([string]$OutputDirectory = 'out/validation/security3h2')
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
New-Item -ItemType Directory -Force $OutputDirectory | Out-Null
$binary = Join-Path ([IO.Path]::GetFullPath($OutputDirectory)) 'recovery-test.exe'
& g++ -std=c++14 -Wall -Wextra -Werror -O2 -iquote kernel/core/include `
    tests/native_app_recovery_test.cpp kernel/core/native_app_recovery.cpp `
    kernel/core/managed_execution.cpp kernel/core/identity.cpp `
    kernel/core/identity_runtime.cpp kernel/core/authentication.cpp -o $binary
if ($LASTEXITCODE -ne 0) { throw 'Recovery test compilation failed.' }
& $binary
if ($LASTEXITCODE -ne 0) { throw 'Recovery tests failed.' }
