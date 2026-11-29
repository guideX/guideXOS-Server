param(
    [ValidateSet('none', 'address', 'undefined', 'address,undefined')]
    [string]$Sanitizers = 'none'
)

$ErrorActionPreference = 'Stop'
$RepositoryRoot = Split-Path -Parent $PSScriptRoot
$RunRoot = Join-Path $RepositoryRoot ("build\rexx\recovery3-allocator-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $RunRoot | Out-Null

$Gxx = Get-Command g++.exe -ErrorAction Stop
$SanitizerFlags = @()
if ($Sanitizers -ne 'none') {
    $SanitizerFlags = @("-fsanitize=$Sanitizers", '-fno-omit-frame-pointer')
}
$Executable = Join-Path $RunRoot 'rexx_recovery3_allocator_test.exe'
$Arguments = @(
    '-std=c++14', '-O1', '-g', '-Wall', '-Wextra', '-fno-exceptions', '-fno-rtti',
    "-I$(Join-Path $RepositoryRoot 'kernel\core\include')",
    "-I$(Join-Path $RepositoryRoot 'kernel\shell')",
    (Join-Path $RepositoryRoot 'kernel\shell\rexx_alloc.cpp'),
    (Join-Path $RepositoryRoot 'tests\rexx_recovery3_allocator_test.cpp')
) + $SanitizerFlags + @('-o', $Executable)
& $Gxx.Source @Arguments
if ($LASTEXITCODE -ne 0) { throw "REXX allocator test compile failed: $LASTEXITCODE" }
& $Executable
if ($LASTEXITCODE -ne 0) { throw "REXX allocator test failed: $LASTEXITCODE" }

Write-Output 'REXX kernel-heap adapter allocator test: PASS'
Write-Output 'PASS: zeroing, overflow, realloc preservation/failure, free accounting, and kernel allocation failure'
Write-Output "SANITIZERS=$Sanitizers"
Write-Output "TEST_EXE=$Executable"
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash.ToLowerInvariant())"
