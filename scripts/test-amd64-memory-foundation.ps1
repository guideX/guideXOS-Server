param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    [string]$ProtectedElf
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$compiler = Get-Command g++.exe -ErrorAction SilentlyContinue
if (-not $compiler) { $compiler = Get-Command g++ -ErrorAction Stop }
$testExecutable = Join-Path $outputPath 'amd64_memory_foundation_test.exe'

$arguments = @(
    '-std=c++14', '-O2', '-Wall', '-Wextra',
    '-fno-exceptions', '-fno-rtti',
    '-DGXOS_PROTECTED_ELF_HOST_TEST', '-DGXOS_ENABLE_CPL3_DIAGNOSTIC', '-DGXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC',
    '-idirafter', (Join-Path $repoRoot 'kernel\core\include'),
    '-I', (Join-Path $repoRoot 'kernel\arch\amd64\include'),
    (Join-Path $repoRoot 'tests\amd64_memory_foundation_test.cpp'),
    (Join-Path $repoRoot 'kernel\core\physical_frame_owner.cpp'),
    (Join-Path $repoRoot 'kernel\core\task_address_space.cpp'),
    (Join-Path $repoRoot 'kernel\core\protected_elf_loader.cpp'),
    (Join-Path $repoRoot 'kernel\core\protected_task.cpp'),
    # Keep the hosted executable outside the modeled guest's private PML4 slot.
    '-Wl,--disable-dynamicbase,--image-base,0x140000000',
    '-o', $testExecutable
)
& $compiler.Source @arguments
if ($LASTEXITCODE -ne 0) { throw "AMD64 memory-foundation compile failed with exit code $LASTEXITCODE" }

if ($ProtectedElf) { & $testExecutable $ProtectedElf } else { & $testExecutable }
if ($LASTEXITCODE -ne 0) { throw "AMD64 memory-foundation regression failed with exit code $LASTEXITCODE" }

Write-Output "TEST_EXE=$testExecutable"
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $testExecutable -Algorithm SHA256).Hash.ToLowerInvariant())"
