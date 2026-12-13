param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$compiler = Get-Command g++.exe -ErrorAction SilentlyContinue
if (-not $compiler) { $compiler = Get-Command g++ -ErrorAction Stop }
$cCompiler = Get-Command gcc.exe -ErrorAction SilentlyContinue
if (-not $cCompiler) { $cCompiler = Get-Command gcc -ErrorAction Stop }
$assembler = Get-Command nasm.exe -ErrorAction Stop
$objdump = Get-Command objdump.exe -ErrorAction Stop
$nm = Get-Command nm.exe -ErrorAction Stop
$versionPath = Join-Path $outputPath 'compiler-version.txt'
$probeObjectPath = Join-Path $outputPath 'recovery7_stack_probe.o'
$probeDisassemblyPath = Join-Path $outputPath 'stack-probe-disassembly.txt'
$probeUndefinedPath = Join-Path $outputPath 'stack-probe-undefined-symbols.txt'
$stackObjectPath = Join-Path $outputPath 'rexx_private_stack.obj'
$alignmentObjectPath = Join-Path $outputPath 'recovery7_stack_probe_entry.obj'
$testExecutable = Join-Path $outputPath 'rexx_recovery7_stack_probe_test.exe'

& $compiler.Source --version | Set-Content -LiteralPath $versionPath
if ($LASTEXITCODE -ne 0) { throw "Compiler version query failed: $LASTEXITCODE" }

$probeSource = Join-Path $repoRoot 'docs\rexx\evidence\recovery7\recovery7_stack_probe.c'
$probeFlags = @(
    '-std=c11', '-O2', '-ffreestanding', '-fno-builtin',
    '-fno-stack-protector', '-fno-stack-check', '-fstack-clash-protection',
    '-mno-stack-arg-probe', '-mno-red-zone'
)
& $cCompiler.Source @probeFlags '-S' $probeSource '-o' (Join-Path $outputPath 'recovery7_stack_probe.s')
if ($LASTEXITCODE -ne 0) { throw "Stack-probe assembly generation failed: $LASTEXITCODE" }
& $cCompiler.Source @probeFlags '-c' $probeSource '-o' $probeObjectPath
if ($LASTEXITCODE -ne 0) { throw "Freestanding stack-probe object compilation failed: $LASTEXITCODE" }
& $objdump.Source '-d' '-Mintel' $probeObjectPath | Set-Content -LiteralPath $probeDisassemblyPath
if ($LASTEXITCODE -ne 0) { throw "Stack-probe disassembly failed: $LASTEXITCODE" }
$undefinedOutput = @(& $nm.Source '-u' $probeObjectPath)
if ($LASTEXITCODE -ne 0) { throw "Undefined-symbol inspection failed: $LASTEXITCODE" }
[System.IO.File]::WriteAllLines($probeUndefinedPath, [string[]]$undefinedOutput)

& $assembler.Source '-f' 'win64' `
    (Join-Path $repoRoot 'kernel\arch\amd64\rexx_private_stack.asm') `
    '-o' $stackObjectPath
if ($LASTEXITCODE -ne 0) { throw "REXX stack-switch assembly failed: $LASTEXITCODE" }
& $assembler.Source '-f' 'win64' `
    (Join-Path $repoRoot 'tests\rexx_recovery7_stack_probe_entry.asm') `
    '-o' $alignmentObjectPath
if ($LASTEXITCODE -ne 0) { throw "Stack-entry alignment probe assembly failed: $LASTEXITCODE" }

$testSource = Join-Path $repoRoot 'tests\rexx_recovery7_stack_probe_test.cpp'
$testFlags = @(
    '-std=c++14', '-O2', '-Wall', '-Wextra', '-fno-exceptions', '-fno-rtti',
    '-fno-stack-protector', '-fno-stack-check',
    '-fstack-clash-protection', '-mno-stack-arg-probe', '-mno-red-zone',
    $testSource, $stackObjectPath, $alignmentObjectPath, '-o', $testExecutable
)
& $compiler.Source @testFlags
if ($LASTEXITCODE -ne 0) { throw "Hosted stack-probe harness compile failed: $LASTEXITCODE" }
& $testExecutable
if ($LASTEXITCODE -ne 0) { throw "Hosted stack-probe harness failed: $LASTEXITCODE" }

$undefinedSymbols = @(Get-Content -LiteralPath $probeUndefinedPath |
    Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
if ($undefinedSymbols.Count -ne 0) {
    throw "Freestanding probe object has undefined symbols: $($undefinedSymbols -join ', ')"
}

Write-Output 'RECOVERY7_STACK_PROBES=PASS'
Write-Output 'PASS: fixed 12 KiB frame probes each intervening page'
Write-Output 'PASS: dynamic alloca probes each page and the residual range'
Write-Output 'PASS: Win64 private-stack call alignment, five-argument shadow space, and return values'
Write-Output 'PASS: inaccessible lower page terminates the hosted child with STATUS_ACCESS_VIOLATION'
Write-Output 'PASS: freestanding probe object has no undefined runtime symbols'
Write-Output "TEST_EXE=$testExecutable"
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $testExecutable -Algorithm SHA256).Hash.ToLowerInvariant())"
