[CmdletBinding()]
param([string]$OutputDirectory = 'out/validation/security3h1')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$binary = Join-Path ([IO.Path]::GetFullPath($OutputDirectory)) 'health-test.exe'
$compiler = Get-Command g++ -ErrorAction Stop
& $compiler.Source -std=c++14 -Wall -Wextra -Werror -O2 -iquote kernel/core/include `
    tests/native_app_health_test.cpp kernel/core/native_app_health.cpp `
    kernel/core/managed_execution.cpp kernel/core/identity.cpp `
    kernel/core/identity_runtime.cpp kernel/core/authentication.cpp -o $binary
if ($LASTEXITCODE -ne 0) { throw 'Health test compilation failed.' }
& $binary
if ($LASTEXITCODE -ne 0) { throw 'Health tests failed.' }
