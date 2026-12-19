[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$output = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $output -Force | Out-Null
$gcc = (Get-Command gcc.exe -ErrorAction Stop).Source
$gxx = (Get-Command g++.exe -ErrorAction Stop).Source
$nasm = (Get-Command nasm.exe -ErrorAction Stop).Source

function Invoke-Tool([string]$Tool, [string[]]$Arguments) {
    Write-Output "$Tool $($Arguments -join ' ')"
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Tool exited $LASTEXITCODE" }
}

$profile = @(
    '-O2', '-Wall', '-Wextra', '-I.', '-ffreestanding', '-fno-builtin',
    '-mno-red-zone', '-mno-stack-arg-probe', '-fstack-clash-protection',
    '-fstack-usage', '-fcallgraph-info=su',
    '-DGXOS_BARE_METAL', '-DGXOS_REXX_INTEGRATION',
    '-DGXOS_REXX_RECOVERY7_GUARDED_STACK', '-DGXOS_REXX_ALLOCATOR_TEST',
    '-DGXOS_REXX_OWNERSHIP_TEST'
)
$allocators = @(
    '-Dmalloc=guidexos_rexx_malloc', '-Dcalloc=guidexos_rexx_calloc',
    '-Drealloc=guidexos_rexx_realloc', '-Dfree=guidexos_rexx_free'
)

Push-Location $repo
try {
    $objects = foreach ($source in @('rexx_lexer.c', 'rexx_parser.c',
            'rexx_compiler.c', 'rexx_os_io.c')) {
        $object = Join-Path $output ([IO.Path]::GetFileNameWithoutExtension($source) + '.o')
        Invoke-Tool $gcc (@('-std=c11') + $profile + $allocators + @('-c', $source, '-o', $object)) |
            Out-Host
        $object
    }
    foreach ($source in @('kernel/shell/rexx_alloc.cpp', 'kernel/shell/rexx_invocation_gate.cpp',
            'kernel/shell/rexx_private_stack.cpp')) {
        $object = Join-Path $output ([IO.Path]::GetFileNameWithoutExtension($source) + '.o')
        Invoke-Tool $gxx (@('-std=c++14', '-fno-exceptions', '-fno-rtti') + $profile +
            @('-c', $source, '-o', $object))
        $objects += $object
    }
    $switchObject = Join-Path $output 'rexx_private_stack_asm.o'
    Invoke-Tool $nasm @('-f', 'win64', 'kernel/arch/amd64/rexx_private_stack.asm',
        '-o', $switchObject)
    $executable = Join-Path $output 'rexx_recovery8r2_ownership_test.exe'
    Invoke-Tool $gxx (@('-std=c++14', '-O2', '-Wall', '-Wextra',
        '-DGXOS_BARE_METAL', '-DGXOS_REXX_INTEGRATION',
        '-DGXOS_REXX_RECOVERY7_GUARDED_STACK', '-DGXOS_REXX_ALLOCATOR_TEST',
        '-DGXOS_REXX_OWNERSHIP_TEST', 'tests/rexx_recovery8r2_ownership_test.cpp') +
        $objects + @($switchObject, '-o', $executable))
    Invoke-Tool $executable @()
    Write-Output "OWNERSHIP_EXE_SHA256=$((Get-FileHash -LiteralPath $executable).Hash.ToLowerInvariant())"
} finally {
    Pop-Location
}
