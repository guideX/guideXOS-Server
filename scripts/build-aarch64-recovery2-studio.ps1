[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$StudioRoot,
    [Parameter(Mandatory)][string]$StudioRevision,
    [Parameter(Mandatory)][string]$V05ServerRoot,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$LlvmRoot = 'C:/Program Files/LLVM/bin',
    [switch]$SkipRepeatedStudioHostedTests,
    [switch]$StudioRun1Qualification
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$out = [IO.Path]::GetFullPath($OutputDirectory)
$studio = [IO.Path]::GetFullPath($StudioRoot)
$sdkRoot = [IO.Path]::GetFullPath($V05ServerRoot)
$sdk = Join-Path $sdkRoot 'sdk/include'
if (!$out.StartsWith(($root.TrimEnd('\') + '\out\'), [StringComparison]::OrdinalIgnoreCase) -or
    (Test-Path -LiteralPath $out)) { throw 'Use a new directory under the server out/ tree.' }
function Invoke-Checked([string]$Executable, [string[]]$Arguments) {
    & $Executable @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Command failed: $Executable" }
}
function Get-Revision([string]$Directory) {
    $value = (& git -C $Directory rev-parse HEAD | Out-String).Trim()
    if ($LASTEXITCODE -ne 0) { throw "Cannot read Git revision: $Directory" }
    return $value
}
if ((Get-Revision $studio) -ne $StudioRevision) { throw 'Studio revision mismatch.' }
foreach ($directory in @($studio, $sdkRoot)) {
    $status = (& git -C $directory status --porcelain --untracked-files=normal | Out-String).Trim()
    if ($LASTEXITCODE -ne 0 -or $status) { throw "Dependency worktree is not clean: $directory" }
}
$lock = Get-Content -Raw (Join-Path $PSScriptRoot 'phase12-sdk-alignment.json') | ConvertFrom-Json
foreach ($header in $lock.intendedV05Sdk.headers) {
    $blob = (& git -C $sdkRoot hash-object --path=$($header.path) -- $($header.path) | Out-String).Trim()
    if ($LASTEXITCODE -ne 0 -or $blob -ne $header.blob) { throw "SDK header mismatch: $($header.path)" }
}
$studioContract = Join-Path $studio 'src/studio_extensions_v1.h'
$serverContract = Join-Path $root 'sdk/include/guidexos/studio_extensions_v1.h'
# Git blob comparison normalizes checkout line endings.
$studioBlob = (& git -C $studio hash-object --path=src/studio_extensions_v1.h -- src/studio_extensions_v1.h | Out-String).Trim()
$serverBlob = (& git -C $root hash-object --path=sdk/include/guidexos/studio_extensions_v1.h -- sdk/include/guidexos/studio_extensions_v1.h | Out-String).Trim()
if (!$studioBlob -or $studioBlob -ne $serverBlob) { throw 'Studio and server extension contracts differ.' }
New-Item -ItemType Directory -Path $out | Out-Null
$archive = Join-Path $out 'studio-source.zip'
Invoke-Checked git @('-C', $studio, 'archive', '--format=zip', "--output=$archive", $StudioRevision)
$source = Join-Path $out 'studio-source'
Expand-Archive -LiteralPath $archive -DestinationPath $source
$clang = Join-Path $LlvmRoot 'clang++.exe'
$ld = Join-Path $LlvmRoot 'ld.lld.exe'
foreach ($phase in @('phase3b','phase8','phase9','phase10')) {
    $fixture = Join-Path $source "tests/fixtures/debugger-$phase"
    $objects = Join-Path $out "fixture-$phase"
    $bin = Join-Path $fixture 'build/bin/amd64'
    New-Item -ItemType Directory -Path $objects,$bin -Force | Out-Null
    $flags = @('--target=x86_64-unknown-elf','-std=c++11','-O0','-g','-ffreestanding',
        '-fno-exceptions','-fno-rtti','-fno-stack-protector','-fno-omit-frame-pointer',
        '-fno-unwind-tables','-fno-asynchronous-unwind-tables',"-fdebug-compilation-dir=$fixture",
        "-fdebug-prefix-map=$fixture=.","-I$sdk")
    foreach ($unit in @('main','freestanding_memory')) {
        Invoke-Checked $clang ($flags + @('-c',(Join-Path $fixture "src/$unit.cpp"),'-o',(Join-Path $objects "$unit.o")))
    }
    Invoke-Checked $ld @('-m','elf_x86_64','-static','-e','gx_main','--image-base=0x20000000',
        (Join-Path $objects 'main.o'),(Join-Path $objects 'freestanding_memory.o'),
        '-o',(Join-Path $bin "debugger-$phase.elf"))
}
$kernelOut = Join-Path $out 'kernel'
& (Join-Path $PSScriptRoot 'build-aarch64-phase10.ps1') -LlvmRoot $LlvmRoot -OutputDirectory $kernelOut -Phase12Proof -StudioV05SdkInclude $sdk -StudioRun1Qualification:$StudioRun1Qualification
if ($LASTEXITCODE -ne 0) { throw 'Kernel and EFI build failed.' }
$studioOut = Join-Path $out 'studio-build'
Push-Location -LiteralPath $source
try {
    & (Join-Path $source 'build.ps1') -ServerRoot $studioOut -SdkInclude $sdk -ToolchainRoot $LlvmRoot -TargetArchitecture arm64 -StudioV06 -SkipHostedTests:$SkipRepeatedStudioHostedTests
} finally { Pop-Location }
if ($LASTEXITCODE -ne 0) { throw 'Studio v0.6 build failed.' }
$stage = Join-Path $kernelOut 'ramdisk-root/Apps/DeveloperStudio'
New-Item -ItemType Directory -Path (Join-Path $stage 'bin/arm64') -Force | Out-Null
$built = Join-Path $studioOut 'Apps/DeveloperStudio'
Copy-Item -LiteralPath (Join-Path $built 'bin/arm64/developerstudio.elf') -Destination (Join-Path $stage 'bin/arm64/developerstudio.elf')
$manifest = Get-Content -Raw (Join-Path $built 'app.json') | ConvertFrom-Json
$manifest.entries = @($manifest.entries | Where-Object architecture -eq 'arm64')
$manifest.supportedArchitectures = @('arm64')
[IO.File]::WriteAllText((Join-Path $stage 'app.json'), ($manifest | ConvertTo-Json -Depth 32), [Text.UTF8Encoding]::new($false))
$image = Join-Path $kernelOut 'esp/ramdisk-studio-v06.img'
& (Join-Path $PSScriptRoot 'stage-aarch64-phase5-ramdisk.ps1') -InputRoot (Join-Path $kernelOut 'ramdisk-root') -OutputImage $image
if ($LASTEXITCODE -ne 0) { throw 'Studio ramdisk staging failed.' }
$hashes = [ordered]@{}
foreach ($path in @('kernel.elf','BOOTAA64.EFI','esp/ramdisk-studio-v06.img')) {
    $hashes[$path] = (Get-FileHash -LiteralPath (Join-Path $kernelOut $path) -Algorithm SHA256).Hash.ToLowerInvariant()
}
$record = [ordered]@{ scope=if ($StudioRun1Qualification) { 'Studio RUN1 qualification build' } else { 'host-only reconstruction' }; studioRevision=$StudioRevision;
    serverRevision=(Get-Revision $root); sdkRevision=(Get-Revision $sdkRoot);
    nativeQualification='not performed'; publicRun='disabled'; sha256=$hashes }
[IO.File]::WriteAllText((Join-Path $out 'host-build-manifest.json'), ($record | ConvertTo-Json -Depth 8), [Text.UTF8Encoding]::new($false))
Write-Host "Host-only Studio v0.6 build complete: $out"
