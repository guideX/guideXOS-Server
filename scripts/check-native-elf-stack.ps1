<#
.SYNOPSIS
    CPU7D4 Native ELF stack-guard compatibility gate (command line).

.DESCRIPTION
    Inspects each AMD64 Native ELF against the CPU7D3 runtime-stack guard
    contract (scripts/native-elf-stack-inspector.cs) and writes
    <label>.stack-gate.txt/.json reports. Exits 0 only when every ELF passes;
    any finding, missing tool or inspector error exits 1. There is no skip
    option. build.ps1 runs the same gate on every Native ELF it stages.
#>
param(
    [Parameter(Mandatory = $true)][string[]]$ElfPath,
    [Parameter(Mandatory = $true)][string]$ReportDirectory,
    [string]$Objdump = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
# pwsh -File passes a comma list as one string.
$ElfPath = @($ElfPath | ForEach-Object { $_ -split ',' } | Where-Object { ![string]::IsNullOrWhiteSpace($_) })
$repositoryRoot = Split-Path -Parent $PSScriptRoot
Import-Module (Join-Path $PSScriptRoot 'native-elf-stack-gate.psm1') -Force

$failed = 0
foreach ($elf in $ElfPath) {
    try {
        $result = Test-NativeElfStackCompatibility -ElfPath $elf -ReportDirectory $ReportDirectory -Objdump $Objdump -RepositoryRoot $repositoryRoot
        Write-Output $result.Summary
        if (!$result.Passed) { ++$failed }
    } catch {
        Write-Output "native-elf-stack-gate=FAIL"
        Write-Output "elf=$elf"
        Write-Output "error=$($_.Exception.Message)"
        ++$failed
    }
    Write-Output ''
}
if ($failed -ne 0) {
    Write-Output "native-elf-stack-gate: $failed of $($ElfPath.Count) ELF(s) FAILED"
    exit 1
}
Write-Output "native-elf-stack-gate: all $($ElfPath.Count) ELF(s) PASSED"
exit 0