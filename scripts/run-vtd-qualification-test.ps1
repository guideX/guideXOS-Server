[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$compiler = (Get-Command g++.exe -ErrorAction Stop).Source
$output = Join-Path $root 'out/input3d-r16'
New-Item -ItemType Directory -Force $output | Out-Null
foreach ($test in 'vtd_image_test', 'vtd_qualification_test') {
    $exe = Join-Path $output ($test + '.exe')
    & $compiler -std=c++17 -Wall -Wextra -O2 -iquote (Join-Path $root 'kernel/core/include') (Join-Path $root "tests/$test.cpp") -o $exe
    if ($LASTEXITCODE) { throw "$test compilation failed" }
    & $exe
    if ($LASTEXITCODE) { throw "$test failed" }
}
