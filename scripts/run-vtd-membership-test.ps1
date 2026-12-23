$ErrorActionPreference='Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
$dir='out/dm38-6r4r2-tests'
New-Item -ItemType Directory -Force $dir | Out-Null
& g++ -std=c++14 -O2 -Wall -Wextra -iquote kernel/core/include tests/vtd_membership_test.cpp -o "$dir/vtd_membership.exe"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& "$dir/vtd_membership.exe"
exit $LASTEXITCODE
