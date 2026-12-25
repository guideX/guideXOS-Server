# Rebuilds the bootloader for the kernel.elf and ramdisk.img in an ESP directory.
# Run this after changing either file; until then the old bootloader refuses them.
param(
    [string]$EspDirectory = (Join-Path $PSScriptRoot '..\ESP')
)

$ErrorActionPreference = 'Stop'
$repositoryRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).ProviderPath
Import-Module (Join-Path $PSScriptRoot 'boot-image-seal.psm1') -Force
$esp = (Resolve-Path -LiteralPath $EspDirectory).ProviderPath
$seal = Invoke-BootImageSeal -EspDirectory $esp -RepositoryRoot $repositoryRoot `
    -RecordDirectory (Join-Path $repositoryRoot ('out\boot-image\' + [Guid]::NewGuid().ToString('D')))
Write-Host "Sealed $esp (record sha256=$($seal.RecordSha256))" -ForegroundColor Green
