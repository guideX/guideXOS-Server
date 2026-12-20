[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SqlRoot,
    [Parameter(Mandatory)][string]$SqlLibrary,
    [Parameter(Mandatory)][string]$OutputPath,
    [string]$FreestandingObjectDirectory
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$compiler = (Get-Command g++.exe -ErrorAction Stop).Source
$output = [IO.Path]::GetFullPath($OutputPath)
if (Test-Path -LiteralPath $output) { throw 'Output already exists' }
$includes = @('-iquote', "$root/kernel/core/include", '-iquote', "$SqlRoot/database",
    '-iquote', "$SqlRoot/database/portable", '-iquote', $root)
$sources = @("$root/kernel/core/native_database_file.cpp", "$root/kernel/core/native_sql_wal_sink.cpp",
    "$SqlRoot/database/database_checksum.cpp", "$SqlRoot/database/database_format.cpp",
    "$SqlRoot/database/portable/gx_allocator.cpp", "$SqlRoot/database/portable/gx_array.cpp",
    "$SqlRoot/database/portable/gx_page_codec.cpp", "$SqlRoot/database/portable/gx_wal_record.cpp",
    "$SqlRoot/database/portable/gx_wal_page_image.cpp", "$SqlRoot/database/portable/gx_wal_scan.cpp")
$objects = @()
if ($FreestandingObjectDirectory) {
    $objectDir = [IO.Path]::GetFullPath($FreestandingObjectDirectory)
    if (Test-Path -LiteralPath $objectDir) { throw 'Object directory already exists' }
    New-Item -ItemType Directory -Path $objectDir | Out-Null
    foreach ($source in $sources) {
        $object = Join-Path $objectDir (([IO.Path]::GetFileNameWithoutExtension($source)) + '.o')
        $flags = @('-std=c++14', '-ffreestanding', '-nostdinc++', '-nostdlib', '-fno-builtin',
            '-fno-exceptions', '-fno-rtti', '-Wall', '-Wextra', '-Werror',
            '-DGX_NATIVE_SQL_WAL_BOUNDARY=1') + $includes + @('-c', $source, '-o', $object)
        Write-Host "Running $compiler $($flags -join ' ')"
        & $compiler @flags
        if ($LASTEXITCODE -ne 0) { throw 'Freestanding object build failed' }
        $objects += $object
    }
}
$arguments = @('-std=c++14', '-Wall', '-Wextra', '-Werror',
    '-DGX_SQL_WAL_SINK_TEST=1', '-DGX_NATIVE_SQL_WAL_BOUNDARY=1',
    "$root/tests/native_database_file_bridge_test.cpp") + $includes
if ($FreestandingObjectDirectory) { $arguments += $objects }
else { $arguments += @($sources[0], $sources[1]) }
$arguments += @($SqlLibrary, '-pthread', '-o', $output)
Write-Host "Running $compiler $($arguments -join ' ')"
& $compiler @arguments
if ($LASTEXITCODE -ne 0) { throw 'WAL sink test build failed' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'WAL sink test failed' }
