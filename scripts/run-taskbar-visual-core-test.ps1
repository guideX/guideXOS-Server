param(
    [string]$OutputPath = "out\validation\taskbar_visual_core_test.exe",
    [string]$RenderDirectory = ""
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
$Output = Join-Path $Root $OutputPath
$OutputDirectory = Split-Path -Parent $Output
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null

$Compiler = Get-Command g++ -ErrorAction SilentlyContinue
if (-not $Compiler) { throw "g++ was not found on PATH." }

# -std=c++14 matches the freestanding kernel build that also compiles the core.
& $Compiler.Source -std=c++14 -O2 -Wall -Wextra -Werror -iquote . `
    tests\taskbar_visual_core_test.cpp `
    -o $Output
if ($LASTEXITCODE -ne 0) { throw "Taskbar visual core test build failed with exit code $LASTEXITCODE." }

if ($RenderDirectory) {
    New-Item -ItemType Directory -Path $RenderDirectory -Force | Out-Null
    & $Output $RenderDirectory
} else {
    & $Output
}
if ($LASTEXITCODE -ne 0) { throw "Taskbar visual core test failed with exit code $LASTEXITCODE." }

Write-Host "Taskbar visual core build and test PASS. Output: $Output"
