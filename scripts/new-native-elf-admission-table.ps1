<#
.SYNOPSIS
    Inspect local Native ELF packages and generate the Development admission
    table for the next kernel build.

.DESCRIPTION
    build.ps1 does this itself. Use this script before running make in kernel/
    directly, for example to test a locally built package:

        scripts\new-native-elf-admission-table.ps1 -PackageRoot Apps\HelloWorld,Apps\PacMan

    Each package directory name becomes its /Apps directory. A package that
    fails the stack gate gets an "incompatible" record, so the kernel refuses
    it. There is no option to admit it anyway.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string[]]$PackageRoot,
    [string]$OutputDirectory = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (!$OutputDirectory) { $OutputDirectory = Join-Path $root 'out\native-elf-admission\local' }
Import-Module -Name (Join-Path $PSScriptRoot 'native-elf-admission.psm1') -Force
$records = @($PackageRoot | ForEach-Object { $_ -split ',' } | Where-Object { $_ } | ForEach-Object {
    $package = (Resolve-Path -LiteralPath $_).ProviderPath
    New-NativeElfAdmissionRecord -Name (Split-Path -Leaf $package) -PackageRoot $package -ReportDirectory $OutputDirectory
})
$table = Write-NativeElfAdmissionTable -Records $records -Profile Development -KernelDirectory (Join-Path $root 'kernel') -OutputDirectory $OutputDirectory
$records | Format-Table Name, PackageId, Compatible, ObservedGap, ElfSha256 -AutoSize | Out-String -Width 220 | Write-Host
Write-Host "Admission table $($table.Path) sha256=$($table.Sha256)"
