[CmdletBinding()]
param([string]$OutputDirectory = '')

$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
if (!$OutputDirectory) {
    $OutputDirectory = Join-Path $repoRoot ('out/recovery1-return43-' + [Guid]::NewGuid().ToString('N'))
}
$source = [IO.File]::ReadAllText((Join-Path $repoRoot 'tests/compiler_build_service_host_test.cpp'))
$marker = '    gx_build_snapshot recovered = {};'
if ([regex]::Matches($source, [regex]::Escape($marker)).Count -ne 1) {
    throw 'Cannot identify the hosted recovery Build fixture point.'
}
$source = $source.Replace($marker, '    put("/Workspace/src/main.c", "int gx_main(void* ctx) { return 43; }");' + "`r`n" + $marker)
$sourcePath = Join-Path $repoRoot ('out/recovery1-return43-' + [Guid]::NewGuid().ToString('N') + '.cpp')
[IO.File]::WriteAllText($sourcePath, $source)
$driver = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'run-compiler-build-service-host-test.ps1'))
$driver = $driver.Replace('$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot ''..''))', '$repoRoot = (Get-Location).Path')
$driver = $driver.Replace("(Join-Path `$repoRoot 'tests/compiler_build_service_host_test.cpp')", ("'$sourcePath'"))
Push-Location $repoRoot
try {
    & ([scriptblock]::Create($driver)) -OutputDirectory $OutputDirectory
} finally {
    Pop-Location
}
