[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SqlRoot,
    [Parameter(Mandatory)][string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
$out = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $out) { throw 'Output directory must be new' }
New-Item -ItemType Directory -Path $out | Out-Null
$tempDir = Join-Path $out 'temp'
New-Item -ItemType Directory -Path $tempDir | Out-Null
$env:TEMP = $tempDir
$env:TMP = $tempDir
$env:TMPDIR = $tempDir
$env:GX_NDB_FIXTURE_ROOT = $tempDir
$compiler = (Get-Command g++.exe -ErrorAction Stop).Source
$database = Join-Path $SqlRoot 'database'
$common = @('-std=c++14', '-ffreestanding', '-O2', '-Wall', '-Wextra',
    '-nostdlib', '-fno-builtin', '-fno-exceptions', '-fno-rtti', '-DGXOS_BARE_METAL',
    '-m64', '-mcmodel=large', '-mno-red-zone', '-mno-mmx', '-mno-sse', '-mno-sse2',
    '-fno-pic', '-fno-pie', '-mno-stack-arg-probe', '-fno-stack-check', '-fno-stack-protector',
    '-I', $database, '-I', (Join-Path $database 'portable'))
$log = Join-Path $out 'commands.log'
function Invoke-CompilerProbe([string[]]$Arguments, [string]$Name) {
    $command = '"' + $compiler + '" ' + (($Arguments | ForEach-Object { '"' + $_ + '"' }) -join ' ')
    Add-Content -LiteralPath $log -Value $command
    $oldPreference = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        & $compiler @Arguments 2>&1 | Out-File -LiteralPath (Join-Path $out ($Name + '.log')) -Encoding utf8
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $oldPreference }
    Add-Content -LiteralPath $log -Value ("exit=" + $code)
    return $code
}
& $compiler --version | Out-File (Join-Path $out 'compiler-version.txt')
& $compiler -print-prog-name=ld | Out-File (Join-Path $out 'linker-path.txt')
& ld.exe --version | Out-File (Join-Path $out 'linker-version.txt')
$units = @('database_engine', 'database_file', 'database_header', 'database_native_io',
    'database_relational', 'database_transaction', 'database_wal', 'database_buffer',
    'database_catalog', 'database_heap', 'database_index', 'database_page',
    'database_io', 'database_sql')
$objects = @()
foreach ($unit in $units) {
    $source = Join-Path $database ($unit + '.cpp')
    $object = Join-Path $tempDir ($unit + '.o')
    $strict = $common + @('-nostdinc++', '-c', $source, '-o', $object)
    $code = Invoke-CompilerProbe $strict ($unit + '-strict')
    if ($code -eq 0) { $objects += $object }
    # Expose the next compiler frontier with the toolchain's C++ headers.
    if ($unit -in @('database_engine', 'database_relational', 'database_transaction', 'database_wal')) {
        $withHeaders = $common + @('-c', $source, '-o', (Join-Path $tempDir ($unit + '-headers.o')))
        $null = Invoke-CompilerProbe $withHeaders ($unit + '-headers')
    }
}
if ($objects.Count -eq $units.Count) {
    # This is only an object-level link probe; the production entry point and
    # the remaining engine dependencies still require explicit linkage.
    $null = Invoke-CompilerProbe ($common + @('-r') + $objects + @('-o', (Join-Path $tempDir 'sql-combined.o'))) 'partial-link'
} else {
    Add-Content -LiteralPath $log -Value 'Link deferred: required production objects failed to compile.'
}
Write-Output "Probe logs: $out"
