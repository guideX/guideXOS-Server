$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$compiler = 'C:\mingw64\bin\g++.exe'
$binary = Join-Path $repo 'out\validation\input_manager_keyboard_test.exe'
New-Item -ItemType Directory -Path (Split-Path -Parent $binary) -Force | Out-Null
$arguments = @(
    '-std=c++17', '-Wall', '-Wextra', '-O2', '-DGXOS_HOSTED_TEST=1',
    '-DGXOS_INPUT3D_DIAGNOSTICS=1', '-ffunction-sections', '-fdata-sections',
    '-iquote', 'kernel\core', '-iquote', 'kernel\core\include',
    '-Ikernel\arch\amd64\include',
    'tests\input_manager_keyboard_test.cpp',
    'kernel\core\input_manager.cpp',
    'kernel\core\display_input_mapper.cpp',
    'kernel\core\modern_input_diagnostics.cpp',
    '-Wl,--gc-sections', '-o', $binary
)
Write-Host "Running: $compiler $($arguments -join ' ')"
& $compiler @arguments
if ($LASTEXITCODE -ne 0) { throw "Input manager keyboard test build failed ($LASTEXITCODE)." }
& $binary
if ($LASTEXITCODE -ne 0) { throw "Input manager keyboard tests failed ($LASTEXITCODE)." }
Write-Host 'Input manager keyboard build and tests PASS.'
