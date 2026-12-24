# RECOVERY3-R3B2: isolated TASK_ADDRESS_SPACE_PORT=1 kernel. With -Fixture it
# also launches /system/wall/C102.ELF once at boot on a task-owned arena.
# The managed feature list is read from the production kernel script, so this
# profile is production plus exactly the switches named here.
param([Parameter(Mandatory = $true)][string]$BuildRoot, [switch]$Fixture)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if ($PSVersionTable.PSEdition -ne 'Core') { throw 'The R3B2 kernel build requires PowerShell Core.' }
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$phaseRoot = [IO.Path]::GetFullPath((Join-Path $repo 'out\dotnet\c188-external-app-identity'))
$root = [IO.Path]::GetFullPath($BuildRoot)
if ((Split-Path -Parent $root) -ne $phaseRoot) { throw "BuildRoot must be a directory directly below $phaseRoot." }
if (Test-Path -LiteralPath $root) { throw "Refusing to overwrite an existing build: $root" }
$source = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'build-c188-production-kernel.ps1') -Raw
if ($source -notmatch '(?s)\$nativeFeatures = @\((.*?)\r?\n\)') { throw 'Production feature list not found.' }
$features = @([regex]::Matches($Matches[1], "'(GXOS_[A-Z0-9_]+)'") | ForEach-Object { $_.Groups[1].Value })
if ($features.Count -ne 49) { throw "Expected 49 production features, found $($features.Count)." }
$added = @(if ($Fixture) { 'GXOS_C102_PRODUCTION_LAUNCH'; 'GXOS_NATIVEAOT_TASK_ARENA_FIXTURE' })
$make = (Get-Command 'mingw32-make' -ErrorAction Stop).Source
$kernelSource = Join-Path $repo 'kernel'
$buildFromKernel = [IO.Path]::GetRelativePath($kernelSource, $root).Replace('\', '/')
$null = New-Item -ItemType Directory -Path $root
# The Makefile's recipes are cmd.exe syntax; hide sh.exe from make only.
$savedPath = $env:PATH
$env:PATH = @(($env:PATH -split ';') | Where-Object { $_ -and -not (Test-Path -LiteralPath (Join-Path $_ 'sh.exe')) }) -join ';'
$log = Join-Path $root 'kernel-build.log'
try {
    & $make -C $kernelSource 'ARCH=amd64' 'TASK_ADDRESS_SPACE_PORT=1' "BUILD_DIR=$buildFromKernel" `
        "EXTRA_CFLAGS=$(($features + $added | ForEach-Object { "-D$_" }) -join ' ')" '-B' '-j6' '--output-sync=target' *> $log
    $exit = $LASTEXITCODE
} finally { $env:PATH = $savedPath }
if ($exit -ne 0) { throw "Kernel build failed ($exit). See $log" }
$kernel = Join-Path $root 'bin\kernel.elf'
$text = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($kernel))
if (-not $text.Contains('[TASK-MEMORY-R3B1] lifecycle=')) { throw 'Port kernel lacks the R3B1 fixture.' }
if ($text.Contains('[TASK-ARENA-R3B2] census') -ne [bool]$Fixture) { throw 'R3B2 fixture hook does not match the requested profile.' }
$sha = (Get-FileHash -LiteralPath $kernel -Algorithm SHA256).Hash
[ordered]@{
    result = 'PASS'
    profile = if ($Fixture) { 'task port + R3B2 managed arena fixture' } else { 'task port' }
    sourceHead = (& git -C $repo rev-parse HEAD).Trim()
    sourceDirty = [bool](& git -C $repo status --porcelain)
    addedDefines = $added
    kernelElf = $kernel
    kernelSha256 = $sha
    warnings = @(Select-String -LiteralPath $log -Pattern 'warning:').Count
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $root 'r3b2-kernel.json') -Encoding utf8
Write-Output "R3B2_KERNEL=PASS SHA256=$sha"
