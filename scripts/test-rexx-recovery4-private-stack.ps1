$ErrorActionPreference = 'Stop'
$RepositoryRoot = Split-Path -Parent $PSScriptRoot
$RunRoot = Join-Path $RepositoryRoot ("build\rexx\recovery4-private-stack-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $RunRoot | Out-Null

$Gxx = Get-Command g++.exe -ErrorAction Stop
$Assembler = Get-Command nasm.exe -ErrorAction Stop
$AssemblyObject = Join-Path $RunRoot 'rexx_private_stack.obj'
$ProbeObject = Join-Path $RunRoot 'rexx_private_stack_probe.obj'
$Executable = Join-Path $RunRoot 'rexx_recovery4_private_stack_test.exe'

& $Assembler.Source -f win64 (Join-Path $RepositoryRoot 'kernel\arch\amd64\rexx_private_stack.asm') -o $AssemblyObject
if ($LASTEXITCODE -ne 0) { throw "Production REXX stack assembly failed: $LASTEXITCODE" }
& $Assembler.Source -f win64 (Join-Path $RepositoryRoot 'tests\rexx_recovery4_private_stack_probe.asm') -o $ProbeObject
if ($LASTEXITCODE -ne 0) { throw "REXX stack probe assembly failed: $LASTEXITCODE" }

$Arguments = @(
    '-std=c++14', '-O2', '-Wall', '-Wextra', '-fno-exceptions', '-fno-rtti',
    '-mno-red-zone', '-mno-mmx', '-mno-sse', '-mno-sse2',
    '-DGXOS_REXX_ALLOCATOR_TEST',
    "-I$RepositoryRoot",
    "-I$(Join-Path $RepositoryRoot 'kernel\core\include')",
    "-I$(Join-Path $RepositoryRoot 'kernel\shell')",
    (Join-Path $RepositoryRoot 'kernel\shell\rexx_alloc.cpp'),
    (Join-Path $RepositoryRoot 'kernel\shell\rexx_private_stack.cpp'),
    (Join-Path $RepositoryRoot 'tests\rexx_recovery4_private_stack_test.cpp'),
    $AssemblyObject, $ProbeObject,
    '-o', $Executable
)
& $Gxx.Source @Arguments
if ($LASTEXITCODE -ne 0) { throw "REXX private-stack test compile failed: $LASTEXITCODE" }
& $Executable
if ($LASTEXITCODE -ne 0) { throw "REXX private-stack test failed: $LASTEXITCODE" }

Write-Output 'RECOVERY4_PRIVATE_STACK=PASS'
Write-Output 'PASS: production switch, 16-byte entry alignment, 32-byte shadow space, 8 nonvolatile GPRs, exact RSP restore'
Write-Output 'PASS: protected hosted stack, repeat calls, nested independent stacks, callback error unwind, allocation failure, ownership cleanup'
Write-Output 'LIMIT: high-water scan is a measurement; heap-backed canary is not an overflow guard page'
Write-Output "TEST_EXE=$Executable"
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash.ToLowerInvariant())"
