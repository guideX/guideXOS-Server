[CmdletBinding()]
param([string]$OutputDirectory = 'out/validation/security3h3')
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
New-Item -ItemType Directory -Force $OutputDirectory | Out-Null
$binary = Join-Path ([IO.Path]::GetFullPath($OutputDirectory)) 'policy-test.exe'
& g++ -std=c++14 -Wall -Wextra -Werror -O2 -iquote kernel/core/include `
    tests/application_recovery_policy_test.cpp kernel/core/application_recovery_policy.cpp `
    kernel/core/application_recovery_view.cpp kernel/core/native_app_health.cpp `
    kernel/core/native_app_recovery.cpp kernel/core/managed_execution.cpp `
    kernel/core/identity.cpp kernel/core/identity_runtime.cpp kernel/core/authentication.cpp -o $binary
if ($LASTEXITCODE -ne 0) { throw 'Policy test compilation failed.' }
& $binary
if ($LASTEXITCODE -ne 0) { throw 'Policy tests failed.' }
