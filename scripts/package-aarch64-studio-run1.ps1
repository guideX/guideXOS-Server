[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Return42Elf,
    [Parameter(Mandatory)][string]$Return43Elf,
    [ValidatePattern('^[a-zA-Z0-9-]+$')][string]$CandidateName = 'candidate'
)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$build = [IO.Path]::GetFullPath($BuildDirectory)
$outRoot = [IO.Path]::GetFullPath((Join-Path $root 'out')).TrimEnd('\') + '\'
if (!$build.StartsWith($outRoot, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Build directory must be under the server out directory.'
}
$candidate = Join-Path $build $CandidateName
if (Test-Path -LiteralPath $candidate) { throw 'Candidate directory already exists.' }
$record = Get-Content -Raw -LiteralPath (Join-Path $build 'host-build-manifest.json') | ConvertFrom-Json
if ($record.scope -ne 'Studio RUN1 qualification build' -or
    $record.serverRevision -notmatch '^[0-9a-f]{40}$' -or
    $record.studioRevision -notmatch '^[0-9a-f]{40}$' -or
    $record.sdkRevision -notmatch '^[0-9a-f]{40}$') { throw 'Invalid qualification build identity.' }

function Get-Digest([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}
foreach ($property in $record.sha256.PSObject.Properties) {
    if ((Get-Digest (Join-Path (Join-Path $build 'kernel') $property.Name)) -ne $property.Value) {
        throw "Build artifact changed: $($property.Name)"
    }
}
foreach ($path in @($Return42Elf, $Return43Elf)) {
    $bytes = [IO.File]::ReadAllBytes([IO.Path]::GetFullPath($path))
    if ($bytes.Length -lt 64 -or $bytes[0] -ne 0x7f -or $bytes[1] -ne 0x45 -or
        $bytes[2] -ne 0x4c -or $bytes[3] -ne 0x46 -or $bytes[4] -ne 2 -or
        $bytes[5] -ne 1 -or $bytes[18] -ne 183 -or $bytes[19] -ne 0) {
        throw "Expected an ELF64 little-endian AArch64 fixture: $path"
    }
}
if ((Get-Digest $Return42Elf) -eq (Get-Digest $Return43Elf)) { throw 'Child fixtures must differ.' }

$files = [ordered]@{
    'kernel.elf' = (Join-Path $build 'kernel/kernel.elf')
    'esp/kernel.elf' = (Join-Path $build 'kernel/kernel.elf')
    'BOOTAA64.EFI' = (Join-Path $build 'kernel/BOOTAA64.EFI')
    'esp/EFI/BOOT/BOOTAA64.EFI' = (Join-Path $build 'kernel/BOOTAA64.EFI')
    'esp/ramdisk.img' = (Join-Path $build 'kernel/esp/ramdisk-studio-v06.img')
    'ramdisk-root/Apps/DeveloperStudio/app.json' = (Join-Path $build 'kernel/ramdisk-root/Apps/DeveloperStudio/app.json')
    'ramdisk-root/Apps/DeveloperStudio/bin/arm64/developerstudio.elf' = (Join-Path $build 'kernel/ramdisk-root/Apps/DeveloperStudio/bin/arm64/developerstudio.elf')
    'compiler-fixtures/return42.elf' = $Return42Elf
    'compiler-fixtures/return43.elf' = $Return43Elf
}
foreach ($path in $files.Values) {
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing build artifact: $path" }
}
New-Item -ItemType Directory -Path $candidate | Out-Null
$hashes = [ordered]@{}
foreach ($entry in $files.GetEnumerator()) {
    $destination = Join-Path $candidate $entry.Key
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $destination) | Out-Null
    Copy-Item -LiteralPath $entry.Value -Destination $destination
    $hashes[$entry.Key] = Get-Digest $destination
    if ($hashes[$entry.Key] -ne (Get-Digest $entry.Value)) { throw "Copy mismatch: $($entry.Key)" }
}
$manifest = [ordered]@{
    schemaVersion = 1
    profile = 'studio-run1-qualification-only'
    serverRevision = $record.serverRevision
    studioRevision = $record.studioRevision
    sdkRevision = $record.sdkRevision
    configuration = 'Phase12Proof + StudioRun1Qualification'
    publicRun = 'disabled in production'
    nativeQualification = 'not performed'
    compilerFixtureNote = 'Hosted resident compiler output; no native execution claim'
    sha256 = $hashes
}
$manifestPath = Join-Path $candidate 'candidate-manifest.json'
[IO.File]::WriteAllText($manifestPath, ($manifest | ConvertTo-Json -Depth 8), [Text.UTF8Encoding]::new($false))
Write-Host "Candidate manifest SHA-256: $(Get-Digest $manifestPath)"
