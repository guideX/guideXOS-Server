# RECOVERY3-R3B2: builds the minimal NativeAOT fixture whose managed arena is
# supplied by a native task owner. Same runtime pack, allocator profile and
# pinned MSVC toolset as the production composite; different managed source and
# the task-arena binding. Never writes over an existing build.
param([Parameter(Mandatory = $true)][string]$BuildRoot)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if ($PSVersionTable.PSEdition -ne 'Core') { throw 'The R3B2 fixture build requires PowerShell Core.' }
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$artifactRoot = Join-Path $repo 'out\dotnet'
$phaseRoot = [IO.Path]::GetFullPath((Join-Path $artifactRoot 'c188-external-app-identity'))
$root = [IO.Path]::GetFullPath($BuildRoot)
if ((Split-Path -Parent $root) -ne $phaseRoot) { throw "BuildRoot must be a directory directly below $phaseRoot." }
if (Test-Path -LiteralPath $root) { throw "Refusing to overwrite an existing build: $root" }
$propsPath = Join-Path $root 'msbuild\Directory.Build.props'
$hostOutput = Join-Path $root 'host-output'
$null = New-Item -ItemType Directory -Path (Split-Path -Parent $propsPath), $hostOutput
Set-Content -LiteralPath $propsPath -Encoding utf8 -Value @"
<Project>
  <PropertyGroup>
    <ResolveNuGetPackages>false</ResolveNuGetPackages>
    <C188ArtifactIsolation>true</C188ArtifactIsolation>
    <C188BuildScope>production</C188BuildScope>
    <C188HostOutputRoot>$hostOutput</C188HostOutputRoot>
  </PropertyGroup>
</Project>
"@
$lock = Join-Path $repo 'tools\dotnet\msvc-toolset.lock.json'
$arguments = @{
    RepoRoot = $repo
    ArtifactRoot = $artifactRoot
    OutputRoot = Join-Path $root 'nativeaot'
    DirectoryBuildPropsPath = $propsPath
    RuntimePackRoot = Join-Path $repo 'tools\dotnet\runtime-pack'
    RuntimePackOutputRoot = Join-Path $root 'runtime-pack'
    AllocationMode = 'Allocating'
    ManagedProjectMode = 'Production'
    ProductionApplication = $true
    PersistentCompositeLifecycle = $true
    ProjectArtifactIsolation = $true
    UseGuideXosRuntimePack = $true
    HeapTelemetry = $true
    TaskArenaFixture = $true
    MsvcToolsetLockPath = $lock
}
$log = Join-Path $root 'fixture-build.log'
try {
    $output = (& (Join-Path $PSScriptRoot 'build-managed-hostlog-proof.ps1') @arguments *>&1 | Out-String)
} catch {
    Set-Content -LiteralPath $log -Value ($_ | Out-String) -Encoding utf8
    throw
}
Set-Content -LiteralPath $log -Value $output -Encoding utf8
if ($output -notmatch 'Managed host-log proof built successfully\.') { throw "Fixture build failed. See $log" }

$artifacts = Join-Path $root 'nativeaot\artifacts'
$elf = Join-Path $artifacts 'HostLogProof.elf'
$map = Join-Path $artifacts 'HostLogProof.map'
$pack = Get-Content -LiteralPath (Join-Path $root 'runtime-pack\runtime-pack.manifest.json') -Raw | ConvertFrom-Json
$toolset = Get-Content -LiteralPath (Join-Path $artifacts 'msvc-toolset.json') -Raw | ConvertFrom-Json
$mapText = [IO.File]::ReadAllText($map)
$problems = @()
if (-not [bool]$pack.taskArenaBinding -or [bool]$pack.imageBackedArenaPresent) { $problems += 'runtime pack still image-backed' }
if ([long]$pack.managedHeapBytes -ne 65536) { $problems += 'arena is not 64 KiB' }
$pinned = [string](Get-Content -LiteralPath $lock -Raw | ConvertFrom-Json).vcToolsVersion
if (-not $pinned -or [string]$toolset.vcToolsVersion -ne $pinned) { $problems += "MSVC $($toolset.vcToolsVersion)" }
foreach ($symbol in @('guidexos_nativeaot_bind_task_arena', 'GuideXosNativeAotApplicationEntry', 'RhpNewArray',
        'HostLogProof_HostLogProof_ManagedTaskArenaFixture__ManagedMain')) {
    if (-not $mapText.Contains($symbol)) { $problems += "map lacks $symbol" }
}
if ($mapText.Contains('GuideXosApplicationRegistry')) { $problems += 'fixture contains the application registry' }
if ($problems.Count) { throw "R3B2 fixture rejected: $($problems -join '; ')" }
$sha = (Get-FileHash -LiteralPath $elf -Algorithm SHA256).Hash
[ordered]@{
    result = 'PASS'
    profile = 'R3B2 task-owned arena fixture'
    sourceHead = (& git -C $repo rev-parse HEAD).Trim()
    sourceDirty = [bool](& git -C $repo status --porcelain)
    elf = $elf
    elfBytes = (Get-Item -LiteralPath $elf).Length
    elfSha256 = $sha
    mapSha256 = (Get-FileHash -LiteralPath $map -Algorithm SHA256).Hash
    runtimePackObjectSha256 = (Get-FileHash -LiteralPath ([string]$pack.object) -Algorithm SHA256).Hash
    allocationStrategy = [string]$pack.allocationStrategy
    managedHeapBytes = [long]$pack.managedHeapBytes
    msvcToolset = [string]$toolset.vcToolsVersion
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $root 'r3b2-fixture.json') -Encoding utf8
Write-Output "R3B2_TASK_ARENA_FIXTURE=PASS ELF_SHA256=$sha"
