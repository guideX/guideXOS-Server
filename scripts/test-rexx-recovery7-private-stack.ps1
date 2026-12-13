$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$runRoot = Join-Path $repoRoot ("docs\rexx\evidence\recovery7\private-stack-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $runRoot | Out-Null

$gcc = Get-Command gcc.exe -ErrorAction Stop
$gxx = Get-Command g++.exe -ErrorAction Stop
$assembler = Get-Command nasm.exe -ErrorAction Stop
$cSources = @('rexx_os_io.c', 'rexx_output.c')
$cObjects = @()
foreach ($unit in $cSources) {
    $object = Join-Path $runRoot ($unit + '.obj')
    $cObjects += $object
    $arguments = @(
        '-std=c11', '-O2', '-Wall', '-Wextra', '-fno-builtin',
        '-DGXOS_REXX_ALLOCATOR_TEST',
        '-Dmalloc=guidexos_rexx_malloc',
        '-Dcalloc=guidexos_rexx_calloc',
        '-Dfree=guidexos_rexx_free',
        "-I$repoRoot", "-I$(Join-Path $repoRoot 'kernel\shell')",
        '-c', (Join-Path $repoRoot $unit), '-o', $object
    )
    & $gcc.Source @arguments
    if ($LASTEXITCODE -ne 0) { throw "REXX C unit compile failed ($unit): $LASTEXITCODE" }
}

$stackObject = Join-Path $runRoot 'rexx_private_stack.obj'
$probeObject = Join-Path $runRoot 'rexx_private_stack_probe.obj'
& $assembler.Source '-f' 'win64' `
    (Join-Path $repoRoot 'kernel\arch\amd64\rexx_private_stack.asm') `
    '-o' $stackObject
if ($LASTEXITCODE -ne 0) { throw "Production REXX stack assembly failed: $LASTEXITCODE" }
& $assembler.Source '-f' 'win64' `
    (Join-Path $repoRoot 'tests\rexx_recovery4_private_stack_probe.asm') `
    '-o' $probeObject
if ($LASTEXITCODE -ne 0) { throw "REXX stack probe assembly failed: $LASTEXITCODE" }

$testExecutable = Join-Path $runRoot 'rexx_recovery7_private_stack_test.exe'
$cppArguments = @(
    '-std=c++14', '-O2', '-Wall', '-Wextra', '-fno-exceptions', '-fno-rtti',
    '-mno-red-zone', '-mno-mmx', '-mno-sse', '-mno-sse2',
    '-DGXOS_REXX_ALLOCATOR_TEST',
    "-I$repoRoot",
    "-I$(Join-Path $repoRoot 'kernel\core\include')",
    "-I$(Join-Path $repoRoot 'kernel\shell')",
    (Join-Path $repoRoot 'kernel\shell\rexx_alloc.cpp'),
    (Join-Path $repoRoot 'kernel\shell\rexx_invocation_gate.cpp'),
    (Join-Path $repoRoot 'kernel\shell\rexx_private_stack.cpp'),
    (Join-Path $repoRoot 'tests\rexx_recovery4_private_stack_test.cpp')
) + $cObjects + @($stackObject, $probeObject, '-o', $testExecutable)
& $gxx.Source @cppArguments
if ($LASTEXITCODE -ne 0) { throw "REXX private-stack test compile failed: $LASTEXITCODE" }
& $testExecutable
if ($LASTEXITCODE -ne 0) { throw "REXX private-stack test failed: $LASTEXITCODE" }

Write-Output 'RECOVERY7_PRIVATE_STACK=PASS'
Write-Output 'PASS: private-stack ABI, exact RSP restoration, repeat calls, and cleanup'
Write-Output 'PASS: invocation admission, non-reentrant rejection, callback ownership, and failure unwind'
Write-Output "TEST_EXE=$testExecutable"
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $testExecutable -Algorithm SHA256).Hash.ToLowerInvariant())"
