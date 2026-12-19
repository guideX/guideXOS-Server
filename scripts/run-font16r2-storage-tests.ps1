[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
$out = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force -Path $out | Out-Null
$compiler = (Get-Command g++.exe -ErrorAction Stop).Source
$common = @('-std=c++17','-Wall','-Wextra','-O2','-iquote','kernel/core/include')
& $compiler @common 'tests/font16r2_ata_flush_test.cpp' '-o' (Join-Path $out 'ata-test.exe')
if ($LASTEXITCODE) { throw 'ATA test compilation failed' }
& (Join-Path $out 'ata-test.exe')
if ($LASTEXITCODE) { throw 'ATA tests failed' }
$sources = @('tests/font16r2_shutdown_test.cpp','kernel/core/block_device.cpp',
    'kernel/core/fs_fat.cpp','kernel/core/fs_ext4.cpp','kernel/core/vfs.cpp')
& $compiler @common '-include' 'tests/font16r2_serial_stub.h' @sources '-o' (Join-Path $out 'shutdown-test.exe')
if ($LASTEXITCODE) { throw 'Shutdown test compilation failed' }
foreach ($mode in @('success','multi','prior-write','timeout','unsupported','stale')) {
    & (Join-Path $out 'shutdown-test.exe') $mode
    if ($LASTEXITCODE) { throw "Shutdown test failed in $mode" }
}
