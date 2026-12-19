[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SqlRoot,
    [Parameter(Mandatory)][string]$SqlLibrary,
    [Parameter(Mandatory)][string]$OutputPath
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$compiler = (Get-Command g++.exe -ErrorAction Stop).Source
$output = [IO.Path]::GetFullPath($OutputPath)
if (Test-Path -LiteralPath $output) { throw 'Output already exists' }
$arguments = @('-std=c++14', '-Wall', '-Wextra', '-Werror',
    '-DGX_SQL_HOSTED_BRIDGE_TEST=1', '-iquote', "$root/kernel/core/include",
    '-iquote', "$SqlRoot/database", '-iquote', $root,
    "$root/tests/native_database_file_bridge_test.cpp",
    "$root/kernel/core/native_database_file.cpp", $SqlLibrary,
    '-pthread', '-o', $output)
Write-Host "Running $compiler $($arguments -join ' ')"
& $compiler @arguments
if ($LASTEXITCODE -ne 0) { throw 'Adapter test build failed' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'Adapter test failed' }
