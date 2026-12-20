[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$compiler = Get-Command gcc.exe -ErrorAction SilentlyContinue
if (-not $compiler) { $compiler = Get-Command gcc -ErrorAction Stop }
$cppCompiler = Get-Command g++.exe -ErrorAction SilentlyContinue
if (-not $cppCompiler) { $cppCompiler = Get-Command g++ -ErrorAction Stop }
$testExecutable = Join-Path $outputPath 'rexx_recovery8_entry_gate_test.exe'
$stackGateExecutable = Join-Path $outputPath 'rexx_recovery8_private_stack_gate_test.exe'
$profile = @('-DGXOS_BARE_METAL', '-DGXOS_REXX_INTEGRATION',
    '-DGXOS_REXX_RECOVERY7_GUARDED_STACK')
$gateObjects = foreach ($name in @('rexx_invocation_gate', 'rexx_private_stack')) {
    $object = Join-Path $outputPath "$name.o"
    $source = Join-Path $repoRoot "kernel/shell/$name.cpp"
    $flags = @('-std=c++14', '-O2', '-Wall', '-Wextra', '-fno-exceptions',
        '-fno-rtti') + $profile + @('-c', $source, '-o', $object)
    & $cppCompiler.Source @flags
    if ($LASTEXITCODE -ne 0) { throw "RECOVERY8 gate compile failed: $name" }
    $object
}
$sources = @(
    'rexx_lexer.c',
    'rexx_parser.c',
    'rexx_compiler.c',
    'rexx_data_stack.c',
    'rexx_vm.c',
    'rexx_builtin.c',
    'rexx_numeric.c',
    'rexx_output.c',
    'rexx_os_io.c',
    'rexx_cli.c',
    'tests/rexx_recovery8_entry_gate_test.c'
) | ForEach-Object { Join-Path $repoRoot $_ }

$arguments = @(
    '-std=c11', '-O2', '-Wall', '-Wextra'
) + $profile + @(
    "-I$repoRoot", "-I$(Join-Path $repoRoot 'kernel\shell')"
) + $sources + $gateObjects + @('-o', $testExecutable)

& $compiler.Source @arguments
if ($LASTEXITCODE -ne 0) {
    throw "RECOVERY8 entry-gate test compile failed with exit code $LASTEXITCODE"
}

& $testExecutable
if ($LASTEXITCODE -ne 0) {
    throw "RECOVERY8 entry-gate test failed with exit code $LASTEXITCODE"
}

$stackArguments = @(
    '-std=c++14', '-O2', '-Wall', '-Wextra', '-fno-exceptions', '-fno-rtti'
) + $profile + @(
    "-I$repoRoot", "-I$(Join-Path $repoRoot 'kernel\shell')",
    (Join-Path $repoRoot 'kernel\shell\rexx_alloc.cpp'),
    (Join-Path $repoRoot 'tests\rexx_recovery8_private_stack_gate_test.cpp')
) + $gateObjects + @('-o', $stackGateExecutable)
& $cppCompiler.Source @stackArguments
if ($LASTEXITCODE -ne 0) {
    throw "RECOVERY8 private-stack gate compile failed with exit code $LASTEXITCODE"
}

& $stackGateExecutable
if ($LASTEXITCODE -ne 0) {
    throw "RECOVERY8 private-stack gate test failed with exit code $LASTEXITCODE"
}

Write-Output "TEST_EXE=$testExecutable"
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $testExecutable -Algorithm SHA256).Hash.ToLowerInvariant())"
Write-Output "STACK_GATE_TEST_EXE=$stackGateExecutable"
Write-Output "STACK_GATE_TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $stackGateExecutable -Algorithm SHA256).Hash.ToLowerInvariant())"
