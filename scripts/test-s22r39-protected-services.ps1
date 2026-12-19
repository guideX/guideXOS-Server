param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force $out | Out-Null
& python (Join-Path $root 'tests/fixtures/s22r39/build.py') $out
if ($LASTEXITCODE -ne 0) { throw 'Fixture build failed' }
$exe = Join-Path $out 'protected-services-fixture-test.exe'
& g++ -std=c++14 -Wall -Wextra -Werror (Join-Path $root 'tests/protected_services_fixture_test.cpp') -o $exe
if ($LASTEXITCODE -ne 0) { throw 'Fixture contract compilation failed' }
& $exe (Join-Path $out 'APP.ELF')
if ($LASTEXITCODE -ne 0) { throw 'Fixture contract failed' }
