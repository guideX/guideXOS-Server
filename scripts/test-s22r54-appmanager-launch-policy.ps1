param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force $out | Out-Null
$exe = Join-Path $out 's22r54-appmanager-launch-policy-test.exe'
& g++ -std=c++14 -Wall -Wextra -Werror (Join-Path $root 'tests/s22r54_appmanager_launch_policy_test.cpp') -o $exe
if ($LASTEXITCODE -ne 0) { throw 'S22R54 AppManager launch policy compilation failed' }
& $exe
if ($LASTEXITCODE -ne 0) { throw 'S22R54 AppManager launch policy test failed' }
