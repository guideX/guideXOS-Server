[CmdletBinding()]
param(
    [int]$BootCount = 3,
    [int]$TimeoutSeconds = 45,
    [switch]$Phase27E,
    [switch]$Phase27F,
    [switch]$Phase27G,
    [switch]$Phase27H,
    [switch]$Phase27I,
    [switch]$Phase27J,
    [switch]$Phase27K,
    [switch]$Phase27L,
    [switch]$Phase27M,
    [switch]$Phase27MOnly,
    [switch]$Phase27N,
    [switch]$Phase27NOnly,
    [switch]$Phase27O,
    [switch]$Phase27OOnly,
    [switch]$Phase27P,
    [switch]$Phase27POnly,
    [switch]$Phase27Q,
    [switch]$Phase27QOnly,
    [switch]$Phase27R,
    [switch]$Phase27ROnly,
    [switch]$Phase27S,
    [switch]$Phase27SOnly,
    [switch]$Phase27T,
    [switch]$Phase27TOnly,
    [switch]$Phase27U,
    [switch]$Phase27UOnly,
    [switch]$Phase27V,
    [switch]$Phase27VOnly,
    [switch]$Phase27W,
    [switch]$Phase27WOnly,
    [switch]$Comp4DNativeBuildRunOnly,
    [switch]$Comp4FNativeBuildRunOnly,
    [switch]$Comp4KNativeBuildRunOnly,
    [switch]$Phase27X,
    [switch]$Phase27XOnly,
    [switch]$Phase27Y,
    [switch]$Phase27YOnly,
    [switch]$Phase27Z,
    [switch]$Phase27ZOnly,
    [switch]$Phase28A,
    [switch]$Phase28AOnly,
    [switch]$Phase28B,
    [switch]$Phase28BOnly,
    [switch]$Phase28C,
    [switch]$Phase28COnly,
    [switch]$Phase28D,
    [switch]$Phase28DOnly,
    [switch]$Phase28E,
    [switch]$Phase28EOnly,
    [switch]$Phase28F,
    [switch]$Phase28FOnly,
    [switch]$Phase28G,
    [switch]$Phase28GOnly,
    [switch]$Phase28H,
    [switch]$Phase28HOnly,
    [switch]$Phase28I,
    [switch]$Phase28IOnly,
    [switch]$Phase28J,
    [switch]$Phase28JOnly,
    [switch]$Phase28K,
    [switch]$Phase28KOnly,
    [switch]$Phase28L,
    [switch]$Phase28LOnly,
    [switch]$Phase28M,
    [switch]$Phase28MOnly,
    [switch]$Phase28N,
    [switch]$Phase28NOnly,
    [switch]$Phase28OOnly,
    [switch]$Phase28POnly,
    [switch]$Phase28QOnly,
    [switch]$Phase29GBeginDebugReturnOnly,
    [switch]$Phase29FDebugStartOnly,
    [switch]$Phase29COnly,
    [switch]$Phase29LOwnershipOnly,
    [switch]$Phase29LFullAcceptance,
    [switch]$Phase29YUseStagedDeveloperStudioPackage,
    [switch]$QemuExceptionTrace,
    [switch]$QacDeveloperStudioAcceptance,
    [string]$KernelBuildDirectory = '',
    [string]$EvidenceOutputDirectory = '',
    [string]$QacCliPath = '',
    [int]$QacAdmissionTimeoutSeconds = 1800,
    [string]$QacRetainedSessionId = '',
    [switch]$Phase29ISentinelOnly,
    [switch]$Phase29EManifestOnly
)

$ErrorActionPreference = "Stop"
Import-Module (Join-Path $PSScriptRoot "Phase29J.BootEvidence.psm1") -Force
Import-Module (Join-Path $PSScriptRoot "Phase29L.OwnershipEvidence.psm1") -Force
Import-Module (Join-Path $PSScriptRoot "DeveloperStudio.QacAcceptance.psm1") -Force
# Phase 27G includes the complete earlier integration chain.  The focused M
# mode deliberately keeps only the baseline C/D route plus the M smoke so a
# flaky optional earlier IDE repeat cannot mask the recursion proof.
if ($Phase29EManifestOnly) { $Phase29COnly = $true }
if ($Phase29LOwnershipOnly) { $Phase29COnly = $true }
if ($Phase29LFullAcceptance) { $Phase28QOnly = $true }
if ($QemuExceptionTrace -and -not ($Phase29LOwnershipOnly -or $Phase29LFullAcceptance)) {
    throw 'QemuExceptionTrace is diagnostic-only and requires a Phase 29L ownership run.'
}
if ($Phase29GBeginDebugReturnOnly) { $Phase29FDebugStartOnly = $true }
if ($Phase29FDebugStartOnly) { $Phase28QOnly = $true }
if ($Phase29ISentinelOnly) { $Phase28QOnly = $true }
if ($Phase29COnly) { $Phase28QOnly = $true }
$Comp4DNativeBuildRun = [bool]$Comp4DNativeBuildRunOnly
if ($Comp4DNativeBuildRun) { $Phase27WOnly = $true }
$Comp4FNativeBuildRun = [bool]$Comp4FNativeBuildRunOnly
if ($Comp4FNativeBuildRun) { $Phase27WOnly = $true }
$Comp4KNativeBuildRun = [bool]$Comp4KNativeBuildRunOnly
if ($Comp4KNativeBuildRun) { $Phase27WOnly = $true }
$Phase29LOwnershipGate = $Phase29LOwnershipOnly -or $Phase29LFullAcceptance
$qacPhase28QEnabled = [bool]$Phase28QOnly
$qacRetainedOwnerEnabled = $qacPhase28QEnabled
$qacAcceptanceEnabled = [bool]$QacDeveloperStudioAcceptance -and -not $qacPhase28QEnabled
$qacCliResolved = ''
$qacAcceptancePhase = if ($qacPhase28QEnabled) { '28Q' } else { '' }
$script:qacRecoveryRequired = $false
$script:qacPhase28QRetainedSessionId = ''
$script:qacPhase28QSessionOwnedHere = $false
if (-not [string]::IsNullOrWhiteSpace($QacRetainedSessionId) -and -not $qacPhase28QEnabled) {
    throw '-QacRetainedSessionId is valid only with the Phase28Q launch path.'
}
if ($qacPhase28QEnabled -and ($QacAdmissionTimeoutSeconds -lt 1 -or $QacAdmissionTimeoutSeconds -gt 86400)) {
    throw 'QacAdmissionTimeoutSeconds must be between 1 and 86400 seconds.'
}
if ($qacPhase28QEnabled) {
    $retainedModulePath = Join-Path $PSScriptRoot 'DeveloperStudio.QacRetainedSession.psm1'
    if (-not (Test-Path -LiteralPath $retainedModulePath -PathType Leaf)) {
        throw "Phase28Q requires the retained-session QAC client module: $retainedModulePath"
    }
    $loadedRetainedModule = Get-Module -Name 'DeveloperStudio.QacRetainedSession' | Select-Object -First 1
    if ($loadedRetainedModule) {
        if ([IO.Path]::GetFullPath($loadedRetainedModule.Path) -cne [IO.Path]::GetFullPath($retainedModulePath)) {
            throw "Phase28Q found a different QAC retained-session module already loaded: $($loadedRetainedModule.Path)"
        }
    } else { Import-Module $retainedModulePath }
    $script:qacPhase28QSessionOwnedHere = [string]::IsNullOrWhiteSpace($QacRetainedSessionId)
    if (-not $script:qacPhase28QSessionOwnedHere) { $script:qacPhase28QRetainedSessionId = $QacRetainedSessionId }
}
if ($qacAcceptanceEnabled) {
    if ($Comp4KNativeBuildRun) { $qacAcceptancePhase = 'COMP4K' }
    elseif ($Comp4FNativeBuildRun) { $qacAcceptancePhase = 'COMP4F' }
    elseif ($Comp4DNativeBuildRun) { $qacAcceptancePhase = 'COMP4D' }
    elseif ($Phase28OOnly) { $qacAcceptancePhase = '28O' }
    elseif ($Phase27F) { $qacAcceptancePhase = '27F' }
    elseif ($Phase27E) { $qacAcceptancePhase = '27E' }
    else { throw '-QacDeveloperStudioAcceptance requires focused Phase27E/Phase27F, Phase28QOnly, Phase28OOnly, Comp4DNativeBuildRunOnly, Comp4FNativeBuildRunOnly, or Comp4KNativeBuildRunOnly.' }
    if ($QacAdmissionTimeoutSeconds -lt 1 -or $QacAdmissionTimeoutSeconds -gt 86400) {
        throw 'QacAdmissionTimeoutSeconds must be between 1 and 86400 seconds.'
    }
    $qacCliResolved = Resolve-QacAcceptanceCliPath -Path $QacCliPath
}
$phase29yQualifiedDeveloperStudioSha256 = '7605FE1BC4BDF82833032E9381D4678672641F906510290DB99B92D0E744A0DE'
if ($Phase28QOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $false; $Phase28G = $false
    $Phase28H = $false; $Phase28I = $false; $Phase28J = $false; $Phase28K = $false; $Phase28L = $false
    $Phase28M = $true; $Phase28N = $false
} elseif ($Phase28POnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $false; $Phase28G = $false
    $Phase28H = $false; $Phase28I = $false; $Phase28J = $false; $Phase28K = $false; $Phase28L = $false
    $Phase28M = $true; $Phase28N = $true
} elseif ($Phase28OOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $false; $Phase28G = $false
    $Phase28H = $false; $Phase28I = $false; $Phase28J = $false; $Phase28K = $false; $Phase28L = $false
    $Phase28M = $true; $Phase28N = $true
} elseif ($Phase28NOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $false; $Phase28G = $false
    $Phase28H = $false; $Phase28I = $false; $Phase28J = $false; $Phase28K = $false; $Phase28L = $false
    $Phase28M = $true; $Phase28N = $true
} elseif ($Phase28MOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $false; $Phase28G = $false
    $Phase28H = $false; $Phase28I = $false; $Phase28J = $false; $Phase28K = $false; $Phase28L = $false; $Phase28M = $true
} elseif ($Phase28LOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $false; $Phase28G = $false
    $Phase28H = $false; $Phase28I = $false; $Phase28J = $false; $Phase28K = $false; $Phase28L = $true
} elseif ($Phase28KOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $false; $Phase28G = $false
    $Phase28H = $false; $Phase28I = $false; $Phase28J = $false; $Phase28K = $true
} elseif ($Phase28JOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $false; $Phase28G = $false
    $Phase28H = $false; $Phase28I = $false; $Phase28J = $true
} elseif ($Phase28IOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $false; $Phase28G = $true
    $Phase28H = $true; $Phase28HOnly = $false; $Phase28I = $true
} elseif ($Phase28HOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $false; $Phase28G = $false; $Phase28H = $true; $Phase28I = $false
} elseif ($Phase28GOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $false; $Phase28G = $true; $Phase28H = $false; $Phase28I = $false
} elseif ($Phase28FOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $false; $Phase28F = $true; $Phase28G = $false; $Phase28H = $false
} elseif ($Phase28EOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $false; $Phase28E = $true; $Phase28F = $false
} elseif ($Phase28DOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false
    $Phase28C = $false; $Phase28D = $true
} elseif ($Phase28COnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $false; $Phase28C = $true; $Phase28D = $false
} elseif ($Phase28BOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $false; $Phase28B = $true; $Phase28C = $false; $Phase28D = $false
} elseif ($Phase28AOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $false; $Phase28A = $true; $Phase28B = $false; $Phase28C = $false; $Phase28D = $false
} elseif ($Phase27ZOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $false; $Phase27Z = $true
} elseif ($Phase27YOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $false
    $Phase27Y = $true
} elseif ($Phase27XOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $false; $Phase27X = $true
} elseif ($Phase27WOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $false; $Phase27W = $true; $Phase27X = $false
} elseif ($Phase27VOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27U = $false; $Phase27V = $true; $Phase27W = $false
} elseif ($Phase27UOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $false
    $Phase27V = $false; $Phase27W = $false
    $Phase27U = $true
} elseif ($Phase27TOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $false; $Phase27T = $true
} elseif ($Phase27SOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $false; $Phase27S = $true; $Phase27T = $false
} elseif ($Phase27ROnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $false; $Phase27R = $true
} elseif ($Phase27QOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false; $Phase27P = $false
    $Phase27Q = $true; $Phase27T = $false
} elseif ($Phase27POnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false; $Phase27O = $false
    $Phase27P = $true
} elseif ($Phase27OOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false; $Phase27N = $false
    $Phase27O = $true
} elseif ($Phase27NOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $false
    $Phase27N = $true
} elseif ($Phase27MOnly) {
    $Phase27E = $false; $Phase27F = $false; $Phase27G = $false; $Phase27H = $false
    $Phase27I = $false; $Phase27J = $false; $Phase27K = $false; $Phase27L = $false
    $Phase27M = $true
} else {
    if ($Phase27Y) {
        $Phase27X = $true
    }
    if ($Phase27Z) {
        $Phase27Y = $true
    }
    if ($Phase27X) {
        $Phase27W = $true
    }
    if ($Phase27W) {
        $Phase27V = $true
    }
    if ($Phase27V) {
        $Phase27U = $true; $Phase27T = $true; $Phase27S = $true; $Phase27R = $true
        $Phase27Q = $true; $Phase27P = $true; $Phase27O = $true; $Phase27N = $true
        $Phase27M = $true; $Phase27L = $true; $Phase27K = $true; $Phase27J = $true
        $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true
    }
    if ($Phase27G) { $Phase27F = $true; $Phase27E = $true }
    if ($Phase27H) { $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27I) { $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27J) { $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27K) { $Phase27J = $true; $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27L) { $Phase27K = $true; $Phase27J = $true; $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27M) { $Phase27L = $true; $Phase27K = $true; $Phase27J = $true; $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27N) { $Phase27M = $true; $Phase27L = $true; $Phase27K = $true; $Phase27J = $true; $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27O) { $Phase27N = $true; $Phase27M = $true; $Phase27L = $true; $Phase27K = $true; $Phase27J = $true; $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27P) { $Phase27O = $true; $Phase27N = $true; $Phase27M = $true; $Phase27L = $true; $Phase27K = $true; $Phase27J = $true; $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27Q) { $Phase27P = $true; $Phase27O = $true; $Phase27N = $true; $Phase27M = $true; $Phase27L = $true; $Phase27K = $true; $Phase27J = $true; $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27R) { $Phase27Q = $true; $Phase27P = $true; $Phase27O = $true; $Phase27N = $true; $Phase27M = $true; $Phase27L = $true; $Phase27K = $true; $Phase27J = $true; $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27S) { $Phase27R = $true; $Phase27Q = $true; $Phase27P = $true; $Phase27O = $true; $Phase27N = $true; $Phase27M = $true; $Phase27L = $true; $Phase27K = $true; $Phase27J = $true; $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase27T) { $Phase27S = $true; $Phase27R = $true; $Phase27Q = $true; $Phase27P = $true; $Phase27O = $true; $Phase27N = $true; $Phase27M = $true; $Phase27L = $true; $Phase27K = $true; $Phase27J = $true; $Phase27I = $true; $Phase27H = $true; $Phase27G = $true; $Phase27F = $true; $Phase27E = $true }
    if ($Phase28N) { $Phase28M = $true }
    if ($Phase28L) { $Phase28K = $true }
    if ($Phase28K) { $Phase28J = $true }
    if ($Phase28I) { $Phase28H = $true }
    if ($Phase28H) { $Phase28G = $true }
    if ($Phase28G) { $Phase28F = $true }
    if ($Phase28F) { $Phase28E = $true }
}
# The Phase 27R IDE proof includes several guest build/run cycles. Give that
# workload enough time when callers use the script default, while preserving
# an explicitly longer timeout unchanged.
if (($Phase27R -or $Phase27S -or $Phase27T) -and $TimeoutSeconds -lt 120) { $TimeoutSeconds = 120 }
if (($Phase27U -or $Phase27V) -and $TimeoutSeconds -lt 120) { $TimeoutSeconds = 120 }
if ($Phase27W -and $TimeoutSeconds -lt 120) { $TimeoutSeconds = 120 }
if ($Phase27X -and $TimeoutSeconds -lt 120) { $TimeoutSeconds = 120 }
if ($Phase27Y -and $TimeoutSeconds -lt 120) { $TimeoutSeconds = 120 }
if ($Phase27Z -and $TimeoutSeconds -lt 120) { $TimeoutSeconds = 120 }
if (($Phase28A -or $Phase28B -or $Phase28C -or $Phase28D -or $Phase28E -or $Phase28F -or $Phase28G -or $Phase28H -or $Phase28I) -and $TimeoutSeconds -lt 120) { $TimeoutSeconds = 120 }
if (($Phase28J -or $Phase28K) -and $TimeoutSeconds -lt 120) { $TimeoutSeconds = 120 }
if (($Phase28L -or $Phase28M -or $Phase28N -or $Phase28OOnly -or $Phase28POnly -or $Phase28QOnly -or $Phase29COnly -or $Phase29ISentinelOnly -or $Phase29EManifestOnly) -and $TimeoutSeconds -lt 120) { $TimeoutSeconds = 120 }
$root = Split-Path -Parent $PSScriptRoot
$kernelDirectory = Join-Path $root "kernel"
$kernelBuildDirectoryRelative = 'build/amd64'
if (-not [string]::IsNullOrWhiteSpace($KernelBuildDirectory)) {
    $candidateBuildDirectory = $KernelBuildDirectory.Replace('\', '/').Trim('/')
    if ($candidateBuildDirectory -notmatch '^out/' -or
        $candidateBuildDirectory -match '(^|/)\.\.(?:/|$)' -or
        $candidateBuildDirectory -match '^[A-Za-z]:') {
        throw 'KernelBuildDirectory must be a relative path under kernel/out.'
    }
    $kernelBuildDirectoryRelative = $candidateBuildDirectory
}
$kernelBuildDirectory = Join-Path $kernelDirectory $kernelBuildDirectoryRelative
$espDirectory = Join-Path $root "ESP"
$fixtureDirectory = Join-Path $root "scripts/fixtures/phase27b"
$phase27dFixtureDirectory = Join-Path $root "scripts/fixtures/phase27d"
$phase27eFixtureDirectory = Join-Path $root "scripts/fixtures/phase27e"
$phase27fFixtureDirectory = Join-Path $root "scripts/fixtures/phase27f"
$phase27gFixtureDirectory = Join-Path $root "scripts/fixtures/phase27g"
$phase27hFixtureDirectory = Join-Path $root "scripts/fixtures/phase27h"
$phase27iFixtureDirectory = Join-Path $root "scripts/fixtures/phase27i"
$phase27jFixtureDirectory = Join-Path $root "scripts/fixtures/phase27j"
$phase27kFixtureDirectory = Join-Path $root "scripts/fixtures/phase27k"
$phase27lFixtureDirectory = Join-Path $root "scripts/fixtures/phase27l"
$phase27mFixtureDirectory = Join-Path $root "scripts/fixtures/phase27m"
$phase27nFixtureDirectory = Join-Path $root "scripts/fixtures/phase27n"
$phase27oFixtureDirectory = Join-Path $root "scripts/fixtures/phase27o"
$phase27pFixtureDirectory = Join-Path $root "scripts/fixtures/phase27p"
$phase27qFixtureDirectory = Join-Path $root "scripts/fixtures/phase27q"
$phase27rFixtureDirectory = Join-Path $root "scripts/fixtures/phase27r"
$phase27sFixtureDirectory = Join-Path $root "scripts/fixtures/phase27s"
$phase27tFixtureDirectory = Join-Path $root "scripts/fixtures/phase27t"
$phase27uFixtureDirectory = Join-Path $root "scripts/fixtures/phase27u"
$phase27vFixtureDirectory = Join-Path $root "scripts/fixtures/phase27v"
$phase27wFixtureDirectory = Join-Path $root "scripts/fixtures/phase27w"
$phase27xFixtureDirectory = Join-Path $root "scripts/fixtures/phase27x"
$phase27yFixtureDirectory = Join-Path $root "scripts/fixtures/phase27y"
$phase27zFixtureDirectory = Join-Path $root "scripts/fixtures/phase27z"
$phase28aFixtureDirectory = Join-Path $root "scripts/fixtures/phase28a"
$phase28bFixtureDirectory = Join-Path $root "scripts/fixtures/phase28b"
$phase28cFixtureDirectory = Join-Path $root "scripts/fixtures/phase28c"
$phase28dFixtureDirectory = Join-Path $root "scripts/fixtures/phase28d"
$phase28eFixtureDirectory = Join-Path $root "scripts/fixtures/phase28e"
$phase28fFixtureDirectory = Join-Path $root "scripts/fixtures/phase28f"
$phase28gFixtureDirectory = Join-Path $root "scripts/fixtures/phase28g"
$phase28hFixtureDirectory = Join-Path $root "scripts/fixtures/phase28h"
$phase28jFixtureDirectory = Join-Path $root "scripts/fixtures/phase28j"
$phase28kFixtureDirectory = Join-Path $root "scripts/fixtures/phase28k"
$phase28lFixtureDirectory = Join-Path $root "scripts/fixtures/phase28l"
$phase28mFixtureDirectory = Join-Path $root "scripts/fixtures/phase28m"
$phase28oFixtureDirectory = Join-Path $root "ESP/P28O"
$phase28qFixtureDirectory = Join-Path $root "ESP/P28Q"
$developerStudioRoot = Join-Path (Split-Path -Parent $root) "guideXOS_Developer_Studio"
$diagnosticSentinelDefinition = Join-Path $developerStudioRoot "src/developer_studio_diagnostic_sentinel.h"
$diagnosticSentinelGuestPath = $null
$diagnosticSentinelContent = $null
if (Test-Path -LiteralPath $diagnosticSentinelDefinition -PathType Leaf) {
    $sentinelDefinitionText = [IO.File]::ReadAllText($diagnosticSentinelDefinition)
    $pathMatch = [regex]::Match($sentinelDefinitionText, '(?m)^#define GUIDEXOS_PHASE28Q_DIAGNOSTIC_SENTINEL_PATH "([^"]+)"\s*$')
    $contentMatch = [regex]::Match($sentinelDefinitionText, '(?m)^#define GUIDEXOS_PHASE28Q_DIAGNOSTIC_SENTINEL_CONTENT "([^"]+)"\s*$')
    if ($pathMatch.Success -and $contentMatch.Success) {
        $diagnosticSentinelGuestPath = $pathMatch.Groups[1].Value
        $diagnosticSentinelContent = $contentMatch.Groups[1].Value
    }
}
$developerStudioPackageDirectory = Join-Path $root "Apps/DeveloperStudio"
$phase27eAppDirectory = Join-Path $root "Apps/DS27E"
$phase27fAppDirectory = Join-Path $root "Apps/DS27F"
$phase27gAppDirectory = Join-Path $root "Apps/DS27G"
$phase27hAppDirectory = Join-Path $root "Apps/DS27H"
$phase27iAppDirectory = Join-Path $root "Apps/DS27I"
$phase27jAppDirectory = Join-Path $root "Apps/DS27J"
$phase27kAppDirectory = Join-Path $root "Apps/DS27K"
$phase27lAppDirectory = Join-Path $root "Apps/DS27L"
$phase27mAppDirectory = Join-Path $root "Apps/DS27M"
$phase27nAppDirectory = Join-Path $root "Apps/DS27N"
$phase27oAppDirectory = Join-Path $root "Apps/DS27O"
$phase27pAppDirectory = Join-Path $root "Apps/DS27P"
$phase27qAppDirectory = Join-Path $root "Apps/DS27Q"
$phase27rAppDirectory = Join-Path $root "Apps/DS27R"
$phase27sAppDirectory = Join-Path $root "Apps/DS27S"
$phase27tAppDirectory = Join-Path $root "Apps/DS27T"
$qemuPath = "C:\Program Files\qemu\qemu-system-x86_64.exe"
$ovmfCodePath = Join-Path $root "OVMF.fd"
$tempDirectory = Join-Path ([System.IO.Path]::GetTempPath()) ("guidexos-phase28g-" + [guid]::NewGuid().ToString("N"))
$evidenceDirectory = Join-Path $tempDirectory "artifacts"
$bootloaderOutputDirectory = Join-Path $tempDirectory "bootloader-bin"
$bootloaderIntermediateDirectory = Join-Path $tempDirectory "bootloader-obj"
if ($Phase27E -or $Phase27F) {
    $phase27eAppDirectory = Join-Path $tempDirectory 'Apps/DS27E'
}
if ($Phase27F) {
    $phase27fAppDirectory = Join-Path $tempDirectory 'Apps/DS27F'
}
$backups = @{}
$directoryBackups = @{}
$activeEspDirectory = $espDirectory
$oldExtraCFlags = $env:EXTRA_CFLAGS

function Write-P29JHostTrace([string]$path, [string]$stage, [string]$details) {
    $line = "{0} {1} {2}" -f [DateTime]::UtcNow.ToString('o'), $stage, $details
    Write-Host $line -ForegroundColor DarkCyan
    [IO.File]::AppendAllText($path, $line + [Environment]::NewLine, [Text.Encoding]::UTF8)
}

function ConvertFrom-QacTimestamp([string]$Value) {
    if ([string]::IsNullOrWhiteSpace($Value)) { return $null }
    try {
        return [DateTime]::Parse($Value, [Globalization.CultureInfo]::InvariantCulture,
            [Globalization.DateTimeStyles]::RoundtripKind).ToUniversalTime()
    } catch {
        return $null
    }
}

function Get-RequiredTool([string]$name, [string]$fallback) {
    $command = Get-Command $name -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    if ($fallback -and (Test-Path $fallback)) { return $fallback }
    throw "Required tool not found: $name"
}

function Quote-ProcessArgument([string]$value) {
    if ($value -notmatch '[\s"]') { return $value }
    return '"' + $value.Replace('"', '\"') + '"'
}

function Read-SerialText([string]$path) {
    if (!(Test-Path $path)) { return "" }
    return [System.IO.File]::ReadAllText($path)
}

function Register-QacOutputLine([string]$Line, [string]$StreamName, [System.Text.StringBuilder]$Buffer,
    [hashtable]$QacState, [string]$HostTracePath, [int]$RunNumber) {
    [void]$Buffer.AppendLine($Line)
    if ($StreamName -eq 'stderr') {
        if ($Line -match '^QAC reservation requested: id=([^ ]+)') { $QacState.ReservationId = $Matches[1]; $QacState.AdmissionRecorded = $true }
        if ($Line -match '^QAC queued for exclusive acceptance:') { $QacState.Pending = $true }
        if ($Line -match '^QAC blocked by foreign QEMU:|^QAC acceptance admission blocked:') { $QacState.Pending = $true }
        if ($Line -match '^QAC exclusive reservation granted:') { $QacState.Pending = $false; $QacState.Granted = $true }
        if ($Line -match '^QAC QEMU launched: reservation=([^ ]+) pid=(\d+)') {
            $QacState.ReservationId = $Matches[1]
            $QacState.ChildProcessId = [int]$Matches[2]
            $QacState.Launched = $true
            if ($null -eq $QacState.RunStartedAtUtc) {
                $launchTimeMatch = [regex]::Match($Line, ' launch_utc=(?<timestamp>[^ ]+)')
                $QacState.RunStartedAtUtc = ConvertFrom-QacTimestamp $launchTimeMatch.Groups['timestamp'].Value
                if ($null -eq $QacState.RunStartedAtUtc) { $QacState.RunStartedAtUtc = [DateTime]::UtcNow }
            }
        }
        if ($Line -match '^QAC could not verify QEMU registration for reservation ([^: ]+)') {
            $QacState.ReservationId = $Matches[1]
            $QacState.Launched = $true
            $QacState.RegistrationUnverified = $true
            if ($null -eq $QacState.RunStartedAtUtc) { $QacState.RunStartedAtUtc = [DateTime]::UtcNow }
        }
        if ($Line -match '^QAC QEMU exited: .*exitCode=(-?\d+)') {
            $QacState.QemuExitCode = [int]$Matches[1]
            $exitTimeMatch = [regex]::Match($Line, ' exit_utc=(?<timestamp>[^ ]+)')
            $QacState.QemuExitedAtUtc = ConvertFrom-QacTimestamp $exitTimeMatch.Groups['timestamp'].Value
            if ($null -eq $QacState.QemuExitedAtUtc) { $QacState.QemuExitedAtUtc = [DateTime]::UtcNow }
            $QacState.QemuExited = $true
        }
        if ($Line -match '^QAC reservation released:') { $QacState.Released = $true }
        if ($Line -match '^QAC Recovery Required|^QAC reservation release is not verified:') { $QacState.RecoveryRequired = $true }
        if ($Line -match '^Coordinator unavailable:') { $QacState.CoordinatorUnavailable = $true }
        if ($Line -match '^QAC queued reservation cancelled:|^QAC reservation cancelled before launch:') { $QacState.Cancelled = $true; $QacState.QueueCancellationConfirmed = $true }
    }

    if ($Line.StartsWith('{', [StringComparison]::Ordinal)) {
        try {
            $event = $Line | ConvertFrom-Json -ErrorAction Stop
            if ($event.reservationId) { $QacState.ReservationId = [string]$event.reservationId }
            if ($event.state -eq 'Running' -and $event.childProcessId) {
                $QacState.ChildProcessId = [int]$event.childProcessId
                $QacState.ProcessIdentity = [string]$event.processIdentity
                $QacState.Launched = $true
                if ($null -eq $QacState.RunStartedAtUtc) {
                    $QacState.RunStartedAtUtc = ConvertFrom-QacTimestamp ([string]$event.processStartTimeUtc)
                    if ($null -eq $QacState.RunStartedAtUtc) { $QacState.RunStartedAtUtc = [DateTime]::UtcNow }
                }
            }
        } catch { }
    }

    if ($StreamName -eq 'stderr' -and ($Line.StartsWith('QAC ', [StringComparison]::Ordinal) -or
        $Line.StartsWith('Coordinator unavailable:', [StringComparison]::Ordinal) -or
        $Line.StartsWith('Could not start child process:', [StringComparison]::Ordinal))) {
        Write-Host $Line -ForegroundColor DarkCyan
        Write-P29JHostTrace $HostTracePath 'QAC STATUS' ("boot={0} {1}" -f $RunNumber, $Line)
    }
}

function Receive-QacProcessOutputLine([System.Threading.Tasks.Task[string]]$PendingLine,
    [System.IO.StreamReader]$Reader, [System.Text.StringBuilder]$Buffer, [hashtable]$QacState,
    [string]$StreamName, [string]$HostTracePath, [int]$RunNumber) {
    if ($null -eq $PendingLine) {
        return [pscustomobject]@{ PendingLine = $null; Finished = $true }
    }
    if (-not $PendingLine.IsCompleted) {
        return [pscustomobject]@{ PendingLine = $PendingLine; Finished = $false }
    }
    $line = $PendingLine.GetAwaiter().GetResult()
    if ($null -eq $line) { return [pscustomobject]@{ PendingLine = $null; Finished = $true } }
    Register-QacOutputLine -Line $line -StreamName $StreamName -Buffer $Buffer -QacState $QacState `
        -HostTracePath $HostTracePath -RunNumber $RunNumber
    return [pscustomobject]@{ PendingLine = $Reader.ReadLineAsync(); Finished = $false }
}

function Request-QacGuestShutdown([hashtable]$QacState, [Diagnostics.Process]$QacProcess,
    [int]$QmpPort, [string]$Reason, [string]$HostTracePath, [int]$RunNumber) {
    if (-not $QacState.ShutdownRequested) {
        $QacState.ShutdownRequested = $true
        $QacState.ShutdownRequestedAtUtc = [DateTime]::UtcNow
        $QacState.GracefulDeadline = [DateTime]::UtcNow.AddSeconds(15)
        Write-Host "QAC: Requesting graceful QEMU shutdown for boot $RunNumber ($Reason)." -ForegroundColor DarkCyan
        Write-P29JHostTrace $HostTracePath 'QAC SHUTDOWN REQUEST' ("boot={0} reason={1} pid={2}" -f $RunNumber, $Reason, $QacState.ChildProcessId)
    }
    if ($QacState.QmpQuitSent -or $QacProcess.HasExited) { return }
    $QacState.LastQmpAttemptAtUtc = [DateTime]::UtcNow
    try {
        [void](Send-QacQmpQuit -Port $QmpPort -TimeoutSeconds 3)
        $QacState.QmpQuitSent = $true
        Write-P29JHostTrace $HostTracePath 'QAC QMP QUIT SENT' ("boot={0} pid={1}" -f $RunNumber, $QacState.ChildProcessId)
    } catch {
        $QacState.QmpFailure = $_.Exception.Message
        Write-Host "QAC: Graceful QMP shutdown request failed; reservation remains active while QAC verifies the child." -ForegroundColor Yellow
        Write-P29JHostTrace $HostTracePath 'QAC QMP QUIT FAILED' ("boot={0} pid={1} error={2}" -f $RunNumber, $QacState.ChildProcessId, $_.Exception.GetType().Name)
    }
}

function Get-Phase28ZHash([string]$path, [string]$label) {
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "P28Z BOOT_IMAGE staging failed: required $label is missing at $path"
    }
    return (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToUpperInvariant()
}

function Get-Fnv1a64Hex([string]$path) {
    $bytes = [System.IO.File]::ReadAllBytes($path)
    $hash = [System.Numerics.BigInteger]::Parse('14695981039346656037')
    $prime = [System.Numerics.BigInteger]::Parse('1099511628211')
    $modulus = [System.Numerics.BigInteger]::Parse('18446744073709551616')
    foreach ($byte in $bytes) {
        $hash = $hash -bxor [System.Numerics.BigInteger]::new([long]$byte)
        $hash = [System.Numerics.BigInteger]::Remainder($hash * $prime, $modulus)
    }
    return ('0x{0:X16}' -f [uint64]$hash)
}

function Get-Phase29IBootTreeIdentity([string]$imageRoot) {
    $rows = New-Object 'System.Collections.Generic.List[string]'
    $resolvedRoot = [IO.Path]::GetFullPath($imageRoot).TrimEnd([IO.Path]::DirectorySeparatorChar, [IO.Path]::AltDirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar
    foreach ($file in Get-ChildItem -LiteralPath $imageRoot -Recurse -File | Sort-Object FullName) {
        $relativePath = $file.FullName.Substring($resolvedRoot.Length).Replace('\', '/')
        $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToUpperInvariant()
        $rows.Add("$relativePath|$($file.Length)|$hash")
    }
    $manifest = [Text.Encoding]::UTF8.GetBytes(($rows -join "`n"))
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return ([BitConverter]::ToString($sha.ComputeHash($manifest))).Replace('-', '') }
    finally { $sha.Dispose() }
}

function Assert-Phase28ZBootImage([int]$runNumber, [string]$imageRoot, [string]$stageId) {
    if (!$diagnosticSentinelGuestPath -or !$diagnosticSentinelContent) {
        throw "P29I canonical sentinel definition is missing or invalid: $diagnosticSentinelDefinition"
    }
    $sentinelRelativePath = $diagnosticSentinelGuestPath.TrimStart('/').Replace('/', [IO.Path]::DirectorySeparatorChar)
    $sentinel = Join-Path $imageRoot $sentinelRelativePath
    $kernelHash = Get-Phase28ZHash (Join-Path $imageRoot "kernel.elf") "kernel artifact"
    $studioHash = Get-Phase28ZHash (Join-Path $imageRoot "Apps/DeveloperStudio/bin/amd64/developerstudio.elf") "Developer Studio AMD64 payload"
    $projectHash = Get-Phase28ZHash (Join-Path $imageRoot "P28Q/guidexos.project") "diagnostic project"
    $configHash = Get-Phase28ZHash (Join-Path $imageRoot "Apps/DeveloperStudio/app.json") "Developer Studio configuration"
    if (!(Test-Path -LiteralPath $sentinel -PathType Leaf)) {
        throw "P29I BOOT_IMAGE staging failed on boot ${runNumber}: canonical sentinel is absent at $sentinel"
    }
    $sentinelBytes = [IO.File]::ReadAllBytes($sentinel)
    $sentinelText = [Text.Encoding]::UTF8.GetString($sentinelBytes)
    if ($sentinelText -cne $diagnosticSentinelContent) {
        throw "P29I BOOT_IMAGE staging failed on boot ${runNumber}: sentinel content mismatch at $sentinel"
    }
    foreach ($fixture in @("P28Q/CMakeLists.txt", "P28Q/build.ps1", "P28Q/README.md", "P28Q/app/app.json", "P28Q/src/main.cpp", "P28Q/src/helper.cpp")) {
        if (!(Test-Path -LiteralPath (Join-Path $imageRoot $fixture) -PathType Leaf)) {
            throw "P28Z BOOT_IMAGE staging failed on boot ${runNumber}: fixture file is absent: $fixture"
        }
    }
    $sentinelHash = (Get-FileHash -LiteralPath $sentinel -Algorithm SHA256).Hash.ToUpperInvariant()
    $treeHash = Get-Phase29IBootTreeIdentity $imageRoot
    $identityBytes = [Text.Encoding]::UTF8.GetBytes("$stageId|$([IO.Path]::GetFullPath($imageRoot))|$treeHash")
    $identitySha = [Security.Cryptography.SHA256]::Create()
    try { $espIdentity = ([BitConverter]::ToString($identitySha.ComputeHash($identityBytes))).Replace('-', '') }
    finally { $identitySha.Dispose() }
    Write-Host ("P29I HOST_STAGE boot={0} stage_id={1} filesystem=qemu-vvfat-directory-backed-fat esp_path={2} esp_identity={3} tree_sha256={4}" -f
        $runNumber, $stageId, [IO.Path]::GetFullPath($imageRoot), $espIdentity, $treeHash) -ForegroundColor DarkCyan
    Write-Host ("P29I HOST_SENTINEL boot={0} host_path={1} guest_path={2} relative_path={3} exists=1 bytes={4} content={5} sha256={6}" -f
        $runNumber, [IO.Path]::GetFullPath($sentinel), $diagnosticSentinelGuestPath, $sentinelRelativePath.Replace('\', '/'),
        $sentinelBytes.Length, $sentinelText, $sentinelHash) -ForegroundColor DarkCyan
    Write-Host ("P29I HOST_BOOT_IMAGE boot={0} kernel_path={1} kernel_sha256={2}" -f
        $runNumber, [IO.Path]::GetFullPath((Join-Path $imageRoot "kernel.elf")), $kernelHash) -ForegroundColor DarkCyan
    Write-Host ("P28Z BOOT_IMAGE boot={0} arch=amd64 kernel={1} developer_studio={2} project={3} config={4} sentinel=present project_fixture=present isolated=present" -f
        $runNumber, $kernelHash, $studioHash, $projectHash, $configHash) -ForegroundColor DarkCyan

    return [pscustomobject]@{
        StageId = $stageId
        EspPath = [IO.Path]::GetFullPath($imageRoot)
        TreeSha256 = $treeHash
        KernelPath = [IO.Path]::GetFullPath((Join-Path $imageRoot "kernel.elf"))
        KernelSha256 = $kernelHash
        DeveloperStudioPath = [IO.Path]::GetFullPath((Join-Path $imageRoot "Apps/DeveloperStudio/bin/amd64/developerstudio.elf"))
        DeveloperStudioSha256 = $studioHash
        LoaderPath = [IO.Path]::GetFullPath((Join-Path $imageRoot "EFI/BOOT/BOOTX64.EFI"))
        LoaderSha256 = (Get-Phase28ZHash (Join-Path $imageRoot "EFI/BOOT/BOOTX64.EFI") "UEFI loader artifact")
        SentinelPath = [IO.Path]::GetFullPath($sentinel)
        SentinelSha256 = $sentinelHash
    }
}

function Export-SerialArtifact([string]$serial, [string]$name, [string]$destination) {
    $escapedName = [regex]::Escape($name)
    $pattern = "(?s)NativeElf: artifact_begin=$escapedName bytes=([0-9A-Fa-f]{8})\r?\nNativeElf: artifact_hex=([0-9A-Fa-f]+)\r?\nNativeElf: artifact_end=$escapedName"
    $match = [regex]::Match($serial, $pattern)
    if (!$match.Success) { throw "serial ELF evidence missing: $name" }

    $byteCount = [Convert]::ToInt32($match.Groups[1].Value, 16)
    $hex = $match.Groups[2].Value
    if ($byteCount -le 0 -or $hex.Length -ne ($byteCount * 2)) {
        throw "serial ELF evidence has invalid length: $name"
    }

    $bytes = New-Object byte[] $byteCount
    for ($index = 0; $index -lt $byteCount; ++$index) {
        $bytes[$index] = [Convert]::ToByte($hex.Substring($index * 2, 2), 16)
    }
    [System.IO.File]::WriteAllBytes($destination, $bytes)
}

function Stage-Phase27HProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27hFixtureDirectory $target -Recurse -Force
    $sourceDirectory = Join-Path $target "src"
    $testDirectory = Join-Path $target "tests"
    New-Item -ItemType Directory -Force -Path $testDirectory | Out-Null
    foreach ($sourceName in @("h27eq.c", "h27eqfalse.c", "h27cmp.c", "h27if.c", "h27suppress.c", "h27ifelse.c", "h27else.c", "h27nested.c", "h27truthy.c", "h27falsy.c", "h27assign.c", "h27missing.c", "h27invalid.c")) {
        Move-Item (Join-Path $target $sourceName) (Join-Path $testDirectory $sourceName) -Force
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $target "out") | Out-Null
}

function Stage-Phase27IProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27iFixtureDirectory $target -Recurse -Force
    $testDirectory = Join-Path $target "tests"
    New-Item -ItemType Directory -Force -Path $testDirectory | Out-Null
    foreach ($sourceName in @(
        "i27and11.c", "i27and10.c", "i27and01.c", "i27and00.c",
        "i27or11.c", "i27or10.c", "i27or01.c", "i27or00.c",
        "i27canonicaland.c", "i27canonicalor.c", "i27preca.c", "i27precb.c", "i27precc.c",
        "i27andif.c", "i27orif.c", "i27mixed.c", "i27nested.c", "i27assign.c",
        "i27shortand.c", "i27shortor.c", "i27invalid.c", "i27singleand.c", "i27singleor.c")) {
        Move-Item (Join-Path $target $sourceName) (Join-Path $testDirectory $sourceName) -Force
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $target "out") | Out-Null
}

function Stage-Phase27JProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27jFixtureDirectory $target -Recurse -Force
    $testDirectory = Join-Path $target "tests"
    New-Item -ItemType Directory -Force -Path $testDirectory | Out-Null
    foreach ($sourceName in @(
        "j27basic.c", "j27sum.c", "j27zero.c", "j27reeval.c", "j27logical.c", "j27logical_or.c",
        "j27ifwhile.c", "j27whileif.c", "j27nested.c", "j27bodydecl.c", "j27calls.c",
        "j27runtime1.c", "j27runtime2.c", "j27return.c", "j27invalid_empty.c",
        "j27invalid_relational.c", "j27missing.c")) {
        Move-Item (Join-Path $target $sourceName) (Join-Path $testDirectory $sourceName) -Force
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $target "out") | Out-Null
}

function Stage-Phase27KProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27kFixtureDirectory $target -Recurse -Force
    $testDirectory = Join-Path $target "tests"
    New-Item -ItemType Directory -Force -Path $testDirectory | Out-Null
    foreach ($sourceName in @(
        "k27basic.c", "k27continue.c", "k27break_if.c", "k27continue_if.c", "k27combined.c",
        "k27skip_tail.c", "k27break_tail.c", "k27nested_break.c", "k27nested_continue.c",
        "k27host_continue.c", "k27host_break.c", "k27break_outside.c", "k27continue_outside.c",
        "k27invalid_break.c", "k27invalid_continue.c", "k27missing_break_return.c",
        "k27missing_continue_return.c", "k27capacity.c")) {
        Move-Item (Join-Path $target $sourceName) (Join-Path $testDirectory $sourceName) -Force
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $target "out") | Out-Null
}

function Stage-Phase27LProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27lFixtureDirectory $target -Recurse -Force
    $testDirectory = Join-Path $target "tests"
    New-Item -ItemType Directory -Force -Path $testDirectory | Out-Null
    foreach ($sourceName in @(
        "l27zero.c", "l27one.c", "l27multi.c", "l27four.c", "l27nested.c", "l27expr.c",
        "l27condition.c", "l27loop.c", "l27if.c", "l27control.c", "l27forward.c", "l27backward.c",
        "l27isolation.c", "l27param.c", "l27entry.c", "l27missing.c", "l27duplicate_param.c",
        "l27duplicate_function.c", "l27param_limit.c", "l27arg_count.c", "l27unknown.c", "l27recursion.c")) {
        Move-Item (Join-Path $target $sourceName) (Join-Path $testDirectory $sourceName) -Force
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $target "out") | Out-Null
}

function Stage-Phase27MProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27mFixtureDirectory $target -Recurse -Force
    $testDirectory = Join-Path $target "tests"
    New-Item -ItemType Directory -Force -Path $testDirectory | Out-Null
    foreach ($sourceName in @(
        "m27recursive.c", "m27local.c", "m27param.c", "m27control.c", "m27loop.c",
        "m27nested.c", "m27expression.c", "m27mutual.c", "m27boundary.c",
        "m27overboundary.c", "m27deep.c")) {
        Move-Item (Join-Path $target $sourceName) (Join-Path $testDirectory $sourceName) -Force
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $target "out") | Out-Null
}

function Stage-Phase27NProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27nFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27OProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27oFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27PProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27pFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27QProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27qFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27RProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27rFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27SProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27sFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27TProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27tFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27UProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27uFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27VProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27vFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27WProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27wFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27XProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27xFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27YProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27yFixtureDirectory $target -Recurse -Force
}

function Stage-Phase27ZProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase27zFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28AProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28aFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28BProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28bFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28CProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28cFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28DProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28dFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28EProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28eFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28FProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28fFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28GProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28gFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28HProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28hFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28JProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28jFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28KProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28kFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28LProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28lFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28MProject([string]$target) {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28mFixtureDirectory $target -Recurse -Force
}

function Stage-Phase28OProject([string]$target) {
    # Phase 28O is checked in under ESP/P28O so the fixture is also available
    # to the normal package/QEMU staging path. When the target is that source
    # directory, leave it in place and only let the caller create its output
    # directory.
    if ([IO.Path]::GetFullPath($target) -eq [IO.Path]::GetFullPath($phase28oFixtureDirectory)) {
        return
    }
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28oFixtureDirectory $target -Recurse -Force
    # The QAC directory-backed FAT fixture rejects the guest compiler's
    # mkdir for /P28O/build/obj, after creating the preceding output folders.
    # Stage the empty output tree up front so this debugger acceptance tests
    # compilation and breakpoint behavior, not guest FAT directory creation.
    New-Item -ItemType Directory -Force -Path @(
        (Join-Path $target "build/bin/amd64"),
        (Join-Path $target "build/obj/amd64")
    ) | Out-Null
}

function Stage-Phase28QProject([string]$target) {
    if ([IO.Path]::GetFullPath($target) -eq [IO.Path]::GetFullPath($phase28qFixtureDirectory)) {
        return
    }
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    Copy-Item $phase28qFixtureDirectory $target -Recurse -Force
}

function Invoke-QemuProofBoot([int]$runNumber, [string]$qemu, [object]$finalEspAudit) {
    $serialPath = Join-Path $tempDirectory ("boot{0}.serial.log" -f $runNumber)
    $debugconPath = Join-Path $tempDirectory ("boot{0}.debugcon.log" -f $runNumber)
    $qemuDebugPath = Join-Path $tempDirectory ("boot{0}.qemu-debug.log" -f $runNumber)
    $stdoutPath = Join-Path $tempDirectory ("boot{0}.stdout.log" -f $runNumber)
    $stderrPath = Join-Path $tempDirectory ("boot{0}.stderr.log" -f $runNumber)
    $hostTracePath = Join-Path $tempDirectory ("boot{0}.host-trace.log" -f $runNumber)
    $resolvedEspPath = [IO.Path]::GetFullPath($activeEspDirectory)
    $preSpawnTreeHash = Get-Phase29IBootTreeIdentity $activeEspDirectory
    if ($finalEspAudit -and $preSpawnTreeHash -cne $finalEspAudit.TreeSha256) {
        throw "P29J immutable-stage check failed on boot ${runNumber}: ESP tree changed after final audit"
    }
    if ($finalEspAudit) {
        Write-P29JHostTrace $hostTracePath 'P29J HOST 02 esp_audit_pass' ("boot={0} stage_id={1} esp={2} tree_sha256={3} pre_spawn_tree_sha256={4} kernel={5} kernel_sha256={6} loader={7} loader_sha256={8} developer_studio={9} developer_studio_sha256={10} sentinel={11} sentinel_sha256={12} host_mutations_after_audit=0" -f
            $runNumber, $finalEspAudit.StageId, $resolvedEspPath, $finalEspAudit.TreeSha256, $preSpawnTreeHash,
            $finalEspAudit.KernelPath, $finalEspAudit.KernelSha256, $finalEspAudit.LoaderPath, $finalEspAudit.LoaderSha256,
            $finalEspAudit.DeveloperStudioPath, $finalEspAudit.DeveloperStudioSha256, $finalEspAudit.SentinelPath, $finalEspAudit.SentinelSha256)
    }
    if ($Phase29ISentinelOnly -or $Phase29LOwnershipGate) {
        $qemuArguments = New-P29JQemuArguments -OvmfCodePath ([IO.Path]::GetFullPath($ovmfCodePath)) `
            -EspPath $resolvedEspPath -SerialPath ([IO.Path]::GetFullPath($serialPath)) `
            -DebugconPath ([IO.Path]::GetFullPath($debugconPath)) -QemuDebugPath ([IO.Path]::GetFullPath($qemuDebugPath)) `
            -TraceExceptions:$QemuExceptionTrace
    } else {
        $qemuArguments = @(
            "-machine", "pc,usb=off",
            "-drive", "if=pflash,format=raw,readonly=on,file=$ovmfCodePath",
            "-drive", "file=fat:rw:$activeEspDirectory,format=raw,if=ide,index=0",
            "-m", "4096M",
            "-vga", "std",
            "-serial", "file:$serialPath",
            "-display", "none",
            "-no-reboot",
            "-no-shutdown"
        )
    }
    $qacQmpPort = $null
    if ($qacAcceptanceEnabled -or $qacRetainedOwnerEnabled) {
        $qacQmpPort = New-QacLoopbackQmpPort
        $qemuArguments += @('-qmp', "tcp:127.0.0.1:$qacQmpPort,server=on,wait=off")
    }
    if ($Phase28QOnly) {
        Write-Host ("P29I QEMU_ATTACH boot={0} qemu={1} drive0_backend=fat-rw-directory drive0_path={2} drive0_format=raw drive0_if=ide index=0" -f
            $runNumber, [IO.Path]::GetFullPath($qemu), [IO.Path]::GetFullPath($activeEspDirectory)) -ForegroundColor DarkCyan
    }

    $qacManagedRun = $qacAcceptanceEnabled -or $qacRetainedOwnerEnabled
    $process = $null
    $qacOwnedChild = $null
    if ($qacRetainedOwnerEnabled) {
        try {
            $qacOwnedChild = Start-QacOwnedQemuChild -ReservationId $script:qacPhase28QRetainedSessionId `
                -Retained $true -QemuExecutable $qemu -QemuArguments $qemuArguments -QmpPort $qacQmpPort
            $process = $qacOwnedChild.Process
        } catch {
            $script:qacRecoveryRequired = $true
            Write-P29JHostTrace $hostTracePath 'QAC RETAINED CHILD START FAILED' ("boot={0} reservation={1} error={2}" -f
                $runNumber, $script:qacPhase28QRetainedSessionId, $_.Exception.Message)
            throw
        }
    } else {
        $startInfo = New-Object System.Diagnostics.ProcessStartInfo
        if ($qacAcceptanceEnabled) {
            $startInfo.FileName = $qacCliResolved
            $startInfo.Arguments = New-QacManagedRunArgumentString -Project 'DeveloperStudio' -Mode acceptance `
                -QemuExecutable $qemu -QemuArguments $qemuArguments
        } else {
            $startInfo.FileName = $qemu
            $startInfo.Arguments = (($qemuArguments | ForEach-Object { Quote-ProcessArgument $_ }) -join " ")
        }
        $startInfo.UseShellExecute = $false
        $startInfo.CreateNoWindow = $true
        $startInfo.RedirectStandardOutput = $true
        $startInfo.RedirectStandardError = $true
    }

    $commandLine = if ($qacManagedRun) {
        '[QAC run: QEMU arguments redacted; argument_count={0}]' -f $qemuArguments.Count
    } else {
        '"{0}" {1}' -f [IO.Path]::GetFullPath($qemu), $startInfo.Arguments
    }
    if ($finalEspAudit -or $qacManagedRun) {
        Write-P29JHostTrace $hostTracePath 'P29J HOST 03 qemu_spawn_begin' ("boot={0} qemu={1} command_line={2}" -f
            $runNumber, [IO.Path]::GetFullPath($qemu), $commandLine)
    }

    $spawnSucceeded = $qacRetainedOwnerEnabled
    if (-not $qacRetainedOwnerEnabled) {
        $process = New-Object System.Diagnostics.Process
        $process.StartInfo = $startInfo
        try {
            $spawnSucceeded = $process.Start()
        } catch {
            if ($finalEspAudit) {
                Write-P29JHostTrace $hostTracePath 'P29J HOST 08 qemu_spawn_failed' ("boot={0} error={1}" -f $runNumber, $_.Exception.Message)
                Write-P29JHostTrace $hostTracePath 'P29J HOST 12 classification' 'QEMU_SPAWN_FAILED'
            }
            throw
        }
    }
    if (!$spawnSucceeded) {
        if ($finalEspAudit -or $qacManagedRun) {
            Write-P29JHostTrace $hostTracePath 'P29J HOST 08 qemu_spawn_failed' ("boot={0} error=Process.Start returned false" -f $runNumber)
            Write-P29JHostTrace $hostTracePath 'P29J HOST 12 classification' 'QEMU_SPAWN_FAILED'
        }
        throw "QEMU launcher did not start for boot $runNumber"
    }
    $qacState = @{
        ReservationId = ''
        ChildProcessId = $null
        ProcessIdentity = ''
        Pending = $false
        AdmissionRecorded = $false
        Granted = $false
        Launched = $false
        Released = $false
        RecoveryRequired = $false
        CoordinatorUnavailable = $false
        Cancelled = $false
        CancelRequested = $false
        CancelHandled = $false
        QueueCancellationConfirmed = $false
        CancelVerificationDeadline = $null
        AdmissionTimedOut = $false
        RuntimeTimedOut = $false
        ShutdownRequested = $false
        RegistrationUnverified = $false
        ShutdownRequestedAtUtc = $null
        GracefulDeadline = $null
        LastQmpAttemptAtUtc = $null
        QmpQuitSent = $false
        QmpFailure = ''
        RunStartedAtUtc = $null
        RunDeadline = $null
        QemuExited = $false
        QemuExitedAtUtc = $null
        QemuExitCode = $null
        ManagedSuccess = $false
        RequiredMarkerObserved = $false
        RequiredMarkerObservedAtUtc = $null
        RequiredMarkerObservedWithinDeadline = $false
        SerialReaderState = @{ Offset = [long]0; Carry = '' }
        DiagnosticCompletionObserved = $false
        DiagnosticReaderState = @{ Offset = [long]0; Carry = '' }
        SerialProbeIOExceptionCount = 0
        SerialBytesObserved = [long]0
        RetainedOwner = [bool]$qacRetainedOwnerEnabled
        ChildFinished = $false
    }
    if ($qacRetainedOwnerEnabled) {
        $qacState.ReservationId = $script:qacPhase28QRetainedSessionId
        $qacState.ChildProcessId = [int]$process.Id
        $qacState.ProcessIdentity = [string]$qacOwnedChild.ProcessIdentity
        $qacState.Pending = $false
        $qacState.AdmissionRecorded = $true
        $qacState.Granted = $true
        $qacState.Launched = $true
        $qacState.RunStartedAtUtc = [DateTime]::UtcNow
        $qacState.RunDeadline = $qacState.RunStartedAtUtc.AddSeconds($TimeoutSeconds)
    }
    $cancelHandler = $null
    if ($qacAcceptanceEnabled) {
        $stdoutBuffer = New-Object System.Text.StringBuilder
        $stderrBuffer = New-Object System.Text.StringBuilder
        $stdoutLine = $process.StandardOutput.ReadLineAsync()
        $stderrLine = $process.StandardError.ReadLineAsync()
        $stdoutFinished = $false
        $stderrFinished = $false
        $cancelHandler = Register-QacConsoleCancellation -State $qacState
        Write-Host "QAC: Waiting for coordinator admission for DeveloperStudio acceptance (boot $runNumber)." -ForegroundColor DarkCyan
        Write-P29JHostTrace $hostTracePath 'QAC REQUEST' ("boot={0} project=DeveloperStudio mode=acceptance wait_timeout_seconds={1} qac_cli_pid={2}" -f
            $runNumber, $QacAdmissionTimeoutSeconds, $process.Id)
    } elseif ($qacRetainedOwnerEnabled) {
        $stdoutTask = $process.StandardOutput.ReadToEndAsync()
        $stderrTask = $process.StandardError.ReadToEndAsync()
        $cancelHandler = Register-QacConsoleCancellation -State $qacState
        Write-Host ("QAC: retained acceptance owner {0} registered QEMU child {1} for boot {2}." -f
            $script:qacPhase28QRetainedSessionId, $process.Id, $runNumber) -ForegroundColor DarkCyan
        Write-P29JHostTrace $hostTracePath 'QAC RETAINED CHILD REGISTERED' ("boot={0} reservation={1} qemu_pid={2} process_identity={3}" -f
            $runNumber, $script:qacPhase28QRetainedSessionId, $process.Id, $qacState.ProcessIdentity)
    } else {
        $stdoutTask = $process.StandardOutput.ReadToEndAsync()
        $stderrTask = $process.StandardError.ReadToEndAsync()
    }
    if ($finalEspAudit -or $qacManagedRun) {
        Write-P29JHostTrace $hostTracePath 'P29J HOST 04 qemu_spawned' ("boot={0} pid={1} launch_utc={2} process_state=running" -f
            $runNumber, $(if ($qacAcceptanceEnabled) { 'qac_cli:' + $process.Id } else { $process.Id }), [DateTime]::UtcNow.ToString('o'))
        Write-P29JHostTrace $hostTracePath 'P29J HOST 06 serial_attached' ("boot={0} destination={1} backend=file expected_boot_disk={2} firmware={3}" -f
            $runNumber, [IO.Path]::GetFullPath($serialPath), $resolvedEspPath, [IO.Path]::GetFullPath($ovmfCodePath))
    }
    $deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
    $admissionDeadline = [DateTime]::UtcNow.AddSeconds($QacAdmissionTimeoutSeconds)
    $releaseVerificationDeadline = $null
    $aliveAtDeadline = $false
    $exitedBeforeHarnessStop = $false
    $harnessStopReason = 'none'
    $sawAlive = $false
    $sawSerialByte = $false
    $sawDebugconByte = $false
    $sawLoaderMarker = $false

    try {
        if ($qacAcceptanceEnabled -or $qacRetainedOwnerEnabled) {
            while ($true) {
                if ($qacAcceptanceEnabled) {
                    $stdoutResult = Receive-QacProcessOutputLine -PendingLine $stdoutLine -Reader $process.StandardOutput `
                        -Buffer $stdoutBuffer -QacState $qacState -StreamName 'stdout' -HostTracePath $hostTracePath -RunNumber $runNumber
                    $stdoutLine = $stdoutResult.PendingLine
                    $stdoutFinished = $stdoutResult.Finished
                    $stderrResult = Receive-QacProcessOutputLine -PendingLine $stderrLine -Reader $process.StandardError `
                        -Buffer $stderrBuffer -QacState $qacState -StreamName 'stderr' -HostTracePath $hostTracePath -RunNumber $runNumber
                    $stderrLine = $stderrResult.PendingLine
                    $stderrFinished = $stderrResult.Finished
                } else {
                    $stdoutFinished = $stdoutTask.IsCompleted
                    $stderrFinished = $stderrTask.IsCompleted
                    if ($process.HasExited -and -not $qacState.QemuExited) {
                        $qacState.QemuExited = $true
                        $qacState.QemuExitedAtUtc = [DateTime]::UtcNow
                        $qacState.QemuExitCode = $process.ExitCode
                    }
                    if ($process.HasExited -and -not $qacState.ChildFinished) {
                        $completion = Complete-QacOwnedQemuChild -ReservationId $script:qacPhase28QRetainedSessionId `
                            -Retained $true -Process $process
                        if ($completion.Confirmed) {
                            $qacState.ChildFinished = $true
                            Write-P29JHostTrace $hostTracePath 'QAC RETAINED CHILD FINISHED' ("boot={0} reservation={1} qemu_pid={2} session_state={3}" -f
                                $runNumber, $script:qacPhase28QRetainedSessionId, $process.Id, $completion.State)
                        } else {
                            $qacState.RecoveryRequired = $true
                            $script:qacRecoveryRequired = $true
                            Write-P29JHostTrace $hostTracePath 'QAC RECOVERY REQUIRED' ("boot={0} reservation={1} qemu_pid={2} reason=retained_child_finish_unverified" -f
                                $runNumber, $script:qacPhase28QRetainedSessionId, $process.Id)
                            break
                        }
                    }
                }

                if ($qacState.Launched -and $null -eq $qacState.RunDeadline) {
                    if ($null -eq $qacState.RunStartedAtUtc) { $qacState.RunStartedAtUtc = [DateTime]::UtcNow }
                    $qacState.RunDeadline = $qacState.RunStartedAtUtc.AddSeconds($TimeoutSeconds)
                    Write-P29JHostTrace $hostTracePath 'QAC QEMU RUNTIME START' ("boot={0} reservation={1} pid={2} started_utc={3} deadline_utc={4} timeout_seconds={5} process_identity={6} registration_unverified={7}" -f
                        $runNumber, $qacState.ReservationId, $qacState.ChildProcessId, $qacState.RunStartedAtUtc.ToString('o'),
                        $qacState.RunDeadline.ToString('o'), $TimeoutSeconds, $qacState.ProcessIdentity, [int]$qacState.RegistrationUnverified)
                }

                if ($qacState.Launched -and -not $qacState.RequiredMarkerObserved -and
                    (Test-Path -LiteralPath $serialPath)) {
                    try {
                        $qacRequiredMarker = Get-QacAcceptancePassMarker -Phase $qacAcceptancePhase
                        $qacSerialObservation = Read-QacSerialMarker -Path $serialPath -Marker $qacRequiredMarker `
                            -State $qacState.SerialReaderState
                        $qacState.SerialBytesObserved = $qacSerialObservation.TotalBytes
                        if ($qacSerialObservation.Found) {
                            $qacMarkerObservedAtUtc = [DateTime]::UtcNow
                            $qacState.RequiredMarkerObserved = $true
                            $qacState.RequiredMarkerObservedAtUtc = $qacMarkerObservedAtUtc
                            $qacMarkerWithinDeadline = Test-QacMarkerObservedWithinDeadline `
                                -ObservedAtUtc $qacMarkerObservedAtUtc -DeadlineUtc $qacState.RunDeadline
                            $qacMarkerBeforeChildExit = $null -eq $qacState.QemuExitedAtUtc -or
                                (Test-QacMarkerObservedBeforeChildExit -ObservedAtUtc $qacMarkerObservedAtUtc `
                                    -ChildExitAtUtc $qacState.QemuExitedAtUtc)
                            $qacState.RequiredMarkerObservedWithinDeadline = $qacMarkerWithinDeadline -and $qacMarkerBeforeChildExit
                            $qacElapsedMilliseconds = [Math]::Round(($qacMarkerObservedAtUtc - $qacState.RunStartedAtUtc).TotalMilliseconds, 1)
                            Write-P29JHostTrace $hostTracePath 'QAC PASS MARKER OBSERVED' ("boot={0} phase={1} observed_utc={2} elapsed_ms={3} within_deadline={4} before_child_exit={5} deadline_utc={6} child_exit_utc={7} serial_bytes={8} read_io_errors={9}" -f
                                $runNumber, $qacAcceptancePhase, $qacMarkerObservedAtUtc.ToString('o'),
                                $qacElapsedMilliseconds, [int]$qacMarkerWithinDeadline, [int]$qacMarkerBeforeChildExit,
                                $qacState.RunDeadline.ToString('o'), $(if ($qacState.QemuExitedAtUtc) { $qacState.QemuExitedAtUtc.ToString('o') } else { 'not-reported' }),
                                $qacState.SerialBytesObserved, $qacState.SerialProbeIOExceptionCount)
                        }
                        if ($qacAcceptancePhase -eq 'COMP4D' -and -not $qacState.DiagnosticCompletionObserved) {
                            $qacCompletionMarker = Get-QacAcceptanceCompletionMarker -Phase $qacAcceptancePhase
                            $qacCompletionObservation = Read-QacSerialMarker -Path $serialPath -Marker $qacCompletionMarker `
                                -State $qacState.DiagnosticReaderState
                            if ($qacCompletionObservation.Found) {
                                $qacState.DiagnosticCompletionObserved = $true
                                Write-P29JHostTrace $hostTracePath 'QAC DIAGNOSTIC COMPLETION MARKER OBSERVED' `
                                    ("boot={0} phase={1} marker={2} acceptance=0 serial_bytes={3}" -f
                                        $runNumber, $qacAcceptancePhase, $qacCompletionMarker,
                                        $qacCompletionObservation.TotalBytes)
                                if (-not $qacState.RequiredMarkerObservedWithinDeadline -and -not $qacState.ShutdownRequested) {
                                    $harnessStopReason = 'guest_diagnostic_complete'
                                    Request-QacGuestShutdown -QacState $qacState -QacProcess $process -QmpPort $qacQmpPort `
                                        -Reason $harnessStopReason -HostTracePath $hostTracePath -RunNumber $runNumber
                                }
                            }
                        }
                        if ($qacState.RequiredMarkerObservedWithinDeadline -and -not $qacState.ShutdownRequested) {
                            $harnessStopReason = 'required_marker_observed'
                            Request-QacGuestShutdown -QacState $qacState -QacProcess $process -QmpPort $qacQmpPort `
                                -Reason $harnessStopReason -HostTracePath $hostTracePath -RunNumber $runNumber
                        }
                    } catch [IO.IOException] {
                        $qacState.SerialProbeIOExceptionCount++
                        if ($qacState.SerialProbeIOExceptionCount -eq 1) {
                            Write-P29JHostTrace $hostTracePath 'QAC SERIAL READ DEFERRED' ("boot={0} error={1} offset={2}" -f
                                $runNumber, $_.Exception.GetType().Name, $qacState.SerialReaderState.Offset)
                        }
                    }
                }

                if ($qacState.CancelRequested -and -not $qacState.CancelHandled) {
                    if ($qacState.Launched) {
                        Request-QacGuestShutdown -QacState $qacState -QacProcess $process -QmpPort $qacQmpPort `
                            -Reason 'user cancellation' -HostTracePath $hostTracePath -RunNumber $runNumber
                        $harnessStopReason = 'cancelled'
                    } elseif ($qacState.ReservationId) {
                        $qacState.CancelHandled = $true
                        Write-Host "QAC: Cancelling queued acceptance request for boot $runNumber." -ForegroundColor DarkCyan
                        Write-P29JHostTrace $hostTracePath 'QAC QUEUE CANCEL REQUEST' ("boot={0} reservation={1}" -f $runNumber, $qacState.ReservationId)
                        $cancelResult = Invoke-QacCancelReservation -QacCliPath $qacCliResolved -ReservationId $qacState.ReservationId -TimeoutSeconds 10
                        $qacState.CancelVerificationDeadline = [DateTime]::UtcNow.AddSeconds(15)
                        if ($cancelResult.Output) {
                            try {
                                $cancelState = $cancelResult.Output | ConvertFrom-Json -ErrorAction Stop
                                if ($cancelState.state -eq 'Cancelled') { $qacState.QueueCancellationConfirmed = $true; $qacState.Cancelled = $true }
                                if ($cancelState.childProcessId) {
                                    $qacState.ChildProcessId = [int]$cancelState.childProcessId
                                    $qacState.ProcessIdentity = [string]$cancelState.processIdentity
                                    $qacState.Launched = $true
                                }
                            } catch { }
                        }
                        Write-P29JHostTrace $hostTracePath 'QAC QUEUE CANCEL RESULT' ("boot={0} reservation={1} exit_code={2} completed={3} cancelled_confirmed={4}" -f
                            $runNumber, $qacState.ReservationId, $cancelResult.ExitCode, [int]$cancelResult.Completed, [int]$qacState.QueueCancellationConfirmed)
                        if ($qacState.Launched) {
                            Request-QacGuestShutdown -QacState $qacState -QacProcess $process -QmpPort $qacQmpPort `
                                -Reason 'cancellation raced with admission' -HostTracePath $hostTracePath -RunNumber $runNumber
                            $harnessStopReason = 'cancelled'
                        }
                    }
                }

                if ($qacState.ShutdownRequested -and -not $qacState.QmpQuitSent -and -not $qacState.QemuExited -and
                    -not $process.HasExited -and $null -ne $qacState.GracefulDeadline -and
                    [DateTime]::UtcNow -lt $qacState.GracefulDeadline -and
                    ($null -eq $qacState.LastQmpAttemptAtUtc -or
                     ([DateTime]::UtcNow - $qacState.LastQmpAttemptAtUtc).TotalSeconds -ge 2)) {
                    Request-QacGuestShutdown -QacState $qacState -QacProcess $process -QmpPort $qacQmpPort `
                        -Reason 'retry graceful QMP connection' -HostTracePath $hostTracePath -RunNumber $runNumber
                }

                if ($qacState.CancelHandled -and -not $qacState.QueueCancellationConfirmed -and
                    -not $qacState.ChildProcessId -and $null -ne $qacState.CancelVerificationDeadline -and
                    [DateTime]::UtcNow -ge $qacState.CancelVerificationDeadline -and -not $process.HasExited) {
                    $qacState.RecoveryRequired = $true
                    $script:qacRecoveryRequired = $true
                    Write-Host "QAC: Queued cancellation could not be verified; leaving the QAC launcher and reservation intact." -ForegroundColor Red
                    Write-P29JHostTrace $hostTracePath 'QAC RECOVERY REQUIRED' ("boot={0} reservation={1} reason=queued_cancellation_unverified" -f
                        $runNumber, $qacState.ReservationId)
                    break
                }

                if (-not $qacState.Launched -and [DateTime]::UtcNow -ge $admissionDeadline -and -not $qacState.AdmissionTimedOut) {
                    $qacState.AdmissionTimedOut = $true
                    $aliveAtDeadline = $true
                    $harnessStopReason = 'admission_timeout'
                    $qacState.CancelRequested = $true
                    Write-Host "QAC: Admission timed out after $QacAdmissionTimeoutSeconds seconds; cancelling the queued request." -ForegroundColor Yellow
                    Write-P29JHostTrace $hostTracePath 'QAC ADMISSION TIMEOUT' ("boot={0} reservation={1} timeout_seconds={2}" -f
                        $runNumber, $qacState.ReservationId, $QacAdmissionTimeoutSeconds)
                    continue
                }

                if ($qacState.Launched -and $null -ne $qacState.RunDeadline -and
                    [DateTime]::UtcNow -ge $qacState.RunDeadline -and -not $qacState.ShutdownRequested) {
                    $aliveAtDeadline = $true
                    $qacState.RuntimeTimedOut = $true
                    $harnessStopReason = 'timeout'
                    Write-P29JHostTrace $hostTracePath 'QAC RUNTIME DEADLINE' ("boot={0} observed_utc={1} elapsed_ms={2} timeout_seconds={3} qemu_pid={4} serial_bytes={5} serial_read_io_errors={6} marker_observed={7} marker_observed_utc={8}" -f
                        $runNumber, [DateTime]::UtcNow.ToString('o'), [Math]::Round(([DateTime]::UtcNow - $qacState.RunStartedAtUtc).TotalMilliseconds, 1),
                        $TimeoutSeconds, $qacState.ChildProcessId, $qacState.SerialBytesObserved, $qacState.SerialProbeIOExceptionCount,
                        [int]$qacState.RequiredMarkerObserved, $(if ($qacState.RequiredMarkerObservedAtUtc) { $qacState.RequiredMarkerObservedAtUtc.ToString('o') } else { 'not-observed' }))
                    Request-QacGuestShutdown -QacState $qacState -QacProcess $process -QmpPort $qacQmpPort `
                        -Reason 'QEMU runtime timeout' -HostTracePath $hostTracePath -RunNumber $runNumber
                }

                if ($qacState.ShutdownRequested -and -not $qacState.QemuExited -and
                    [DateTime]::UtcNow -ge $qacState.GracefulDeadline -and -not $process.HasExited) {
                    $qacState.RecoveryRequired = $true
                    $script:qacRecoveryRequired = $true
                    Write-Host "QAC: QEMU exit is unverified after graceful shutdown; leaving the managed process and reservation intact." -ForegroundColor Red
                    Write-P29JHostTrace $hostTracePath 'QAC RECOVERY REQUIRED' ("boot={0} reservation={1} pid={2} reason=graceful_shutdown_unverified" -f
                        $runNumber, $qacState.ReservationId, $qacState.ChildProcessId)
                    break
                }

                $childCompletionPending = if ($qacRetainedOwnerEnabled) { -not $qacState.ChildFinished } else { -not $qacState.Released }
                if ($process.HasExited -and $null -eq $releaseVerificationDeadline -and $qacState.Launched -and $childCompletionPending) {
                    $releaseVerificationDeadline = [DateTime]::UtcNow.AddSeconds(30)
                }
                if ($process.HasExited -and $qacState.Launched -and $childCompletionPending -and
                    $null -ne $releaseVerificationDeadline -and [DateTime]::UtcNow -ge $releaseVerificationDeadline) {
                    $qacState.RecoveryRequired = $true
                    $script:qacRecoveryRequired = $true
                    Write-Host "QAC: Coordinator release was not verified; preserving recovery state and evidence." -ForegroundColor Red
                    Write-P29JHostTrace $hostTracePath 'QAC RECOVERY REQUIRED' ("boot={0} reservation={1} pid={2} reason=release_verification_timeout" -f
                        $runNumber, $qacState.ReservationId, $qacState.ChildProcessId)
                    break
                }

                $childCompletionConfirmed = if ($qacRetainedOwnerEnabled) { $qacState.ChildFinished } else { $qacState.Released }
                if ($process.HasExited -and $stdoutFinished -and $stderrFinished -and $childCompletionConfirmed) { break }
                Start-Sleep -Milliseconds 125
            }

            if (-not $qacState.RecoveryRequired -and $process.HasExited) {
                $process.WaitForExit()
            }
            if ($qacAcceptanceEnabled) {
                $stdout = $stdoutBuffer.ToString()
                $stderr = $stderrBuffer.ToString()
            } else {
                $stdout = $stdoutTask.GetAwaiter().GetResult()
                $stderr = $stderrTask.GetAwaiter().GetResult()
            }
            if ($process.HasExited) {
                $qacCliExitCode = if ($qacAcceptanceEnabled) { $process.ExitCode } else { $null }
                $exitedBeforeHarnessStop = $harnessStopReason -eq 'none'
            } else {
                $qacCliExitCode = $null
                $script:qacRecoveryRequired = $true
            }
            $qemuExitCode = $qacState.QemuExitCode
            $qacMarkerEligible = $qacState.RequiredMarkerObservedWithinDeadline -and
                $null -ne $qacState.RequiredMarkerObservedAtUtc -and $null -ne $qacState.QemuExitedAtUtc -and
                (Test-QacMarkerObservedBeforeChildExit -ObservedAtUtc $qacState.RequiredMarkerObservedAtUtc `
                    -ChildExitAtUtc $qacState.QemuExitedAtUtc)
            if ($qacRetainedOwnerEnabled) {
                $qacState.ManagedSuccess = ($null -ne $qemuExitCode -and $qemuExitCode -eq 0 -and $qacState.ChildFinished -and
                    $qacMarkerEligible -and -not $qacState.RuntimeTimedOut -and -not $qacState.CancelRequested -and -not $qacState.RecoveryRequired)
            } else {
                $qacState.ManagedSuccess = ($null -ne $qacCliExitCode -and $null -ne $qemuExitCode -and
                    (Test-QacManagedAcceptanceSuccess -CliExitCode $qacCliExitCode -QemuExitCode $qemuExitCode -ReservationReleased $qacState.Released `
                        -MarkerObservedWithinDeadline $qacMarkerEligible -AdmissionTimedOut $qacState.AdmissionTimedOut `
                        -RunTimedOut $qacState.RuntimeTimedOut -CancellationRequested $qacState.CancelRequested `
                        -RecoveryRequired $qacState.RecoveryRequired -CoordinatorUnavailable $qacState.CoordinatorUnavailable) -and
                    -not $qacState.AdmissionTimedOut)
            }
            Write-P29JHostTrace $hostTracePath 'QAC RESULT' ("boot={0} reservation={1} qac_cli_exit_code={2} qemu_pid={3} qemu_exit_code={4} released={5} cancelled={6} admission_timeout={7} runtime_timeout={8} recovery_required={9} managed_success={10}" -f
                $runNumber, $qacState.ReservationId, $qacCliExitCode, $qacState.ChildProcessId, $qemuExitCode,
                [int]$qacState.Released, [int]$qacState.CancelRequested, [int]$qacState.AdmissionTimedOut, [int]$qacState.RuntimeTimedOut,
                [int]$qacState.RecoveryRequired, [int]$qacState.ManagedSuccess)
        } else {
        while (!$process.HasExited -and [DateTime]::UtcNow -lt $deadline) {
            Start-Sleep -Milliseconds 250
            if (!$process.HasExited -and !$sawAlive) {
                $sawAlive = $true
                if ($finalEspAudit) {
                    Write-P29JHostTrace $hostTracePath 'P29J HOST 05 process_alive' ("boot={0} pid={1}" -f $runNumber, $process.Id)
                }
            }
            if (!$sawSerialByte -and (Test-Path -LiteralPath $serialPath)) {
                $serialLength = (Get-Item -LiteralPath $serialPath).Length
                if ($serialLength -gt 0) {
                    $sawSerialByte = $true
                    if ($finalEspAudit) {
                        Write-P29JHostTrace $hostTracePath 'P29J HOST 07 first_serial_byte' ("boot={0} bytes={1} destination={2}" -f
                            $runNumber, $serialLength, [IO.Path]::GetFullPath($serialPath))
                    }
                }
            }
            if ($finalEspAudit -and !$sawDebugconByte -and (Test-Path -LiteralPath $debugconPath)) {
                $debugconLength = (Get-Item -LiteralPath $debugconPath).Length
                if ($debugconLength -gt 0) {
                    $sawDebugconByte = $true
                    Write-P29JHostTrace $hostTracePath 'P29J HOST 09 first_debugcon_byte' ("boot={0} bytes={1} destination={2}" -f
                        $runNumber, $debugconLength, [IO.Path]::GetFullPath($debugconPath))
                }
            }
            if ((Test-Path -LiteralPath $serialPath) -or ($finalEspAudit -and (Test-Path -LiteralPath $debugconPath))) {
                try {
                    $serialProbe = if (Test-Path -LiteralPath $serialPath) { Get-Content -LiteralPath $serialPath -Raw -ErrorAction Stop } else { '' }
                    $debugconProbe = if (Test-Path -LiteralPath $debugconPath) { Get-Content -LiteralPath $debugconPath -Raw -ErrorAction Stop } else { '' }
                    if ($finalEspAudit -and !$sawLoaderMarker -and (Get-P29JLoaderMarkerObserved -SerialText $serialProbe -DebugconText $debugconProbe)) {
                        $sawLoaderMarker = $true
                        Write-P29JHostTrace $hostTracePath 'P29J HOST 08 guest_loader_marker' ("boot={0} marker=uefi_loader_entry" -f $runNumber)
                    }
                    $phase29lOwnerMismatch = if ($Phase29LOwnershipGate) {
                        Find-Phase29LOwnerMismatch -SerialText $serialProbe
                    } else { $null }
                    $phase29lOwnerMismatchObserved = $null -ne $phase29lOwnerMismatch
                    if ($serialProbe -and (($Phase29EManifestOnly -and
                            $serialProbe.Contains("DEVELOPER_STUDIO_PHASE28V_EVENT_DEBUG_START_REQUEST_ISSUED")) -or
                        $phase29lOwnerMismatchObserved -or
                        ($Phase29FDebugStartOnly -and -not $Phase29GBeginDebugReturnOnly -and
                            ($serialProbe.Contains("DEVELOPER_STUDIO_PHASE28Q_RUNNING_PASS") -or
                             $serialProbe.Contains("DEVELOPER_STUDIO_PHASE28Q_FAILURE"))) -or
                        ($Phase29ISentinelOnly -and
                            (($serialProbe -match 'DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_REQUEST_ACCEPTED .*state=load_started') -or
                             ($serialProbe -match 'DEVELOPER_STUDIO_PHASE29I_SENTINEL_(FS_NOT_READY|FILE_NOT_FOUND|LOOKUP_ERROR|PATH_NORMALIZATION_ERROR)'))) -or
                        ($Phase29GBeginDebugReturnOnly -and
                            (($serialProbe.Contains("DEVELOPER_STUDIO_PHASE29D_STARTUP_SENTINEL_DECISION") -and
                              ($serialProbe -match 'DEVELOPER_STUDIO_PHASE29D_STARTUP_SENTINEL_DECISION .*fixture=absent' -or
                               $serialProbe -match 'DEVELOPER_STUDIO_PHASE29I_SENTINEL_LOOKUP_ERROR')) -or
                             $serialProbe.Contains("DEVELOPER_STUDIO_PHASE29A_STOP_MAPPING_PASS") -or
                             $serialProbe.Contains("DEVELOPER_STUDIO_PHASE29A_STOP_MAPPING_FAIL") -or
                             $serialProbe.Contains("DEVELOPER_STUDIO_PHASE28Q_FAILURE"))) -or
                        ($Phase29COnly -and -not $Phase29EManifestOnly -and
                            $serialProbe.Contains("P28Z APP 05 project_open_return")) -or
                        ($Phase28QOnly -and
                            $serialProbe.Contains("DEVELOPER_STUDIO_PHASE28Q_PASS")) -or
                        (-not $Phase28QOnly -and
                            $serialProbe.Contains("[KERNEL] Entering main loop (waiting for input)...")))) {
                        $harnessStopReason = if ($phase29lOwnerMismatchObserved) { 'phase29l_ownership_failure' } else { 'required_marker_observed' }
                        $process.Kill()
                        break
                    }
                } catch [System.IO.IOException] {
                    # QEMU may hold the serial file during a flush; the next
                    # poll will retry without affecting the proof result.
                }
            }
        }
        $aliveAtDeadline = !$process.HasExited -and [DateTime]::UtcNow -ge $deadline
        $exitedBeforeHarnessStop = $process.HasExited -and $harnessStopReason -eq 'none'
        if (!$process.HasExited) {
            Start-Sleep -Milliseconds 750
            if (!$process.HasExited) {
                if ($harnessStopReason -eq 'none') { $harnessStopReason = 'timeout' }
                $process.Kill()
            }
        }
        $process.WaitForExit()
        $stdout = $stdoutTask.GetAwaiter().GetResult()
        $stderr = $stderrTask.GetAwaiter().GetResult()
        }
        # QEMU can close its serial file handle slightly after WaitForExit;
        # allow the final guest flush to become visible before auditing it.
        Start-Sleep -Milliseconds 1000
        $serial = Read-SerialText $serialPath
        $debugcon = Read-SerialText $debugconPath
        $qemuDebug = Read-SerialText $qemuDebugPath
        if (($qacAcceptanceEnabled -or $qacRetainedOwnerEnabled) -and -not $qacState.RequiredMarkerObserved) {
            $qacFinalMarker = Get-QacAcceptancePassMarker -Phase $qacAcceptancePhase
            if ($serial.Contains($qacFinalMarker)) {
                Write-P29JHostTrace $hostTracePath 'QAC PASS MARKER FINAL-ONLY' ("boot={0} phase={1} inspected_utc={2} qemu_exit_utc={3} runtime_timeout={4} serial_bytes={5} read_io_errors={6} acceptance=0" -f
                    $runNumber, $qacAcceptancePhase, [DateTime]::UtcNow.ToString('o'),
                    $(if ($qacState.QemuExitedAtUtc) { $qacState.QemuExitedAtUtc.ToString('o') } else { 'not-reported' }),
                    [int]$qacState.RuntimeTimedOut, $qacState.SerialReaderState.Offset, $qacState.SerialProbeIOExceptionCount)
            }
        }
        [System.IO.File]::WriteAllText($stdoutPath, $stdout)
        [System.IO.File]::WriteAllText($stderrPath, $stderr)
        if (-not $qacAcceptanceEnabled) {
            $qemuExitCode = $null
            if ($process.HasExited) { $qemuExitCode = $process.ExitCode }
        }
        $serialBytes = if (Test-Path -LiteralPath $serialPath) { (Get-Item -LiteralPath $serialPath).Length } else { 0 }
        $debugconBytes = if (Test-Path -LiteralPath $debugconPath) { (Get-Item -LiteralPath $debugconPath).Length } else { 0 }
        $cpuResetCount = [regex]::Matches($qemuDebug, '(?m)^CPU Reset').Count
        if ($finalEspAudit) {
            $stdoutTaskDrained = if ($qacAcceptanceEnabled) { [bool]$stdoutFinished } else { [bool]$stdoutTask.IsCompleted }
            $stderrTaskDrained = if ($qacAcceptanceEnabled) { [bool]$stderrFinished } else { [bool]$stderrTask.IsCompleted }
            Write-P29JHostTrace $hostTracePath 'P29J HOST 10 process_result' ("boot={0} pid={1} alive_at_timeout={2} exited_before_harness_stop={3} harness_stop={4} exit_code={5} process_reaped={6} stdout_task_drained={7} stderr_task_drained={8} reset_records={9}" -f
                $runNumber, $process.Id, [int]$aliveAtDeadline, [int]$exitedBeforeHarnessStop, $harnessStopReason, $qemuExitCode,
                [int]$process.HasExited, [int]$stdoutTaskDrained, [int]$stderrTaskDrained, $cpuResetCount)
            Write-P29JHostTrace $hostTracePath 'P29J HOST 11 captured_evidence' ("boot={0} serial_exists={1} serial_bytes={2} stdout_bytes={3} stderr_bytes={4} debugcon_exists={5} debugcon_bytes={6} qemu_debug_exists={7}" -f
                $runNumber, [int](Test-Path -LiteralPath $serialPath), $serialBytes,
                [Text.Encoding]::UTF8.GetByteCount($stdout), [Text.Encoding]::UTF8.GetByteCount($stderr),
                [int](Test-Path -LiteralPath $debugconPath), $debugconBytes, [int](Test-Path -LiteralPath $qemuDebugPath))
            $classification = Get-P29JBootClassification -SpawnSucceeded $spawnSucceeded -AliveAtDeadline $aliveAtDeadline `
                -ExitedBeforeHarnessStop $exitedBeforeHarnessStop -ExitCode $(if ($null -ne $qemuExitCode) { $qemuExitCode } else { 0 }) `
                -SerialText $serial -DebugconText $debugcon -CpuResetCount $cpuResetCount
            Write-P29JHostTrace $hostTracePath 'P29J HOST 12 classification' ("boot={0} code={1}" -f $runNumber, $classification)
        }

        $requiredMarkers = @(
            "Compiler: Phase 27B smoke PASS",
            "phase27c_compile42=PASS",
            "phase27c_execute42=PASS",
            "phase27c_compile41=PASS",
            "phase27c_execute41=PASS",
            "phase27c_repeat_execution=PASS",
            "phase27c_invalid_elf=PASS",
            "phase27c_alternate_build_run=PASS",
            "phase27c_kernel_survival=PASS",
            "phase27c=PASS",
            "ELF Loader: Phase 27C smoke PASS",
            "NativeElf host log: Hello from guideXOS!",
            "NativeElf host log: Developer Studio native build works!",
            "phase27d_dedicated_stack=PASS",
            "phase27d_app_context=PASS",
            "phase27d_host_log=PASS",
            "phase27d_source_driven_host_call=PASS",
            "phase27d_return_value=PASS",
            "phase27d_repeat_lifecycle=PASS",
            "phase27d_host_call_validation=PASS",
            "phase27d_kernel_survival=PASS",
            "phase27d=PASS",
            "ELF Loader: Phase 27D smoke PASS"
        )
        if ($Phase27VOnly -or $Phase27WOnly -or $Phase27XOnly -or $Phase27YOnly -or $Phase27ZOnly -or $Phase28AOnly -or $Phase28BOnly -or $Phase28COnly -or $Phase28DOnly -or $Phase28EOnly -or $Phase28FOnly -or $Phase28GOnly -or $Phase28HOnly -or $Phase28IOnly -or $Phase28JOnly -or $Phase28KOnly -or $Phase28LOnly -or $Phase28MOnly -or $Phase28NOnly -or $Phase28OOnly -or $Phase28POnly -or $Phase28QOnly) { $requiredMarkers = @() }
        if ($Phase27E -or $Phase27F) {
            $requiredMarkers += @(
                "phase27e_build_backend=PASS",
                "phase27e_ide_build=PASS",
                "phase27e_source_edit_build=PASS",
                "phase27e_ide_diagnostics=PASS",
                "phase27e_rebuild_after_failure=PASS",
                "phase27e_kernel_survival=PASS",
                "phase27e=PASS",
                "phase27e_app_launch=PASS",
                "ELF Loader: Phase 27E smoke PASS"
            )
        }
        if ($Phase27F) {
            $phase27fRequiredMarkers = @(
                "phase27f_run_backend=PASS",
                "phase27f_ide_run=PASS",
                "phase27f_source_edit_run=PASS",
                "phase27f_build_failure_blocks_run=PASS",
                "phase27f_recovery=PASS",
                "phase27f_run_recovery=PASS",
                "phase27f_repeat=PASS",
                "phase27f_repeat_run=PASS",
                "phase27f_exit_code=PASS",
                "phase27f_artifact_identity=PASS",
                "phase27f_kernel_survival=PASS",
                "phase27f=PASS",
                "phase27f_app_launch=PASS",
                "ELF Loader: Phase 27F smoke PASS"
            )
            $runContractHeader = Join-Path $root 'sdk/include/guidexos/development_run.h'
            $runOutputCapability = $false
            if (Test-Path -LiteralPath $runContractHeader -PathType Leaf) {
                $runOutputCapability = [bool](Select-String -LiteralPath $runContractHeader `
                    -Pattern 'GX_DEVELOPMENT_RUN_CAP_OUTPUT_CAPTURE' -Quiet)
            }
            if ($runOutputCapability) {
                $phase27fRequiredMarkers += 'phase27f_output_isolation=PASS'
            } else {
                $phase27fRequiredMarkers += 'phase27f_output_capture=UNSUPPORTED_LEGACY_SDK'
            }
            $requiredMarkers += $phase27fRequiredMarkers
        }
        if ($Phase27G) {
            $requiredMarkers += @(
                "phase27g_expression=PASS",
                "phase27g_locals=PASS",
                "phase27g_assignment=PASS",
                "phase27g_precedence=PASS",
                "phase27g_unary=PASS",
                "phase27g_multiple_host_calls=PASS",
                "phase27g_ide_program=PASS",
                "phase27g_source_edit=PASS",
                "phase27g_unknown_identifier=PASS",
                "phase27g_duplicate_local=PASS",
                "phase27g_failure_recovery=PASS",
                "phase27g_deterministic=PASS",
                "phase27g_kernel_survival=PASS",
                "phase27g=PASS",
                "ELF Loader: Phase 27G bootstrap language smoke PASS"
            )
        }
        if ($Phase27H) {
            $requiredMarkers += @(
                "phase27h_equality=PASS",
                "phase27h_comparisons=PASS",
                "phase27h_if=PASS",
                "phase27h_branch_suppression=PASS",
                "phase27h_if_else=PASS",
                "phase27h_else_branch=PASS",
                "phase27h_nested_if=PASS",
                "phase27h_truthiness=PASS",
                "phase27h_branch_assignment=PASS",
                "phase27h_missing_return=PASS",
                "phase27h_invalid_condition=PASS",
                "phase27h_artifact=PASS",
                "phase27h_ide_program=PASS",
                "phase27h_source_edit=PASS",
                "phase27h_failure_recovery=PASS",
                "phase27h_deterministic=PASS",
                "phase27h_kernel_survival=PASS",
                "phase27h=PASS",
                "ELF Loader: Phase 27H bootstrap language smoke PASS"
            )
        }
        if ($Phase27I) {
            $requiredMarkers += @(
                "phase27i_and_truth_table=PASS",
                "phase27i_or_truth_table=PASS",
                "phase27i_canonical_boolean=PASS",
                "phase27i_precedence=PASS",
                "phase27i_and_if=PASS",
                "phase27i_or_if=PASS",
                "phase27i_mixed_logical=PASS",
                "phase27i_nested_logical=PASS",
                "phase27i_logical_assignment=PASS",
                "phase27i_ide_program=PASS",
                "phase27i_source_edit=PASS",
                "phase27i_short_circuit_and=PASS",
                "phase27i_short_circuit_or=PASS",
                "phase27i_invalid_logical=PASS",
                "phase27i_single_operator_rejection=PASS",
                "phase27i_failure_recovery=PASS",
                "phase27i_deterministic=PASS",
                "phase27i_kernel_survival=PASS",
                "phase27i=PASS",
                "ELF Loader: Phase 27I short-circuit logical-operator smoke PASS"
            )
        }
        if ($Phase27J) {
            $requiredMarkers += @(
                "phase27j_basic_while=PASS",
                "phase27j_sum_loop=PASS",
                "phase27j_zero_iteration=PASS",
                "phase27j_condition_reevaluation=PASS",
                "phase27j_logical_condition=PASS",
                "phase27j_if_inside_while=PASS",
                "phase27j_while_inside_if=PASS",
                "phase27j_nested_while=PASS",
                "phase27j_loop_body_declaration=PASS",
                "phase27j_loop_host_calls=PASS",
                "phase27j_runtime_state=PASS",
                "phase27j_return_inside_loop=PASS",
                "phase27j_missing_return=PASS",
                "phase27j_ide_program=PASS",
                "phase27j_source_edit=PASS",
                "phase27j_invalid_while=PASS",
                "phase27j_failure_recovery=PASS",
                "phase27j_backward_branch=PASS",
                "phase27j_deterministic=PASS",
                "phase27j_kernel_survival=PASS",
                "phase27j=PASS",
                "ELF Loader: Phase 27J while-loop smoke PASS"
            )
        }
        if ($Phase27K) {
            $requiredMarkers += @(
                "phase27k_break_basic=PASS",
                "phase27k_continue_basic=PASS",
                "phase27k_break_inside_if=PASS",
                "phase27k_continue_inside_if=PASS",
                "phase27k_break_continue=PASS",
                "phase27k_continue_skips_tail=PASS",
                "phase27k_break_skips_tail=PASS",
                "phase27k_nested_break=PASS",
                "phase27k_nested_continue=PASS",
                "phase27k_continue_host_calls=PASS",
                "phase27k_break_host_calls=PASS",
                "phase27k_break_target=PASS",
                "phase27k_continue_target=PASS",
                "phase27k_innermost_targeting=PASS",
                "phase27k_break_outside_loop=PASS",
                "phase27k_continue_outside_loop=PASS",
                "phase27k_invalid_syntax=PASS",
                "phase27k_loop_stack_reset=PASS",
                "phase27k_ide_program=PASS",
                "phase27k_source_edit=PASS",
                "phase27k_failure_recovery=PASS",
                "phase27k_deterministic=PASS",
                "phase27k_kernel_survival=PASS",
                "phase27k=PASS",
                "ELF Loader: Phase 27K break/continue smoke PASS"
            )
        }
        if ($Phase27L) {
            $requiredMarkers += @(
                "phase27l_zero_arg_function=PASS",
                "phase27l_one_arg_function=PASS",
                "phase27l_multi_arg_function=PASS",
                "phase27l_four_arg_function=PASS",
                "phase27l_nested_calls=PASS",
                "phase27l_call_expression=PASS",
                "phase27l_call_condition=PASS",
                "phase27l_function_with_loop=PASS",
                "phase27l_function_with_if=PASS",
                "phase27l_function_loop_control=PASS",
                "phase27l_forward_call=PASS",
                "phase27l_backward_call=PASS",
                "phase27l_call_opcode=PASS",
                "phase27l_local_isolation=PASS",
                "phase27l_parameter_isolation=PASS",
                "phase27l_function_missing_return=PASS",
                "phase27l_duplicate_parameter=PASS",
                "phase27l_duplicate_function=PASS",
                "phase27l_parameter_limit=PASS",
                "phase27l_argument_count=PASS",
                "phase27l_unknown_function=PASS",
                "phase27l_recursion_accepted=PASS",
                "phase27l_gx_main_entry=PASS",
                "phase27l_host_integration=PASS",
                "phase27l_ide_program=PASS",
                "phase27l_source_edit=PASS",
                "phase27l_failure_recovery=PASS",
                "phase27l_deterministic=PASS",
                "phase27l_kernel_survival=PASS",
                "phase27l=PASS",
                "ELF Loader: Phase 27L user functions smoke PASS"
            )
        }
        if ($Phase27M) {
            $requiredMarkers += @(
                "phase27m_recursion_policy_migrated=PASS",
                "phase27m_direct_recursion=PASS",
                "phase27m_recursive_local_isolation=PASS",
                "phase27m_recursive_parameter_isolation=PASS",
                "phase27m_mutual_recursion=PASS",
                "phase27m_mutual_recursion_rel32=PASS",
                "phase27m_mutual_rel32=PASS",
                "phase27m_recursive_control_flow=PASS",
                "phase27m_recursion_with_loop=PASS",
                "phase27m_recursive_nested_calls=PASS",
                "phase27m_recursive_call_expression=PASS",
                "phase27m_stack_accounting=PASS",
                "Compiler: stack_policy frame_bytes=576 transient_bytes=128 activation_bytes=760 max_depth=75 reserve_bytes=8192",
                "phase27m_call_guard_opcode=PASS",
                "phase27m_recursive_call_opcode=PASS",
                "phase27m_recursive_rel32=PASS",
                "phase27m_no_unbounded_unroll=PASS",
                "phase27m_no_recursion_unrolling=PASS",
                "phase27m_deterministic=PASS",
                "phase27m_depth_boundary=PASS",
                "phase27m_depth_exhaustion_safe=PASS",
                "phase27m_runtime_failure=PASS",
                "phase27m_propagation=PASS",
                "phase27m_diagnostic=PASS",
                "phase27m_depth_diagnostic=PASS",
                "phase27m_runtime_recovery=PASS",
                "phase27m_stack_recovery=PASS",
                "phase27m_repeat_recursion=PASS",
                "phase27m_artifact_evidence=PASS",
                "phase27m_ide_program=PASS",
                "phase27m_host_integration=PASS",
                "phase27m_source_edit=PASS",
                "phase27m_ide_depth_failure=PASS",
                "phase27m_ide_recovery=PASS",
                "phase27m_stack_bounds=PASS",
                "phase27m_kernel_survival=PASS",
                "phase27m_repeated_runs=PASS",
                "phase27m=PASS",
                "ELF Loader: Phase 27M recursion-safe call-stack hardening smoke PASS"
            )
        }
        if ($Phase27N) {
            $requiredMarkers += @(
                "phase27n_run_backend=PASS",
                "phase27n_project_open=PASS",
                "phase27n_source_enumeration=PASS",
                "phase27n_multi_file_documents=PASS",
                "phase27n_multi_file_compile=PASS",
                "phase27n_internal_link=PASS",
                "phase27n_execute_initial=PASS",
                "phase27n_source_edit=PASS",
                "phase27n_artifact_changed=PASS",
                "phase27n_source_failure=PASS",
                "phase27n_diagnostic_source=PASS",
                "phase27n_no_artifact_on_failure=PASS",
                "phase27n_undefined_external=PASS",
                "phase27n_arity_mismatch=PASS",
                "phase27n_duplicate_definition=PASS",
                "phase27n_translation_unit_isolation=PASS",
                "phase27n_cross_file_call=PASS",
                "phase27n_cross_file_arguments=PASS",
                "phase27n_three_file_calls=PASS",
                "phase27n_cross_file_control_flow=PASS",
                "phase27n_cross_file_recursion=PASS",
                "phase27n_cross_file_mutual_recursion=PASS",
                "phase27n_recursive_call_guard=PASS",
                "phase27n_cross_file_call_guard=PASS",
                "phase27n_cross_file_depth_guard=PASS",
                "phase27n_signature_mismatch=PASS",
                "phase27n_undefined_symbol=PASS",
                "phase27n_prototype_arity=PASS",
                "phase27n_missing_entry=PASS",
                "phase27n_duplicate_entry=PASS",
                "phase27n_linked_entry=PASS",
                "phase27n_artifact_evidence=PASS",
                "phase27n_link_failure_blocks_run=PASS",
                "phase27n_multifile_diagnostics=PASS",
                "phase27n_compile_recovery=PASS",
                "phase27n_link_recovery=PASS",
                "phase27n_ide_multifile=PASS",
                "phase27n_cross_file_edit=PASS",
                "phase27n_ide_compile_diagnostic=PASS",
                "phase27n_ide_link_diagnostic=PASS",
                "phase27n_single_file_regression=PASS",
                "phase27n_recursion_guard_regression=PASS",
                "phase27n_linked_call_opcode=PASS",
                "phase27n_no_source_concatenation=PASS",
                "phase27n_deterministic_link=PASS",
                "phase27n_order_independent_determinism=PASS",
                "phase27n_linker_reset=PASS",
                "phase27n_recovery=PASS",
                "phase27n_deterministic=PASS",
                "phase27n_app_launch=PASS",
                "phase27n_kernel_survival=PASS",
                "phase27n=PASS",
                "ELF Loader: Phase 27N smoke PASS"
            )
        }
        if ($Phase27O) {
            $requiredMarkers += @(
                "phase27o_run_backend=PASS",
                "phase27o_project_open=PASS",
                "phase27o_source_enumeration=PASS",
                "phase27o_multi_file_documents=PASS",
                "phase27o_app_launch=PASS",
                "phase27o_artifact_evidence=PASS",
                "phase27o_ide_globals=PASS",
                "phase27o_global_source_edit=PASS",
                "phase27o_global_read=PASS",
                "phase27o_global_write=PASS",
                "phase27o_zero_initialized_global=PASS",
                "phase27o_initialized_global=PASS",
                "phase27o_runtime_global_store=PASS",
                "phase27o_cross_file_global_read=PASS",
                "phase27o_cross_file_global_write=PASS",
                "phase27o_cross_file_function_global=PASS",
                "phase27o_shared_global_state=PASS",
                "phase27o_global_loop_state=PASS",
                "phase27o_global_condition=PASS",
                "phase27o_global_recursion=PASS",
                "phase27o_global_depth_failure_recovery=PASS",
                "phase27o_global_reinitialization=PASS",
                "phase27o_invalid_initializer=PASS",
                "phase27o_duplicate_global=PASS",
                "phase27o_undefined_global=PASS",
                "phase27o_symbol_kind_conflict=PASS",
                "phase27o_local_shadows_global=PASS",
                "phase27o_global_relocation=PASS",
                "phase27o_global_address=PASS",
                "phase27o_rw_data_segment=PASS",
                "phase27o_rx_code_segment=PASS",
                "phase27o_no_rwx_segment=PASS",
                "phase27o_segment_permissions=PASS",
                "phase27o_rodata_regression=PASS",
                "phase27o_ide_undefined_global=PASS",
                "phase27o_ide_duplicate_global=PASS",
                "phase27o_compile_recovery=PASS",
                "phase27o_link_recovery=PASS",
                "phase27o_failure_blocks_run=PASS",
                "phase27o_post_failure_global_reset=PASS",
                "phase27o_linker_data_reset=PASS",
                "phase27o_single_file_regression=PASS",
                "phase27o_function_link_regression=PASS",
                "phase27o_data_deterministic=PASS",
                "phase27o_data_order_independent=PASS",
                "phase27o_kernel_survival=PASS",
                "phase27o=PASS",
                "ELF Loader: Phase 27O cross-file global data smoke PASS"
            )
        }
        if ($Phase27P) {
            $requiredMarkers += @(
                "phase27p_object_format=PASS",
                "phase27p_persistent_objects=PASS",
                "phase27p_reopen=PASS",
                "phase27p_noop_build=PASS",
                "phase27p_single_source_edit=PASS",
                "phase27p_global_initializer=PASS",
                "phase27p_source_restore=PASS",
                "phase27p_restore=PASS",
                "phase27p_stale_symbol=PASS",
                "phase27p_failed_build_preserves=PASS",
                "phase27p_recovery=PASS",
                "phase27p_missing_object=PASS",
                "phase27p_corrupt_object=PASS",
                "phase27p_metadata_corruption=PASS",
                "phase27p_compile_failure_preserves=PASS",
                "phase27p_service_recreation=PASS",
                "phase27p_object_deterministic=PASS",
                "phase27p_native_execution=PASS",
                "phase27p_app_launch=PASS",
                "phase27p_artifact_evidence=PASS",
                "phase27p_kernel_survival=PASS",
                "phase27p=PASS",
                "ELF Loader: Phase 27P persistent object smoke PASS"
            )
        }
        if ($Phase27Q) {
            $requiredMarkers += @(
                "phase27q_run_backend=PASS",
                "phase27q_project_open=PASS",
                "phase27q_source_enumeration=PASS",
                "phase27q_multi_file_documents=PASS",
                "phase27q_ide_cold_array=PASS",
                "phase27q_ide_warm_array=PASS",
                "phase27q_ide_partial_array=PASS",
                "phase27q_ide_bounds_failure=PASS",
                "phase27q_array_failure_blocks_run=PASS",
                "phase27q_bounds_recovery=PASS",
                "phase27q_runtime_status_reset=PASS",
                "phase27q_post_failure_array_reset=PASS",
                "phase27q_local_array=PASS",
                "phase27q_array_loop=PASS",
                "phase27q_dynamic_store=PASS",
                "phase27q_local_array_isolation=PASS",
                "phase27q_recursive_local_array=PASS",
                "phase27q_array_recursion_guard=PASS",
                "phase27q_global_array=PASS",
                "phase27q_cross_file_array=PASS",
                "phase27q_array_signature_mismatch=PASS",
                "phase27q_scalar_array_conflict=PASS",
                "phase27q_cached_array=PASS",
                "phase27q_array_incremental_edit=PASS",
                "phase27q_array_reinitialization=PASS",
                "phase27q_bounds_failure=PASS",
                "phase27q_array_length_validation=PASS",
                "phase27q_array_requires_index=PASS",
                "phase27q_constant_oob_rejected=PASS",
                "phase27q_array_parameter_rejected=PASS",
                "phase27q_array_assignment_rejected=PASS",
                "phase27q_indexed_addressing=PASS",
                "phase27q_indexed_load_opcode=PASS",
                "phase27q_indexed_store_opcode=PASS",
                "phase27q_bounds_guard_opcode=PASS",
                "phase27q_scaled_index_opcode=PASS",
                "phase27q_global_bounds_failure=PASS",
                "phase27q_negative_index_guard=PASS",
                "phase27q_upper_index_guard=PASS",
                "phase27q_last_index_valid=PASS",
                "phase27q_zero_index_valid=PASS",
                "phase27q_nested_bounds_failure=PASS",
                "phase27q_runtime_status_reset=PASS",
                "phase27q_old_object_invalidated=PASS",
                "phase27q_shared_array_storage=PASS",
                "phase27q_array_object_roundtrip=PASS",
                "phase27q_cached_global_array=PASS",
                "phase27q_cached_local_array=PASS",
                "phase27q_cached_array_signature_validation=PASS",
                "phase27q_array_object_deterministic=PASS",
                "phase27q_array_cold_warm_identical=PASS",
                "phase27q_array_relocation=PASS",
                "phase27q_array_rw_segment=PASS",
                "phase27q_no_rwx_regression=PASS",
                "phase27q_scalar_global_regression=PASS",
                "phase27q_array_linker_reset=PASS",
                "phase27q_artifact_evidence=PASS",
                "phase27q_app_launch=PASS",
                "phase27q_kernel_survival=PASS",
                "phase27q=PASS",
                "ELF Loader: Phase 27Q bounded array smoke PASS"
            )
        }
        if ($Phase27R) {
            $requiredMarkers += @(
                "phase27r_address_local=PASS",
                "phase27r_local_pointer_write=PASS",
                "phase27r_address_global=PASS",
                "phase27r_address_array_element=PASS",
                "phase27r_dynamic_element_address=PASS",
                "phase27r_oob_address_rejected=PASS",
                "phase27r_pointer_copy=PASS",
                "phase27r_pointer_assignment=PASS",
                "phase27r_pointer_type_mismatch=PASS",
                "phase27r_array_decay=PASS",
                "phase27r_pointer_parameter=PASS",
                "phase27r_pointer_argument_alias=PASS",
                "phase27r_cross_function_pointer=PASS",
                "phase27r_cross_file_global_pointer=PASS",
                "phase27r_cross_file_pointer_parameter=PASS",
                "phase27r_pointer_signature_mismatch=PASS",
                "phase27r_recursive_local_pointer=PASS",
                "phase27r_global_pointer_rejected=PASS",
                "phase27r_invalid_address_of=PASS",
                "phase27r_nonpointer_dereference=PASS",
                "phase27r_pointer_arithmetic_supported=PASS",
                "phase27r_integer_pointer_cast_rejected=PASS",
                "phase27r_invalid_pointer_runtime=PASS",
                "phase27r_uninitialized_pointer=PASS",
                "phase27r_dereference_load_opcode=PASS",
                "phase27r_dereference_store_opcode=PASS",
                "phase27r_address_local_opcode=PASS",
                "phase27r_address_global_relocation=PASS",
                "phase27r_address_indexed_opcode=PASS",
                "phase27r_pointer_call_guard=PASS",
                "phase27r_cross_file_pointer_relocation=PASS",
                "phase27r_old_object_invalidated=PASS",
                "phase27r_pointer_object_roundtrip=PASS",
                "phase27r_cached_pointer=PASS",
                "phase27r_pointer_incremental_edit=PASS",
                "phase27r_cached_pointer_signature=PASS",
                "phase27r_pointer_object_deterministic=PASS",
                "phase27r_pointer_cold_warm_identical=PASS",
                "phase27r_pointer_failure_recovery=PASS",
                "phase27r_runtime_status_reset=PASS",
                "phase27r_pointer_global_reinitialization=PASS",
                "phase27r_no_rwx_regression=PASS",
                "phase27r_ide_cold_pointer=PASS",
                "phase27r_ide_warm_pointer=PASS",
                "phase27r_ide_partial_pointer=PASS",
                "phase27r_ide_signature_failure=PASS",
                "phase27r_ide_invalid_pointer=PASS",
                "phase27r_pointer_failure_blocks_run=PASS",
                "phase27r_pointer_linker_reset=PASS",
                "phase27r_kernel_survival=PASS",
                "phase27r=PASS",
                "ELF Loader: Phase 27R typed pointer smoke PASS"
            )
        }
        if ($Phase27S) {
            $requiredMarkers += @(
                "phase27s_one_past_representation=PASS",
                "phase27s_beyond_one_past_rejected=PASS",
                "phase27s_before_begin_rejected=PASS",
                "phase27s_address_of_element=PASS",
                "phase27s_scalar_pointer_extent=PASS",
                "phase27s_pointer_bounds_failure=PASS",
                "phase27s_one_past_deref_rejected=PASS",
                "phase27s_pointer_array_walk=PASS",
                "phase27s_pointer_store_walk=PASS",
                "phase27s_pointer_retreat=PASS",
                "phase27s_middle_element_provenance=PASS",
                "phase27s_pointer_equality=PASS",
                "phase27s_pointer_copy=PASS",
                "phase27s_pointer_parameter_walk=PASS",
                "phase27s_pointer_parameter_isolation=PASS",
                "phase27s_cross_file_pointer_walk=PASS",
                "phase27s_pointer_signature_validation=PASS",
                "phase27s_cached_pointer_signature=PASS",
                "phase27s_pointer_object_roundtrip=PASS",
                "phase27s_cached_pointer_execution=PASS",
                "phase27s_pointer_incremental_edit=PASS",
                "phase27s_cold_warm_identical=PASS",
                "phase27s_pointer_object_deterministic=PASS",
                "phase27s_pointer_arithmetic_opcode=PASS",
                "phase27s_deref_guard_opcode=PASS",
                "phase27s_no_raw_pointer_escape=PASS",
                "phase27s_pointer_integer_type_safety=PASS",
                "phase27s_pointer_add_pointer_rejected=PASS",
                "phase27s_address_of_rvalue_rejected=PASS",
                "phase27s_offset_pointer_store=PASS",
                "phase27s_pointer_loop=PASS",
                "phase27s_pointer_condition=PASS",
                "phase27s_pointer_recursion=PASS",
                "phase27s_pointer_recursion_guard=PASS",
                "phase27s_runtime_status_recovery=PASS",
                "phase27s_pointer_failure_recovery=PASS",
                "phase27s_global_array_pointer=PASS",
                "phase27s_cross_file_global_pointer=PASS",
                "phase27s_pointer_global_relocation=PASS",
                "phase27s_provenance_isolation=PASS",
                "phase27s_descriptor_integrity=PASS",
                "phase27s_adjacent_object_escape_rejected=PASS",
                "phase27s_scalar_adjacent_deref_rejected=PASS",
                "phase27s_array_decay=PASS",
                "phase27s_ide_cold_pointer=PASS",
                "phase27s_ide_warm_pointer=PASS",
                "phase27s_ide_partial_pointer=PASS",
                "phase27s_ide_pointer_failure=PASS",
                "phase27s_pointer_failure_blocks_run=PASS",
                "phase27s_pointer_linker_reset=PASS",
                "phase27s_no_rwx_regression=PASS",
                "phase27s_kernel_survival=PASS",
                "phase27s=PASS",
                "ELF Loader: Phase 27S provenance-preserving pointer arithmetic smoke PASS"
            )
        }
        if ($Phase27T) {
            $requiredMarkers += @(
                "phase27t_duplicate_field=PASS",
                "phase27t_duplicate_struct=PASS",
                "phase27t_local_struct=PASS",
                "phase27t_global_struct=PASS",
                "phase27t_field_store=PASS",
                "phase27t_arrow_access=PASS",
                "phase27t_field_subobject_provenance=PASS",
                "phase27t_adjacent_field_escape_rejected=PASS",
                "phase27t_field_pointer=PASS",
                "phase27t_struct_address_of=PASS",
                "phase27t_struct_pointer_parameter=PASS",
                "phase27t_struct_pointer_parameter_isolation=PASS",
                "phase27t_struct_pointer_type_safety=PASS",
                "phase27t_cross_file_struct_pointer=PASS",
                "phase27t_struct_signature_mismatch=PASS",
                "phase27t_field_order_mismatch=PASS",
                "phase27t_unknown_field=PASS",
                "phase27t_dot_type_error=PASS",
                "phase27t_arrow_type_error=PASS",
                "phase27t_struct_assignment_rejected=PASS",
                "phase27t_struct_by_value_parameter_rejected=PASS",
                "phase27t_struct_pointer=PASS",
                "phase27t_arrow_store=PASS",
                "phase27t_struct_reinitialization=PASS",
                "phase27t_field_addressing=PASS",
                "phase27t_field_load_opcode=PASS",
                "phase27t_field_store_opcode=PASS",
                "phase27t_arrow_guard_opcode=PASS",
                "phase27t_struct_object_roundtrip=PASS",
                "phase27t_object_version_migration=PASS",
                "phase27t_cached_struct_execution=PASS",
                "phase27t_struct_incremental_edit=PASS",
                "phase27t_cached_struct_signature_validation=PASS",
                "phase27t_struct_object_deterministic=PASS",
                "phase27t_struct_cold_warm_identical=PASS",
                "phase27t_struct_layout_deterministic=PASS",
                "phase27t_ide_cold_struct=PASS",
                "phase27t_ide_warm_struct=PASS",
                "phase27t_ide_partial_struct=PASS",
                "phase27t_ide_struct_type_failure=PASS",
                "phase27t_struct_failure_blocks_run=PASS",
                "phase27t_field_pointer_failure_recovery=PASS",
                "phase27t_struct_pointer_recursion=PASS",
                "phase27t_struct_recursion_guard=PASS",
                "phase27t_recursion_stack_accounting=PASS",
                "phase27t_runtime_status_recovery=PASS",
                "phase27t_struct_linker_reset=PASS",
                "phase27t_no_rwx_regression=PASS",
                "phase27t_kernel_survival=PASS",
                "phase27t=PASS",
                "ELF Loader: Phase 27T structs and field addressing smoke PASS"
            )
        }
        if ($Phase27U) {
            $requiredMarkers += @(
                "phase27u_struct_array_layout=PASS",
                "phase27u_indexed_fields=PASS",
                "phase27u_struct_pointer=PASS",
                "phase27u_pointer_scaling=PASS",
                "phase27u_arrow_load_store=PASS",
                "phase27u_element_isolation=PASS",
                "phase27u_address_equivalence=PASS",
                "phase27u_nested_field_address=PASS",
                "phase27u_global_struct_array=PASS",
                "phase27u_cross_file_struct_pointer=PASS",
                "phase27u_object_reopen=PASS",
                "phase27u_incremental_reuse=PASS",
                "phase27u_incremental_edit=PASS",
                "phase27u_failed_rebuild_recovery=PASS",
                "phase27u_object_deterministic=PASS",
                "phase27u_native_execution=PASS",
                "phase27u_artifact=PASS",
                "phase27u=PASS",
                "DEVELOPER_STUDIO_PHASE27U_PASS",
                "ELF Loader: Phase 27U arrays of structs and struct-pointer traversal smoke PASS"
            )
        }
        if ($Phase27V) {
            $requiredMarkers += @(
                "phase27v_shared_declarations=PASS",
                "phase27v_header_dependencies=PASS",
                "phase27v_shared_struct_identity=PASS",
                "phase27v_selective_invalidation=PASS",
                "phase27v_native_execution=PASS",
                "phase27v_external_abi_validation=PASS",
                "phase27v_type_mismatch_rejection=PASS",
                "phase27v_object_reopen=PASS",
                "phase27v_build_service_recreation=PASS",
                "phase27v_missing_header=PASS",
                "phase27v_malformed_header=PASS",
                "phase27v_corrupt_metadata_recovery=PASS",
                "phase27v_include_cycle=PASS",
                "phase27v_path_validation=PASS",
                "phase27v=PASS",
                "DEVELOPER_STUDIO_PHASE27V_PASS",
                "ELF Loader: Phase 27V shared declarations and dependency smoke PASS"
            )
        }
        if ($Phase27W -and -not $Comp4DNativeBuildRun -and -not $Comp4FNativeBuildRun -and -not $Comp4KNativeBuildRun) {
            $requiredMarkers += @(
                "phase27w_build_pass=PASS",
                "phase27w_deploy_pass=PASS",
                "phase27w_launch_pass=PASS",
                "phase27w_render_pass=PASS",
                "phase27w_close_pass=PASS",
                "phase27w_cleanup_pass=PASS",
                "phase27w_already_running_rejected=PASS",
                "phase27w_rerun_pass=PASS",
                "phase27w_changed_artifact_pass=PASS",
                "phase27w_stale_block_pass=PASS",
                "phase27w_link_failure_stale_block_pass=PASS",
                "phase27w_missing_artifact_rejected=PASS",
                "phase27w_launch_failure_cleanup_pass=PASS",
                "phase27w_negative_pass=PASS",
                "phase27w_artifact=PASS",
                "phase27w=PASS",
                "DEVELOPER_STUDIO_PHASE27W_BEGIN",
                "DEVELOPER_STUDIO_PHASE27W_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE27W_DEPLOY_PASS",
                "DEVELOPER_STUDIO_PHASE27W_LAUNCH_PASS",
                "DEVELOPER_STUDIO_PHASE27W_RENDER_PASS",
                "DEVELOPER_STUDIO_PHASE27W_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE27W_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE27W_RERUN_PASS",
                "DEVELOPER_STUDIO_PHASE27W_STALE_BLOCK_PASS",
                "DEVELOPER_STUDIO_PHASE27W_NEGATIVE_PASS",
                "DEVELOPER_STUDIO_PHASE27W_PASS",
                "ELF Loader: Phase 27W Run Project smoke PASS"
            )
        }
        if ($Comp4DNativeBuildRun) {
            $requiredMarkers += @(
                'phase27w_build_pass=PASS',
                'comp4d_cooperative_progress=PASS',
                'comp4d_queued_cancellation=PASS',
                'comp4d_partial_elf_rejected=PASS',
                'phase27w_deploy_pass=PASS',
                'phase27w_launch_pass=PASS',
                'phase27w_close_pass=PASS',
                'phase27w_cleanup_pass=PASS',
                'phase27w_artifact=PASS',
                'comp4d_compile_failure_diagnostics=PASS',
                'comp4d_compile_failure_preserved=PASS',
                'comp4d_failed_build_blocks_run=PASS',
                'comp4d_backup_cleanup=PASS',
                'DEVELOPER_STUDIO_COMP4D_GUEST_PASS'
            )
        }
        if ($Comp4FNativeBuildRun) {
            $requiredMarkers += @(
                'comp4f_character_literal=PASS',
                'comp4f_signed_scalar=PASS',
                'comp4f_byte_array=PASS',
                'comp4f_arithmetic=PASS',
                'comp4f_object_abi11=PASS',
                'comp4f_queued_cancel_preserved=PASS',
                'comp4f_partial_elf_rejected=PASS',
                'comp4f_compile_failure_diagnostics=PASS',
                'comp4f_compile_failure_preserved=PASS',
                'comp4f_failed_build_blocks_run=PASS',
                'comp4f_repeated_build_identity=PASS',
                'DEVELOPER_STUDIO_COMP4F_GUEST_PASS'
            )
        }
        if ($Comp4KNativeBuildRun) {
            $requiredMarkers += @(
                'comp4k_cooperative_progress=PASS',
                'comp4k_object_abi17=PASS',
                'comp4k_character_bytes=PASS',
                'comp4k_queued_cancel_preserved=PASS',
                'comp4k_function_abi=PASS',
                'comp4k_signature_rejection=PASS',
                'comp4k_struct_fields=PASS',
                'comp4k_unsigned_byte_pointers=PASS',
                'comp4k_partial_elf_rejected=PASS',
                'comp4k_stale_artifact_rejected=PASS',
                'comp4k_compile_failure_preserved=PASS',
                'comp4k_failed_build_blocks_run=PASS',
                'comp4k_repeated_build_identity=PASS',
                'DEVELOPER_STUDIO_COMP4K_GUEST_PASS'
            )
        }
        if ($Phase27X) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE27X_BEGIN",
                "DEVELOPER_STUDIO_PHASE27X_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE27X_DEPLOY_PASS",
                "DEVELOPER_STUDIO_PHASE27X_APP_CREATE_PASS",
                "DEVELOPER_STUDIO_PHASE27X_WINDOW_CREATE_PASS",
                "DEVELOPER_STUDIO_PHASE27X_RENDER_27_PASS",
                "DEVELOPER_STUDIO_PHASE27X_RUNNING_PASS",
                "DEVELOPER_STUDIO_PHASE27X_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE27X_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE27X_REBUILD_PASS",
                "DEVELOPER_STUDIO_PHASE27X_RENDER_28_PASS",
                "DEVELOPER_STUDIO_PHASE27X_RERUN_PASS",
                "DEVELOPER_STUDIO_PHASE27X_STALE_BLOCK_PASS",
                "DEVELOPER_STUDIO_PHASE27X_NEGATIVE_PASS",
                "DEVELOPER_STUDIO_PHASE27X_PASS"
            )
        }
        if ($Phase27Y) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE27Y_BEGIN",
                "DEVELOPER_STUDIO_PHASE27Y_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_DEPLOY_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_START_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_START_RETURNED",
                "DEVELOPER_STUDIO_PHASE27Y_RUNNING_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_RENDER_27_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_OWNER_ACTIVE_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_BUSY_REJECT_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_CLOSE_REQUEST_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_COMPLETION_BEFORE_POLL_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_CLOSE_COMPLETE_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_REBUILD_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_RENDER_28_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_STALE_HANDLE_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_RERUN_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_CANCEL_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_STALE_BUILD_BLOCK_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_NEGATIVE_PASS",
                "DEVELOPER_STUDIO_PHASE27Y_PASS"
            )
        }
        if ($Phase27Z) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE27Z_BEGIN",
                "DEVELOPER_STUDIO_PHASE27Z_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_STALE_ARTIFACT_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_MISSING_METADATA_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_NORMAL_RUN_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_DEBUG_START",
                "DEVELOPER_STUDIO_PHASE27Z_BREAKPOINT_INSTALLED",
                "DEVELOPER_STUDIO_PHASE27Z_BREAKPOINT_HIT",
                "DEVELOPER_STUDIO_PHASE27Z_RUN_PAUSED_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_ENTRY_IDENTITY_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_PRE_USER_CODE_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_NO_GUI_BEFORE_RESUME_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_OWNER_ACTIVE_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_STALE_IDENTITY_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_RESUME_GUI_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_RESUME_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_CANCEL_PAUSED_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_POST_CANCEL_RUN_PASS",
                "DEVELOPER_STUDIO_PHASE27Z_PASS"
            )
        }
        if ($Phase28A) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28A_BEGIN",
                "DEVELOPER_STUDIO_PHASE28A_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28A_PRE_BREAKPOINT_PASS",
                "DEVELOPER_STUDIO_PHASE28A_SNAPSHOT_PASS",
                "DEVELOPER_STUDIO_PHASE28A_NO_GUI_BEFORE_RESUME_PASS",
                "DEVELOPER_STUDIO_PHASE28A_RESUME_GUI_PASS",
                "DEVELOPER_STUDIO_PHASE28A_RESUME_PASS",
                "DEVELOPER_STUDIO_PHASE28A_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28A_NEGATIVE_LINE_PASS",
                "DEVELOPER_STUDIO_PHASE28A_STALE_SOURCE_PASS",
                "phase28a_build_pass=PASS",
                "phase28a_negative_line_pass=PASS",
                "phase28a_stale_source_pass=PASS",
                "phase28a_normal_run_pass=PASS",
                "phase28a_debug_pass=PASS",
                "phase28a_artifact=PASS",
                "phase28a=PASS",
                "DEVELOPER_STUDIO_PHASE28A_PASS",
                "DEVELOPER_STUDIO_PHASE28A_RUN_REGRESSION_PASS",
                "ELF Loader: Phase 28A source breakpoint smoke PASS"
            )
        }
        if ($Phase28B) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28B_BEGIN",
                "DEVELOPER_STUDIO_PHASE28B_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28B_SOURCE_BREAKPOINT_PASS",
                "DEVELOPER_STUDIO_PHASE28B_PAUSED_INITIAL_PASS",
                "DEVELOPER_STUDIO_PHASE28B_STEP_REQUEST_PASS",
                "DEVELOPER_STUDIO_PHASE28B_TF_SET_PASS",
                "DEVELOPER_STUDIO_PHASE28B_SINGLE_STEP_TRAP",
                "DEVELOPER_STUDIO_PHASE28B_PAUSED_AFTER_STEP_PASS",
                "DEVELOPER_STUDIO_PHASE28B_ONE_INSTRUCTION_PASS",
                "DEVELOPER_STUDIO_PHASE28B_OWNER_ACTIVE_PASS",
                "DEVELOPER_STUDIO_PHASE28B_TF_CLEAR_PASS",
                "DEVELOPER_STUDIO_PHASE28B_THREE_STEPS_PASS",
                "DEVELOPER_STUDIO_PHASE28B_RESUME_PASS",
                "DEVELOPER_STUDIO_PHASE28B_RENDER_PASS",
                "DEVELOPER_STUDIO_PHASE28B_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE28B_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28B_STALE_STEP_PASS",
                "DEVELOPER_STUDIO_PHASE28B_DEBUG_EXCEPTION_NEGATIVE_PASS",
                "DEVELOPER_STUDIO_PHASE28B_RUN_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28B_WARM_CACHE_PASS",
                "phase28b_build_pass=PASS",
                "phase28b_debug_pass=PASS",
                "phase28b_three_steps_pass=PASS",
                "phase28b_run_pass=PASS",
                "phase28b=PASS",
                "DEVELOPER_STUDIO_PHASE28B_PASS",
                "ELF Loader: Phase 28B single-instruction step smoke PASS"
            )
        }
        if ($Phase28C) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28C_BEGIN",
                "DEVELOPER_STUDIO_PHASE28C_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28C_BREAKPOINT_PASS",
                "DEVELOPER_STUDIO_PHASE28C_SOURCE_STEP_REQUEST_PASS",
                "DEVELOPER_STUDIO_PHASE28C_INTERNAL_STEP_PASS",
                "DEVELOPER_STUDIO_PHASE28C_NEXT_SOURCE_PASS",
                "DEVELOPER_STUDIO_PHASE28C_SAME_FUNCTION_PASS",
                "DEVELOPER_STUDIO_PHASE28C_THREE_SOURCE_STEPS_PASS",
                "DEVELOPER_STUDIO_PHASE28C_CALL_INTO_PASS",
                "DEVELOPER_STUDIO_PHASE28C_RUNTIME_BOUNDARY_PASS",
                "DEVELOPER_STUDIO_PHASE28C_OWNER_ACTIVE_PASS",
                "DEVELOPER_STUDIO_PHASE28C_RESUME_PASS",
                "DEVELOPER_STUDIO_PHASE28C_RENDER_PASS",
                "DEVELOPER_STUDIO_PHASE28C_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE28C_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28C_STALE_PASS",
                "DEVELOPER_STUDIO_PHASE28C_CANCEL_PASS",
                "DEVELOPER_STUDIO_PHASE28C_RUN_REGRESSION_PASS",
                "phase28c_build_pass=PASS",
                "phase28c_debug_pass=PASS",
                "phase28c_source_step_pass=PASS",
                "phase28c_run_pass=PASS",
                "phase28c=PASS",
                "DEVELOPER_STUDIO_PHASE28C_PASS",
                "ELF Loader: Phase 28C source-aware step smoke PASS"
            )
        }
        if ($Phase28D) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28D_BEGIN",
                "DEVELOPER_STUDIO_PHASE28D_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28D_BREAKPOINT_PASS",
                "DEVELOPER_STUDIO_PHASE28D_STEP_INTO_CONTROL_PASS",
                "DEVELOPER_STUDIO_PHASE28D_STEP_INTO_PASS",
                "DEVELOPER_STUDIO_PHASE28D_STEP_OVER_REQUEST_PASS",
                "DEVELOPER_STUDIO_PHASE28D_CALL_CLASSIFY_PASS",
                "DEVELOPER_STUDIO_PHASE28D_RETURN_TARGET_PASS",
                "DEVELOPER_STUDIO_PHASE28D_TEMP_BREAKPOINT_PASS",
                "DEVELOPER_STUDIO_PHASE28D_CALLEE_EXECUTED_PASS",
                "DEVELOPER_STUDIO_PHASE28D_CALLEE_NOT_PAUSED_PASS",
                "DEVELOPER_STUDIO_PHASE28D_RETURN_TRAP",
                "DEVELOPER_STUDIO_PHASE28D_CALLER_FRAME_PASS",
                "DEVELOPER_STUDIO_PHASE28D_NEXT_SOURCE_PASS",
                "DEVELOPER_STUDIO_PHASE28D_THREE_SOURCE_STEPS_PASS",
                "DEVELOPER_STUDIO_PHASE28D_FALLBACK_PASS",
                "DEVELOPER_STUDIO_PHASE28D_RESUME_PASS",
                "DEVELOPER_STUDIO_PHASE28D_RENDER_PASS",
                "DEVELOPER_STUDIO_PHASE28D_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE28D_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28D_RUN_REGRESSION_PASS",
                "phase28d_build_pass=PASS",
                "phase28d_debug_pass=PASS",
                "phase28d_step_over_pass=PASS",
                "phase28d_run_pass=PASS",
                "phase28d=PASS",
                "DEVELOPER_STUDIO_PHASE28D_PASS",
                "ELF Loader: Phase 28D source-aware step over smoke PASS"
            )
        }
        if ($Phase28E) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28E_BEGIN",
                "DEVELOPER_STUDIO_PHASE28E_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28E_CALL_BREAKPOINT_PASS",
                "DEVELOPER_STUDIO_PHASE28E_STEP_INTO_PASS",
                "DEVELOPER_STUDIO_PHASE28E_CALLEE_PAUSED_PASS",
                "DEVELOPER_STUDIO_PHASE28E_FRAME_CAPTURE_PASS",
                "DEVELOPER_STUDIO_PHASE28E_RETURN_ADDRESS_PASS",
                "DEVELOPER_STUDIO_PHASE28E_STEP_OUT_REQUEST_PASS",
                "DEVELOPER_STUDIO_PHASE28E_TEMP_BREAKPOINT_PASS",
                "DEVELOPER_STUDIO_PHASE28E_REMAINING_CALLEE_CODE_PASS",
                "DEVELOPER_STUDIO_PHASE28E_NO_INTERMEDIATE_PAUSE_PASS",
                "DEVELOPER_STUDIO_PHASE28E_NESTED_OUT_PASS",
                "DEVELOPER_STUDIO_PHASE28E_RETURN_TRAP_PASS",
                "DEVELOPER_STUDIO_PHASE28E_CALLER_FRAME_PASS",
                "DEVELOPER_STUDIO_PHASE28E_CALLER_SOURCE_PASS",
                "DEVELOPER_STUDIO_PHASE28E_STEP_OVER_EQUIVALENCE_PASS",
                "DEVELOPER_STUDIO_PHASE28E_LEAF_PASS",
                "DEVELOPER_STUDIO_PHASE28E_ROOT_FRAME_PASS",
                "DEVELOPER_STUDIO_PHASE28E_CANCEL_PASS",
                "DEVELOPER_STUDIO_PHASE28E_STALE_PASS",
                "DEVELOPER_STUDIO_PHASE28E_RESUME_PASS",
                "DEVELOPER_STUDIO_PHASE28E_RENDER_PASS",
                "DEVELOPER_STUDIO_PHASE28E_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE28E_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28E_STEP_INTO_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28E_STEP_OVER_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28E_INSTRUCTION_STEP_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28E_RUN_REGRESSION_PASS",
                "phase28e_build_pass=PASS",
                "phase28e_debug_pass=PASS",
                "phase28e_step_out_pass=PASS",
                "phase28e_step_over_equivalence_pass=PASS",
                "phase28e_run_pass=PASS",
                "phase28e=PASS",
                "DEVELOPER_STUDIO_PHASE28E_PASS",
                "ELF Loader: Phase 28E source-aware step out smoke PASS"
            )
        }
        if ($Phase28F) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28F_BEGIN",
                "DEVELOPER_STUDIO_PHASE28F_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28F_NESTED_PAUSED_PASS",
                "DEVELOPER_STUDIO_PHASE28F_STACK_ORDER_PASS",
                "DEVELOPER_STUDIO_PHASE28F_STACK_SOURCE_PASS",
                "DEVELOPER_STUDIO_PHASE28F_STACK_FRAME_EVIDENCE",
                "DEVELOPER_STUDIO_PHASE28F_READ_ONLY_STABLE_PASS",
                "DEVELOPER_STUDIO_PHASE28F_PAUSED_STABLE_PASS",
                "DEVELOPER_STUDIO_PHASE28F_STEP_OUT_STACK_PASS",
                "DEVELOPER_STUDIO_PHASE28F_STALE_PASS",
                "DEVELOPER_STUDIO_PHASE28F_RUNNING_REJECT_PASS",
                "DEVELOPER_STUDIO_PHASE28F_RENDER_PASS",
                "DEVELOPER_STUDIO_PHASE28F_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE28F_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28F_RUN_REGRESSION_PASS",
                "phase28f_build_pass=PASS",
                "phase28f_warm_cache_pass=PASS",
                "phase28f_call_stack_pass=PASS",
                "phase28f_run_pass=PASS",
                "phase28f_artifact=PASS",
                "phase28f_debug_pass=PASS",
                "phase28f=PASS",
                "DEVELOPER_STUDIO_PHASE28F_PASS",
                "ELF Loader: Phase 28F Native Call Stack inspection smoke PASS"
            )
        }
        if ($Phase28G) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28G_BEGIN",
                "DEVELOPER_STUDIO_PHASE28G_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28G_WARM_CACHE_PASS",
                "DEVELOPER_STUDIO_PHASE28G_PAUSED_PASS",
                "DEVELOPER_STUDIO_PHASE28G_CALL_STACK_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28G_VARIABLE_METADATA_PASS",
                "DEVELOPER_STUDIO_PHASE28G_ARGUMENTS_PASS",
                "DEVELOPER_STUDIO_PHASE28G_LOCALS_PASS",
                "DEVELOPER_STUDIO_PHASE28G_FRAME_MATCH_PASS",
                "DEVELOPER_STUDIO_PHASE28G_REPEAT_QUERY_PASS",
                "DEVELOPER_STUDIO_PHASE28G_READ_ONLY_PASS",
                "DEVELOPER_STUDIO_PHASE28G_VALUE_CHANGE_PASS",
                "DEVELOPER_STUDIO_PHASE28G_LIVE_RANGE_PASS",
                "DEVELOPER_STUDIO_PHASE28G_STEP_INTO_FRAME_PASS",
                "DEVELOPER_STUDIO_PHASE28G_STEP_OUT_FRAME_PASS",
                "DEVELOPER_STUDIO_PHASE28G_STALE_PASS",
                "DEVELOPER_STUDIO_PHASE28G_RESUME_PASS",
                "DEVELOPER_STUDIO_PHASE28G_RENDER_PASS",
                "DEVELOPER_STUDIO_PHASE28G_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE28G_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28G_RUN_REGRESSION_PASS",
                "phase28g_build_pass=PASS",
                "phase28g_warm_cache_pass=PASS",
                "phase28g_variables_pass=PASS",
                "phase28g_run_pass=PASS",
                "phase28g_artifact=PASS",
                "phase28g_debug_pass=PASS",
                "phase28g=PASS",
                "DEVELOPER_STUDIO_PHASE28G_PASS",
                "ELF Loader: Phase 28G arguments and locals inspection smoke PASS"
            )
        }
        if ($Phase28H) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28H_BEGIN",
                "DEVELOPER_STUDIO_PHASE28H_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28H_WARM_CACHE_PASS",
                "DEVELOPER_STUDIO_PHASE28H_NESTED_PAUSE_PASS",
                "DEVELOPER_STUDIO_PHASE28H_CALL_STACK_PASS",
                "DEVELOPER_STUDIO_PHASE28H_SELECT_FRAME0_PASS",
                "DEVELOPER_STUDIO_PHASE28H_FRAME0_VARIABLES_PASS",
                "DEVELOPER_STUDIO_PHASE28H_SELECT_FRAME1_PASS",
                "DEVELOPER_STUDIO_PHASE28H_FRAME1_VARIABLES_PASS",
                "DEVELOPER_STUDIO_PHASE28H_SELECT_FRAME2_PASS",
                "DEVELOPER_STUDIO_PHASE28H_FRAME2_VARIABLES_PASS",
                "DEVELOPER_STUDIO_PHASE28H_CALLER_LIVE_RANGE_PASS",
                "DEVELOPER_STUDIO_PHASE28H_ROUND_TRIP_PASS",
                "DEVELOPER_STUDIO_PHASE28H_READ_ONLY_GPRS_PASS",
                "DEVELOPER_STUDIO_PHASE28H_STACK_UNCHANGED_PASS",
                "DEVELOPER_STUDIO_PHASE28H_INVALID_FRAME_PASS",
                "DEVELOPER_STUDIO_PHASE28H_STEP_OUT_RESET_PASS",
                "DEVELOPER_STUDIO_PHASE28H_STALE_SELECTION_PASS",
                "DEVELOPER_STUDIO_PHASE28H_RESUME_PASS",
                "DEVELOPER_STUDIO_PHASE28H_RENDER_PASS",
                "DEVELOPER_STUDIO_PHASE28H_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE28H_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28H_CALL_STACK_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28H_LOCALS_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28H_STEP_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28H_RUN_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28H_PASS"
            )
        }
        if ($Phase28I) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28I_BEGIN",
                "DEVELOPER_STUDIO_PHASE28I_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28I_PAUSED_PASS",
                "DEVELOPER_STUDIO_PHASE28I_RESUME_PASS",
                "DEVELOPER_STUDIO_PHASE28I_CONSTANT_EXPR_PASS",
                "DEVELOPER_STUDIO_PHASE28I_WATCH_FRAME0_PASS",
                "DEVELOPER_STUDIO_PHASE28I_WATCH_FRAME1_PASS",
                "DEVELOPER_STUDIO_PHASE28I_WATCH_FRAME2_PASS",
                "DEVELOPER_STUDIO_PHASE28I_ARITHMETIC_PASS",
                "DEVELOPER_STUDIO_PHASE28I_CROSS_FRAME_PASS",
                "DEVELOPER_STUDIO_PHASE28I_SAME_NAME_PASS",
                "DEVELOPER_STUDIO_PHASE28I_PRECEDENCE_PASS",
                "DEVELOPER_STUDIO_PHASE28I_PARENTHESIS_PASS",
                "DEVELOPER_STUDIO_PHASE28I_UNKNOWN_IDENTIFIER_PASS",
                "DEVELOPER_STUDIO_PHASE28I_DEAD_VARIABLE_PASS",
                "DEVELOPER_STUDIO_PHASE28I_DIV_ZERO_PASS",
                "DEVELOPER_STUDIO_PHASE28I_OVERFLOW_PASS",
                "DEVELOPER_STUDIO_PHASE28I_LIMIT_PASS",
                "DEVELOPER_STUDIO_PHASE28I_VALUE_CHANGE_PASS",
                "DEVELOPER_STUDIO_PHASE28I_STALE_PASS",
                "DEVELOPER_STUDIO_PHASE28I_INVALID_FRAME_PASS",
                "DEVELOPER_STUDIO_PHASE28I_RUNNING_PASS",
                "DEVELOPER_STUDIO_PHASE28I_READ_ONLY_PASS",
                "DEVELOPER_STUDIO_PHASE28I_REEVALUATE_PASS",
                "DEVELOPER_STUDIO_PHASE28I_RENDER_PASS",
                "DEVELOPER_STUDIO_PHASE28I_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE28I_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28I_PASS"
            )
        }
        if ($Phase28J) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28J_BEGIN",
                "DEVELOPER_STUDIO_PHASE28J_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28J_BREAKPOINT_CONFIG_PASS",
                "DEVELOPER_STUDIO_PHASE28J_CONDITION_PARSE_PASS",
                "DEVELOPER_STUDIO_PHASE28J_FALSE_HIT_1_PASS",
                "DEVELOPER_STUDIO_PHASE28J_FALSE_CONTINUE_1_PASS",
                "DEVELOPER_STUDIO_PHASE28J_REARM_1_PASS",
                "DEVELOPER_STUDIO_PHASE28J_FALSE_HIT_2_PASS",
                "DEVELOPER_STUDIO_PHASE28J_REARM_2_PASS",
                "DEVELOPER_STUDIO_PHASE28J_TRUE_HIT_PASS",
                "DEVELOPER_STUDIO_PHASE28J_CONDITION_VALUE_PASS",
                "DEVELOPER_STUDIO_PHASE28J_WATCH_EQUIVALENCE_PASS",
                "DEVELOPER_STUDIO_PHASE28J_PAUSED_PASS",
                "DEVELOPER_STUDIO_PHASE28J_RESUME_REARM_PASS",
                "DEVELOPER_STUDIO_PHASE28J_CONSTANT_FALSE_PASS",
                "DEVELOPER_STUDIO_PHASE28J_CONSTANT_TRUE_PASS",
                "DEVELOPER_STUDIO_PHASE28J_CONDITION_ERROR_PASS",
                "DEVELOPER_STUDIO_PHASE28J_STALE_PASS",
                "DEVELOPER_STUDIO_PHASE28J_READ_ONLY_PASS",
                "DEVELOPER_STUDIO_PHASE28J_RENDER_PASS",
                "DEVELOPER_STUDIO_PHASE28J_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE28J_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28J_WATCH_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28J_LOCALS_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28J_CALL_STACK_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28J_STEP_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28J_RUN_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28J_PASS"
            )
        }
        if ($Phase28K) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28K_BEGIN",
                "DEVELOPER_STUDIO_PHASE28K_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28K_ADD_PASS",
                "DEVELOPER_STUDIO_PHASE28K_LIST_PASS",
                "DEVELOPER_STUDIO_PHASE28K_DUPLICATE_REJECT_PASS",
                "DEVELOPER_STUDIO_PHASE28K_CAPACITY_REJECT_PASS",
                "DEVELOPER_STUDIO_PHASE28K_FALSE_HIT_PASS",
                "DEVELOPER_STUDIO_PHASE28K_REARM_PASS",
                "DEVELOPER_STUDIO_PHASE28K_TRUE_HIT_PASS",
                "DEVELOPER_STUDIO_PHASE28K_DISABLE_PASS",
                "DEVELOPER_STUDIO_PHASE28K_ENABLE_PASS",
                "DEVELOPER_STUDIO_PHASE28K_THREE_ACTIVE_PASS",
                "DEVELOPER_STUDIO_PHASE28K_MAIN_HIT_PASS",
                "DEVELOPER_STUDIO_PHASE28K_REMOVE_PASS",
                "DEVELOPER_STUDIO_PHASE28K_STALE_ID_PASS",
                "DEVELOPER_STUDIO_PHASE28K_LEGACY_PASS",
                "DEVELOPER_STUDIO_PHASE28K_RENDER_PASS",
                "DEVELOPER_STUDIO_PHASE28K_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE28K_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28K_RUN_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28K_PASS"
            )
        }
        if ($Phase28L) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28L_BEGIN",
                "DEVELOPER_STUDIO_PHASE28L_BUILD_PASS",
                "DEVELOPER_STUDIO_PHASE28L_CONFIGURE_PASS",
                "DEVELOPER_STUDIO_PHASE28L_CONDITION_LOG_PASS",
                "DEVELOPER_STUDIO_PHASE28L_HIT_COUNT_PASS",
                "DEVELOPER_STUDIO_PHASE28L_OUTPUT_FIFO_PASS",
                "DEVELOPER_STUDIO_PHASE28L_THREE_ACTIVE_PASS",
                "DEVELOPER_STUDIO_PHASE28L_COEXISTING_BREAK_PASS",
                "DEVELOPER_STUDIO_PHASE28L_GUI_COMPLETE_PASS",
                "DEVELOPER_STUDIO_PHASE28L_GENERATION_RESET_PASS",
                "DEVELOPER_STUDIO_PHASE28L_SECOND_RUN_PASS",
                "DEVELOPER_STUDIO_PHASE28L_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28L_PASS"
            )
        }
        if ($Phase28M -and -not $Phase28OOnly -and -not $Phase28POnly -and -not $Phase28QOnly) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28M_BEGIN",
                "DEVELOPER_STUDIO_PHASE28M_APP_DISCOVERY_PASS",
                "DEVELOPER_STUDIO_PHASE28M_APP_LAUNCH_PASS",
                "DEVELOPER_STUDIO_PHASE28M_WINDOW_VISIBLE_PASS",
                "DEVELOPER_STUDIO_PHASE28M_PROJECT_OPEN_PASS",
                "DEVELOPER_STUDIO_PHASE28M_DEBUG_START_UI_PASS",
                "DEVELOPER_STUDIO_PHASE28M_INITIAL_PAUSE_PASS",
                "DEVELOPER_STUDIO_PHASE28M_CALL_STACK_DEPTH_PASS",
                "DEVELOPER_STUDIO_PHASE28M_PANE_CALL_STACK_PASS",
                "DEVELOPER_STUDIO_PHASE28M_PANE_LOCALS_PASS",
                "DEVELOPER_STUDIO_PHASE28M_PANE_ARGUMENTS_PASS",
                "DEVELOPER_STUDIO_PHASE28M_PANE_WATCHES_PASS",
                "DEVELOPER_STUDIO_PHASE28M_WATCH_INVALID_ERROR_PASS",
                "DEVELOPER_STUDIO_PHASE28M_PANE_BREAKPOINTS_PASS",
                "DEVELOPER_STUDIO_PHASE28M_BREAKPOINT_ENABLE_DISABLE_PASS",
                "DEVELOPER_STUDIO_PHASE28M_BREAKPOINT_POLICY_HIT_COUNT_PASS",
                "DEVELOPER_STUDIO_PHASE28M_STEP_OUT_PASS",
                "DEVELOPER_STUDIO_PHASE28M_STEP_INTO_PASS",
                "DEVELOPER_STUDIO_PHASE28M_STEP_OVER_PASS",
                "DEVELOPER_STUDIO_PHASE28M_STEP_OUT_FINAL_PASS",
                "DEVELOPER_STUDIO_PHASE28M_CONTINUE_UI_PASS",
                "DEVELOPER_STUDIO_PHASE28M_PANE_OUTPUT_PASS",
                "DEVELOPER_STUDIO_PHASE28M_LOGPOINT_RUNTIME_OUTPUT_PASS",
                "DEVELOPER_STUDIO_PHASE28M_LOGPOINT_NO_PAUSE_PASS",
                "DEVELOPER_STUDIO_PHASE28M_STOP_UI_PASS",
                "DEVELOPER_STUDIO_PHASE28M_STALE_STATE_CLEAR_PASS",
                "DEVELOPER_STUDIO_PHASE28M_SECOND_SESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28M_BOUNDS_PASS",
                "DEVELOPER_STUDIO_PHASE28M_SESSION_CONTROLS_PASS",
                "DEVELOPER_STUDIO_PHASE28M_PASS",
                "DEVELOPER_STUDIO_PHASE28M_GUEST_APP_PASS",
                "DEVELOPER_STUDIO_PHASE28M_GUEST_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28M_GUEST_PASS"
            )
        }
        if ($Phase28N -and -not $Phase28OOnly -and -not $Phase28POnly -and -not $Phase28QOnly) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28N_BEGIN",
                "DEVELOPER_STUDIO_PHASE28N_EDITOR_READY_PASS",
                "DEVELOPER_STUDIO_PHASE28N_EDITOR_BREAKPOINT_ADD_PASS",
                "DEVELOPER_STUDIO_PHASE28N_EXECUTION_FRAME0_PASS",
                "DEVELOPER_STUDIO_PHASE28N_CALL_STACK_NAVIGATION_PASS",
                "DEVELOPER_STUDIO_PHASE28N_BREAKPOINT_STATE_PASS",
                "DEVELOPER_STUDIO_PHASE28N_STEP_SOURCE_SYNC_PASS",
                "DEVELOPER_STUDIO_PHASE28N_LOGPOINT_PROJECTION_PASS",
                "DEVELOPER_STUDIO_PHASE28N_RUNNING_MARKER_CLEAR_PASS",
                "DEVELOPER_STUDIO_PHASE28N_EDITOR_BREAKPOINT_REMOVE_PASS",
                "DEVELOPER_STUDIO_PHASE28N_NEW_SESSION_MARKER_PASS",
                "DEVELOPER_STUDIO_PHASE28N_BOUNDS_PASS",
                "DEVELOPER_STUDIO_PHASE28N_PASS"
            )
        }
        if ($Phase28OOnly -or $Phase28POnly) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28O_BEGIN",
                "DEVELOPER_STUDIO_PHASE28O_CORRUPT_PASS",
                "DEVELOPER_STUDIO_PHASE28O_PROJECT_OPEN_PASS",
                "DEVELOPER_STUDIO_PHASE28O_CONFIGURE_PASS",
                "DEVELOPER_STUDIO_PHASE28O_CAPACITY_PASS",
                "DEVELOPER_STUDIO_PHASE28O_ISOLATION_PASS",
                "DEVELOPER_STUDIO_PHASE28O_SAVE_PASS",
                "DEVELOPER_STUDIO_PHASE28O_CLOSE_PASS",
                "DEVELOPER_STUDIO_PHASE28O_RELAUNCH_PASS",
                "DEVELOPER_STUDIO_PHASE28O_RESTORE_PASS",
                "DEVELOPER_STUDIO_PHASE28O_NO_RUNTIME_ID_PASS",
                "DEVELOPER_STUDIO_PHASE28O_DIRTY_BUFFER_PASS",
                "DEVELOPER_STUDIO_PHASE28N_EDITOR_READY_PASS",
                "DEVELOPER_STUDIO_PHASE28O_DEBUG_START_PASS",
                "DEVELOPER_STUDIO_PHASE28O_MATERIALIZE_PASS",
                "DEVELOPER_STUDIO_PHASE28O_HIT_COUNT_ZERO_PASS",
                "DEVELOPER_STUDIO_PHASE28O_UNRESOLVED_PASS",
                "DEVELOPER_STUDIO_PHASE28O_FRESH_ID_PASS",
                "DEVELOPER_STUDIO_PHASE28O_BREAKPOINT_HIT_PASS",
                "DEVELOPER_STUDIO_PHASE28N_EXECUTION_FRAME0_PASS",
                "DEVELOPER_STUDIO_PHASE28O_WATCH_REEVALUATE_PASS",
                "DEVELOPER_STUDIO_PHASE28N_RUNNING_MARKER_CLEAR_PASS",
                "DEVELOPER_STUDIO_PHASE28O_LOG_OUTPUT_PASS",
                "DEVELOPER_STUDIO_PHASE28O_RESET_PASS",
                "DEVELOPER_STUDIO_PHASE28O_TERMINAL_PASS",
                "DEVELOPER_STUDIO_PHASE28O_SECOND_GENERATION_PASS",
                "DEVELOPER_STUDIO_PHASE28N_NEW_SESSION_MARKER_PASS",
                "DEVELOPER_STUDIO_PHASE28O_BOUNDS_PASS",
                "DEVELOPER_STUDIO_PHASE28O_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28O_PASS"
            )
        }
        if ($Phase28POnly) {
            # phase28pHoverToken emits HOVER_FRAME0_PASS only after it has
            # asserted the popup value and selected frame. Keep this gate
            # tied to the existing stable in-guest proof marker.
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE28P_BEGIN",
                "DEVELOPER_STUDIO_PHASE28P_APP_LAUNCH_PASS",
                "DEVELOPER_STUDIO_PHASE28P_INITIAL_HOVER_PASS",
                "DEVELOPER_STUDIO_PHASE28P_TOKEN_HITTEST_PASS",
                "DEVELOPER_STUDIO_PHASE28P_HOVER_FRAME0_PASS",
                "DEVELOPER_STUDIO_PHASE28P_TIP_INVALIDATION_PASS",
                "DEVELOPER_STUDIO_PHASE28P_CALLER_HOVER_PASS",
                "DEVELOPER_STUDIO_PHASE28P_LOCALS_WATCH_EQUIVALENCE_PASS",
                "DEVELOPER_STUDIO_PHASE28P_PASS"
            )
        }
        if ($Phase29COnly) {
            $requiredMarkers += @(
                "P28Z BOOT 01 native_loader_entered",
                "P28Z BOOT 02 kernel_entry",
                "P28Z BOOT 03 early_kernel_init_complete",
                "P28Z BOOT 04 runtime_scheduler_ready",
                "P28Z BOOT 05 gx_main_invoke",
                "P28Z BOOT 06 desktop_init_complete",
                "P28Z APP 01 gx_main_entered",
                "P28Z APP 00 gx_main_entry_raw",
                "P28Z APP 02 initial_render_pass",
                "P28Z APP 03 project_open_request_observed",
                "P28Z APP 04 project_open_entry",
                "P28Z PROJECT state=load_started",
                "P28Z PROJECT state=loaded",
                "P28Z PROJECT state=refresh_started",
                "P28Z PROJECT state=ready",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_REQUEST_ACCEPTED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_FILES_LOADED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_CANDIDATE_ALLOCATED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_REFRESH_STARTED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_VALIDATED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_COMMIT_STARTED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_ACTIVE_PUBLISHED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_READY",
                "P28Z APP 05 project_open_return",
                "P28Z APP 06 project_ready"
            )
        } elseif ($Phase28QOnly -and -not $Phase29ISentinelOnly) {
            $requiredMarkers += @(
                "P28Z BOOT 01 native_loader_entered",
                "P28Z BOOT 02 kernel_entry",
                "P28Z BOOT 03 early_kernel_init_complete",
                "P28Z BOOT 04 runtime_scheduler_ready",
                "P28Z BOOT 05 gx_main_invoke",
                "P28Z BOOT 06 desktop_init_complete",
                "P28Z APP 01 gx_main_entered",
                "P28Z APP 00 gx_main_entry_raw",
                "P28Z APP 02 initial_render_pass",
                "P28Z APP 03 project_open_request_observed",
                "P28Z APP 04 project_open_entry",
                "P28Z PROJECT state=load_started",
                "P28Z PROJECT state=loaded",
                "P28Z PROJECT state=refresh_started",
                "P28Z PROJECT state=ready",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_REQUEST_ACCEPTED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_FILES_LOADED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_CANDIDATE_ALLOCATED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_REFRESH_STARTED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_VALIDATED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_COMMIT_STARTED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_ACTIVE_PUBLISHED",
                "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_READY",
                "P28Z APP 05 project_open_return",
                "P28Z APP 06 project_ready",
                "P28Z APP 07 debugger_launch_request",
                "P28Z APP 08 debugger_launch_processed",
                "DEVELOPER_STUDIO_PHASE28Q_BEGIN",
                "DEVELOPER_STUDIO_PHASE28Q_APP_LAUNCH_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_PROJECT_OPEN_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_DEBUG_START_PASS",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=intent result=DEBUG_START_INTENT_RECEIVED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=request_validation result=DEBUG_START_REQUEST_OWNERSHIP_CAPTURED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START_BOUNDARY stage=dirty_document_check_return result=DEBUG_START_PROJECT_DOCUMENTS_CLEAN",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START_BOUNDARY stage=build_admission_accepted result=DEBUG_START_BUILD_ADMISSION_ACCEPTED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START_BOUNDARY stage=build_controller_start_return result=DEBUG_START_BUILD_CONTROLLER_ACCEPTED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=build_submission result=DEBUG_START_BUILD_REQUEST_ACCEPTED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=request_ownership result=DEBUG_START_PROJECT_AND_BUILD_CURRENT",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=artifact_validation result=DEBUG_START_ARTIFACT_VALID",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=begin_session_return result=DEBUG_START_BEGIN_SESSION_RETURNED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=build_poll_return result=DEBUG_START_BUILD_POLL_SESSION_RETURNED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=main_loop_after_build_poll result=DEBUG_START_MAIN_LOOP_AFTER_BUILD_POLL",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=client_poll_entry result=DEBUG_START_CLIENT_DEBUG_POLL_ENTERED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=client_poll_return result=DEBUG_START_CLIENT_DEBUG_POLL_RETURNED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=phase28q_wait_entry result=DEBUG_START_PHASE28Q_WAIT_ENTERED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START_SERVER event=service_registration result=DEBUG_START_SERVICE_HANDLE_REGISTERED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START_SERVER event=start_api_entry result=SERVER_RECEIVED_REQUEST",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START_SERVER event=server_admission result=DEBUG_START_SERVER_ADMITTED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START_SERVER event=target_creation result=DEBUG_START_EXECUTION_OWNER_CREATED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START_SERVER event=first_dispatch result=DEBUG_START_ENTRY_DISPATCH_RETURNED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START_SERVER event=release_command_consumed result=DEBUG_START_RELEASE_COMMAND_RECEIVED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START_SERVER event=first_execution_dispatch result=DEBUG_START_FIRST_EXECUTION_DISPATCH_RETURNED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START_SERVER event=running_publication result=DEBUG_START_AUTHORITATIVE_RUNNING",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=client_running_observed result=DEBUG_START_CLIENT_RUNNING_OBSERVED",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=running_publication result=DEBUG_START_AUTHORITATIVE_RUNNING_READY",
                "DEVELOPER_STUDIO_PHASE29F_DEBUG_START event=phase28q_running_observed result=DEBUG_START_PHASE28Q_RUNNING_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_RUNNING_PASS"
            )
            if ($Phase29GBeginDebugReturnOnly) {
                $requiredMarkers += @(
                    'DEVELOPER_STUDIO_PHASE29H_CONTEXT boundary=build_complete',
                    'DEVELOPER_STUDIO_PHASE29D_STARTUP_SENTINEL_DECISION app=1 generation=1 fixture=present diagnostic=phase28q',
                    'DEVELOPER_STUDIO_PHASE29H_CONTEXT boundary=symbol_read',
                    'DEVELOPER_STUDIO_PHASE29H_SYMBOL_SNAPSHOT mapper_generation=',
                    'DEVELOPER_STUDIO_PHASE29H_SYMBOL_ELF elf_valid=1 elf_class=2 elf_type=2 machine=62',
                    'DEVELOPER_STUDIO_PHASE29H_SYMBOL_DWARF line_offset=',
                    'DEVELOPER_STUDIO_PHASE29H_CONTEXT boundary=symbol_snapshot',
                    'DEVELOPER_STUDIO_PHASE29H_CONTEXT boundary=breakpoint_mapping_read',
                    'DEVELOPER_STUDIO_PHASE29H_CONTEXT boundary=breakpoint_mapping',
                    'DEVELOPER_STUDIO_PHASE29H_CONTEXT boundary=debug_start_handoff_read',
                    'DEVELOPER_STUDIO_PHASE29H_CONTEXT boundary=server_start_handoff',
                    "DEVELOPER_STUDIO_PHASE29G_SOURCE_ROOT_ASSOCIATION",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_BEGIN_ENTRY",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_SYMBOL_INITIALIZATION_ENTER",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_SYMBOL_INITIALIZATION_RETURN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_BREAKPOINT_BINDING_RETURN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_START_API_CALL",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_START_API_RETURN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_POST_START_STATE_BEGIN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_EXECUTABLE_MODULE_REGISTRATION_RETURN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_SERVER_RELEASE_CALLBACK_RETURN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_RELEASE_API_RETURN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_SERVER_RUNNING_CONFIRMED",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_CLIENT_RUNNING_PUBLICATION_RETURN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_SESSION_STATE_PUBLICATION_RETURN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_READINESS_STATE_PUBLICATION_RETURN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_UI_STATUS_HOST_LOG_RETURN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_PRE_RETURN",
                    "DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_BEGIN_DEBUG_SESSION_RETURN result=success"
                )
                foreach ($boundary in @('build_complete', 'symbol_read', 'symbol_snapshot',
                    'breakpoint_mapping_read', 'breakpoint_mapping', 'debug_start_handoff_read',
                    'server_start_handoff')) {
                    $requiredMarkers += "DEVELOPER_STUDIO_PHASE29H_TARGET boundary=$boundary"
                    $requiredMarkers += "DEVELOPER_STUDIO_PHASE29H_PATH boundary=$boundary part=1/"
                    $requiredMarkers += "DEVELOPER_STUDIO_PHASE29H_SIZE boundary=$boundary"
                    $requiredMarkers += "DEVELOPER_STUDIO_PHASE29H_HASH boundary=$boundary"
                }
            }
            if (-not $Phase29FDebugStartOnly) {
                $requiredMarkers += @(
                # The product marker is UI_PAUSE_REQUEST_PASS. Keep the
                # acceptance gate aligned with the emitted lifecycle event.
                "DEVELOPER_STUDIO_PHASE28Q_UI_PAUSE_REQUEST_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_PAUSE_REQUEST_ACCEPT_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_USER_PAUSE_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_CONTEXT_CAPTURE_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_CALL_STACK_PASS",
                "DEVELOPER_STUDIO_PHASE29A_STOP_MAPPING_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_CONTINUE_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_RUNNING_AFTER_CONTINUE_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_SECOND_PAUSE_PASS",
                # Phase 28S established that live progress is unavailable in
                # this freestanding proof environment; require the truthful
                # capability marker rather than manufacturing a PASS.
                "DEVELOPER_STUDIO_PHASE28Q_PROGRESS_NOT_LIVE",
                "DEVELOPER_STUDIO_PHASE28Q_NEW_STOP_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_CONTINUE_SECOND_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_FINAL_RESULT_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_NO_SKIP_DUPLICATE_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_PHASE28P_REGRESSION_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_CLEANUP_PASS",
                "DEVELOPER_STUDIO_PHASE28Q_PASS"
                )
            }
        }
        if ($Phase29ISentinelOnly -or $Phase29LOwnershipGate) {
            $requiredMarkers += @(
                'P28Z BOOT 01 native_loader_entered',
                'P28Z BOOT 02 kernel_entry',
                'P28Z BOOT 03 early_kernel_init_complete',
                'P28Z BOOT 04 runtime_scheduler_ready',
                'P28Z BOOT 05 gx_main_invoke',
                'P28Z BOOT 06 desktop_init_complete',
                'P28Z APP 00 gx_main_entry_raw',
                'P28Z APP 01 gx_main_entered',
                'DEVELOPER_STUDIO_PHASE29I_SENTINEL_FS_READY readiness=ready boundary=loaded_application_image expected_mount=/',
                'DEVELOPER_STUDIO_PHASE29I_SENTINEL_MOUNT_READY mount=/ identity=containing_loaded_application_volume status=authoritative',
                'DEVELOPER_STUDIO_PHASE29I_SENTINEL_PATH_NORMALIZED result=valid path=/Apps/DeveloperStudio/.phase28q-diagnostic',
                'DEVELOPER_STUDIO_PHASE29I_SENTINEL_STAT result=found gx_result=0 path=/Apps/DeveloperStudio/.phase28q-diagnostic',
                'DEVELOPER_STUDIO_PHASE29I_SENTINEL_READ result=found gx_result=0 path=/Apps/DeveloperStudio/.phase28q-diagnostic',
                'DEVELOPER_STUDIO_PHASE29I_SENTINEL_FILE_FOUND result=found type=regular content=exact',
                'DEVELOPER_STUDIO_PHASE29I_SENTINEL_ACCEPTED reason=SENTINEL_PRESENT',
                'DEVELOPER_STUDIO_PHASE29I_SENTINEL_DIAGNOSTIC_MODE enabled=1 result=accepted',
                'DEVELOPER_STUDIO_PHASE29D_STARTUP_SENTINEL_DECISION app=1 generation=1 fixture=present',
                'DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_REQUEST_ACCEPTED worker=sync state=load_started'
            )
        }
        if ($Phase29EManifestOnly) {
            $requiredMarkers += "DEVELOPER_STUDIO_PHASE28V_EVENT_DEBUG_START_REQUEST_ISSUED"
        }
        if ($Phase29COnly -or $Phase28QOnly -or $Phase29ISentinelOnly) {
            $requiredMarkers += @(
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_APPLICATION_CREATED",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_GENERATION_INITIALIZED",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_SENTINEL_DECISION",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_DIAGNOSTIC_MODE_DECIDED",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_WORKSPACE_CONTROLLER_READY",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_OUTPUT_SERVICE_READY",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_FIRST_FRAME_RENDERED",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_EVENT_LOOP_ENTERED",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_EVENT_LOOP_FIRST_ITERATION",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_STARTUP_PUMP_ENTERED",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_REQUEST_CREATED",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_REQUEST_SUBMITTED",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_PHASE29C_ACCEPTED",
                "DEVELOPER_STUDIO_PHASE29D_STARTUP_REQUEST_HANDOFF_COMPLETE"
            )
        }
        $missingMarkers = @($requiredMarkers | Where-Object { $serial -notmatch [regex]::Escape($_) })
        if ($Phase29ISentinelOnly -or $Phase29LOwnershipGate) {
            $requiredDebugconMarkers = @(
                'P29J GUEST 01 uefi_loader_entry',
                'P29J GUEST 02 kernel_image_loaded',
                'P29J GUEST 03 exit_boot_services_complete',
                'P29J GUEST 04 kernel_handoff_invoke',
                'P29J GUEST 05 kernel_entry_before_uart',
                'P29J GUEST 06 kernel_uart_initialized',
                'P29J GUEST 07 native_loader_dispatch_ready',
                'P29J GUEST 08 gx_main_invoke'
            )
            foreach ($debugconMarker in $requiredDebugconMarkers) {
                if (!$debugcon.Contains($debugconMarker)) { $missingMarkers += "debugcon:$debugconMarker" }
            }
            if (!$sawSerialByte -or $serial.Length -eq 0) { $missingMarkers += 'serial output file had no bytes' }
            if ($serial -notmatch 'BdsDxe: starting Boot') { $missingMarkers += 'firmware boot-selection serial marker' }
            if ($classification -ne 'NATIVE_LOADER_REACHED') { $missingMarkers += "P29J boot classification=$classification" }
            $loadStartedLines = @($serial -split "`r?`n" | Where-Object {
                $_ -match 'DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_REQUEST_ACCEPTED .*state=load_started .*path=/P28Q'
            })
            if ($loadStartedLines.Count -ne 1) {
                $missingMarkers += "Phase29C project load_started count=$($loadStartedLines.Count)"
            }
            if ($serial -match 'DEVELOPER_STUDIO_PHASE29I_SENTINEL_(FS_NOT_READY|FILE_NOT_FOUND|LOOKUP_ERROR|PATH_NORMALIZATION_ERROR)') {
                $missingMarkers += "Phase29I sentinel decision did not enable diagnostic mode"
            }
        }
        if ($Phase29COnly -or $Phase28QOnly -or $Phase29ISentinelOnly) {
            $startupRequestMarkers = @($serial -split "`r?`n" | Where-Object {
                $_ -match 'DEVELOPER_STUDIO_PHASE29D_STARTUP_(REQUEST_CREATED|REQUEST_SUBMITTED|PHASE29C_ACCEPTED|REQUEST_HANDOFF_COMPLETE) '
            })
            $startupRequestCreated = @($startupRequestMarkers | Where-Object { $_ -match 'STARTUP_REQUEST_CREATED ' })
            $startupRequestSubmitted = @($startupRequestMarkers | Where-Object { $_ -match 'STARTUP_REQUEST_SUBMITTED ' })
            $phase29cAccepted = @($startupRequestMarkers | Where-Object { $_ -match 'STARTUP_PHASE29C_ACCEPTED ' })
            $startupHandoffComplete = @($startupRequestMarkers | Where-Object { $_ -match 'STARTUP_REQUEST_HANDOFF_COMPLETE ' })
            if ($startupRequestCreated.Count -ne 1 -or $startupRequestSubmitted.Count -ne 1 -or
                $phase29cAccepted.Count -ne 1 -or $startupHandoffComplete.Count -ne 1) {
                $missingMarkers += "Phase29D one-shot request count created=$($startupRequestCreated.Count) submitted=$($startupRequestSubmitted.Count) accepted=$($phase29cAccepted.Count) handed_off=$($startupHandoffComplete.Count)"
            } else {
                $identityLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29D_STARTUP_(APPLICATION_CREATED|GENERATION_INITIALIZED|SENTINEL_DECISION|FIRST_FRAME_RENDERED|EVENT_LOOP_FIRST_ITERATION|STARTUP_PUMP_ENTERED|REQUEST_CREATED|REQUEST_SUBMITTED|PHASE29C_ACCEPTED|REQUEST_HANDOFF_COMPLETE) '
                })
                $identities = @($identityLines | ForEach-Object {
                    if ($_ -match 'app=(\d+) generation=(\d+)') { "$($Matches[1]):$($Matches[2])" }
                } | Sort-Object -Unique)
                $requestGeneration = $null
                if ($startupRequestCreated[0] -match 'request=(\d+)') { $requestGeneration = [int64]$Matches[1] }
                if ($identities.Count -ne 1 -or !$requestGeneration -or
                    $startupRequestCreated[0] -notmatch 'fixture=present' -or
                    $startupRequestCreated[0] -notmatch 'path=/P28Q' -or
                    $requestGeneration -ne [int64]$identities[0].Split(':')[1] -or
                    $phase29cAccepted[0] -notmatch 'project_request=\d+') {
                    $missingMarkers += "Phase29D owner/generation/request handoff identity mismatch"
                }
            }
            if ($serial -match 'DEVELOPER_STUDIO_PHASE29D_STARTUP_REENTRY_REJECTED') {
                $missingMarkers += "Phase29D rejected a live startup re-entry"
            }

            if ($Phase29COnly) {
                $phase29kLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29K_PROJECT_TX_STAGE '
                })
                $phase29kResults = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29K_PROJECT_TX_RESULT '
                })
                $phase29kStateLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29K_PROJECT_TX_STATE '
                })
                $phase29kIdentityLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29K_PROJECT_TX_IDENTITY '
                })
                $phase29kManifestLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29K_PROJECT_TX_MANIFEST '
                })
                $phase29kCountLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29K_PROJECT_TX_COUNTS '
                })
                $expectedTransactionStages = @(
                    'load_started', 'loaded', 'candidate_allocated', 'refresh_started',
                    'validated', 'committing', 'active', 'ready'
                )
                $actualTransactionStages = @($phase29kLines | ForEach-Object {
                    if ($_ -match ' state=([^ ]+) ') { $Matches[1] }
                })
                if ($phase29kLines.Count -ne $expectedTransactionStages.Count -or
                    ($actualTransactionStages -join ',') -ne ($expectedTransactionStages -join ',')) {
                    $missingMarkers += "Phase29K transaction stages expected=$($expectedTransactionStages -join ',') actual=$($actualTransactionStages -join ',') count=$($phase29kLines.Count)"
                }
                if ($phase29kResults.Count -ne 1) {
                    $missingMarkers += "Phase29K transaction result count=$($phase29kResults.Count)"
                }
                $transactionIdentities = @($phase29kLines | ForEach-Object {
                    if ($_ -match ' tx=(\d+) tx_generation=(\d+).* request=(\d+) request_generation=(\d+)') {
                        "$($Matches[1]):$($Matches[2]):$($Matches[3]):$($Matches[4])"
                    }
                } | Sort-Object -Unique)
                $candidateIdentities = @($phase29kStateLines | ForEach-Object {
                    if ($_ -match ' candidate=(\d+) candidate_generation=(\d+)') {
                        "$($Matches[1]):$($Matches[2])"
                    }
                } | Sort-Object -Unique)
                if ($transactionIdentities.Count -ne 1 -or $candidateIdentities.Count -ne 1) {
                    $missingMarkers += "Phase29K transaction/candidate ownership changed transactions=$($transactionIdentities.Count) candidates=$($candidateIdentities.Count)"
                }
                if ($phase29kLines.Count -gt 0 -and $phase29kStateLines.Count -eq $expectedTransactionStages.Count) {
                    $loadStartedLines = @($phase29kLines | Where-Object { $_ -match ' state=load_started ' })
                    $loadedLines = @($phase29kLines | Where-Object { $_ -match ' state=loaded ' })
                    $readyLines = @($phase29kLines | Where-Object { $_ -match ' state=ready ' })
                    if ($loadStartedLines.Count -ne 1 -or $loadedLines.Count -ne 1 -or $readyLines.Count -ne 1) {
                        $missingMarkers += "Phase29K owner-stage counts load_started=$($loadStartedLines.Count) loaded=$($loadedLines.Count) ready=$($readyLines.Count)"
                    }
                    if ($phase29kLines -match ' state=failed ' -or $phase29kLines -match ' reentries=[1-9]') {
                        $missingMarkers += "Phase29K recorded a failed transaction stage or re-entry"
                    }
                    if ($phase29kIdentityLines.Count -ne $expectedTransactionStages.Count -or
                        @($phase29kIdentityLines | Where-Object {
                            $_ -notmatch 'owner_pointer=1 tx_id=1 tx_generation=1 request_id=1 request_generation=1 candidate_id=1 candidate_generation=1'
                        }).Count -ne 0) {
                        $missingMarkers += "Phase29K transaction/request/candidate owner identity mismatch count=$($phase29kIdentityLines.Count)"
                    }
                    if (@($phase29kLines | Where-Object {
                        $_ -notmatch ' caller=phase28q_startup_pump '
                    }).Count -ne 0) {
                        $missingMarkers += "Phase29K transaction caller was not the one-shot startup pump"
                    }
                    if ($phase29kManifestLines.Count -ne 1 -or
                        $phase29kManifestLines[0] -notmatch ' role=application path=/P28Q/app/app\.json project_metadata_path=/P28Q/guidexos\.project') {
                        $missingMarkers += "Phase29K manifest evidence count/path/role mismatch count=$($phase29kManifestLines.Count)"
                    }
                    $readyOwnerLines = @($serial -split "`r?`n" | Where-Object {
                        $_ -match 'DEVELOPER_STUDIO_PHASE29K_PROJECT_TX_OWNER .* state=ready '
                    })
                    if ($readyOwnerLines.Count -ne 1 -or
                        $readyOwnerLines[0] -notmatch 'in_progress=1 tx_active=1 owner_matches=1 result=none') {
                        $missingMarkers += "Phase29K ready stage did not retain active transaction ownership until settlement"
                    }
                }
                if ($phase29kResults.Count -eq 1 -and
                    $phase29kResults[0] -notmatch ' state=ready accepted=1 result=none reentries=0 max_entry_depth=1 load_in_progress=0 active_generation=[1-9]\d*') {
                    $missingMarkers += "Phase29K transaction result did not prove single-owner ready settlement: $($phase29kResults[0])"
                }
                if ($phase29kCountLines.Count -ne 1 -or
                    $phase29kCountLines[0] -notmatch 'manifest_validations=1 load_stages=8 refresh_count=1 commit_count=1') {
                    $missingMarkers += "Phase29K transaction count result mismatch count=$($phase29kCountLines.Count)"
                }
            }

            if ($Phase29LOwnershipGate) {
                $p29lOwnerLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29L_OWNER checkpoint='
                })
                $expectedP29lCheckpoints = @(
                    'request_accepted', 'transaction_created', 'load_started', 'metadata_validated',
                    'manifest_validated', 'loaded', 'candidate_created', 'refresh_started',
                    'before_refresh', 'after_refresh', 'commit_starting', 'before_commit',
                    'after_commit', 'active_published', 'ready', 'transaction_release',
                    'transaction_released'
                )
                $actualP29lCheckpoints = @($p29lOwnerLines | ForEach-Object {
                    if ($_ -match 'checkpoint=([^ ]+) ') { $Matches[1] }
                })
                if (@($p29lOwnerLines | Where-Object { $_ -match 'TRACE_OVERFLOW' }).Count -ne 0 -or
                    $serial -match 'DEVELOPER_STUDIO_PHASE29L_TRACE_OVERFLOW') {
                    $missingMarkers += 'Phase29L reserved critical trace budget overflowed'
                }
                foreach ($checkpoint in $expectedP29lCheckpoints) {
                    $checkpointLines = @($p29lOwnerLines | Where-Object {
                        $_ -match ("checkpoint={0} " -f [regex]::Escape($checkpoint))
                    })
                    if ($checkpointLines.Count -ne 1) {
                        $missingMarkers += "Phase29L checkpoint $checkpoint count=$($checkpointLines.Count)"
                    }
                }
                $actualMainP29lCheckpoints = @($actualP29lCheckpoints | Where-Object {
                    $_ -in $expectedP29lCheckpoints
                })
                if (($actualMainP29lCheckpoints -join ',') -ne ($expectedP29lCheckpoints -join ',')) {
                    $missingMarkers += "Phase29L checkpoint order expected=$($expectedP29lCheckpoints -join ',') actual=$($actualMainP29lCheckpoints -join ',')"
                }
                $p29lObserverCallbacks = @($actualP29lCheckpoints | Where-Object { $_ -eq 'observer_callback' }).Count
                $p29lObserverReturns = @($actualP29lCheckpoints | Where-Object { $_ -eq 'observer_return' }).Count
                if ($p29lObserverCallbacks -ne 8 -or $p29lObserverReturns -ne 8) {
                    $missingMarkers += "Phase29L observer callback/return counts callback=$p29lObserverCallbacks return=$p29lObserverReturns"
                }
                $p29lRequestLines = @($serial -split "`r?`n" | Where-Object { $_ -match 'DEVELOPER_STUDIO_PHASE29L_REQUEST cp=' })
                $p29lTransactionLines = @($serial -split "`r?`n" | Where-Object { $_ -match 'DEVELOPER_STUDIO_PHASE29L_TRANSACTION cp=' })
                $p29lCandidateLines = @($serial -split "`r?`n" | Where-Object { $_ -match 'DEVELOPER_STUDIO_PHASE29L_CANDIDATE cp=' })
                $p29lCandidateProjectLines = @($serial -split "`r?`n" | Where-Object { $_ -match 'DEVELOPER_STUDIO_PHASE29L_CANDIDATE_PROJECT cp=' })
                $p29lCandidateProjectIdExpectedLines = @($serial -split "`r?`n" | Where-Object { $_ -match 'DEVELOPER_STUDIO_PHASE29L_CANDIDATE_PROJECT_ID_EXPECTED cp=' })
                $p29lCandidateProjectIdActualLines = @($serial -split "`r?`n" | Where-Object { $_ -match 'DEVELOPER_STUDIO_PHASE29L_CANDIDATE_PROJECT_ID_ACTUAL cp=' })
                $p29lRefreshActiveLines = @($serial -split "`r?`n" | Where-Object { $_ -match 'DEVELOPER_STUDIO_PHASE29L_REFRESH_ACTIVE cp=' })
                $p29lActiveExpectedLines = @($serial -split "`r?`n" | Where-Object { $_ -match 'DEVELOPER_STUDIO_PHASE29L_ACTIVE_ID cp=' })
                $p29lActiveActualLines = @($serial -split "`r?`n" | Where-Object { $_ -match 'DEVELOPER_STUDIO_PHASE29L_ACTIVE_ID_ACTUAL cp=' })
                foreach ($recordCount in @($p29lRequestLines.Count, $p29lTransactionLines.Count,
                    $p29lCandidateLines.Count, $p29lCandidateProjectLines.Count,
                    $p29lCandidateProjectIdExpectedLines.Count, $p29lCandidateProjectIdActualLines.Count,
                    $p29lRefreshActiveLines.Count, $p29lActiveExpectedLines.Count,
                    $p29lActiveActualLines.Count)) {
                    if ($recordCount -ne $p29lOwnerLines.Count) {
                        $missingMarkers += "Phase29L tuple record count expected=$($p29lOwnerLines.Count) actual=$recordCount"
                    }
                }
                foreach ($line in @($p29lOwnerLines) + @($p29lRequestLines) + @($p29lTransactionLines) +
                                  @($p29lCandidateLines) + @($p29lCandidateProjectLines) + @($p29lRefreshActiveLines) +
                                  @($p29lCandidateProjectIdExpectedLines) + @($p29lCandidateProjectIdActualLines) +
                                  @($p29lActiveExpectedLines) + @($p29lActiveActualLines)) {
                    if ($line.Length -gt 240) { $missingMarkers += "Phase29L guest log line exceeded 240 characters length=$($line.Length)" }
                }
                foreach ($ownerLine in $p29lOwnerLines) {
                    if ($ownerLine -notmatch 'checkpoint=([^ ]+) state=([^ ]+) result=([^ ]+) tx_active=([01]) in_progress=([01]) committed=([01]) commits=(\d+) releases=(\d+)') {
                        $missingMarkers += "Phase29L owner tuple was not parseable: $ownerLine"
                        continue
                    }
                    $checkpoint = $Matches[1]
                    $state = $Matches[2]
                    $ownerResult = $Matches[3]
                    $transactionActiveValue = $Matches[4]
                    $inProgressValue = $Matches[5]
                    $committedValue = $Matches[6]
                    $commitCountValue = [int]$Matches[7]
                    $releaseCountValue = [int]$Matches[8]
                    if ($checkpoint -eq 'transaction_released') {
                        if ($ownerResult -ne 'TRANSACTION_NOT_ACTIVE' -or $transactionActiveValue -ne '0' -or
                            $inProgressValue -ne '0' -or $releaseCountValue -ne 1) {
                            $missingMarkers += "Phase29L release settlement mismatch: $ownerLine"
                        }
                    } elseif ($ownerResult -ne 'CURRENT') {
                        $missingMarkers += "Phase29L ownership invalidated at checkpoint=$checkpoint reason=$ownerResult"
                    }
                    if ($checkpoint -eq 'before_commit' -and $commitCountValue -ne 0) {
                        $missingMarkers += 'Phase29L pre-commit checkpoint observed a prior commit'
                    }
                    if ($checkpoint -in @('after_commit', 'active_published', 'ready', 'transaction_release') -and
                        ($committedValue -ne '1' -or $commitCountValue -ne 1)) {
                        $missingMarkers += "Phase29L committed state/count mismatch at checkpoint=$checkpoint"
                    }
                    $tupleKey = "cp={0} state={1} " -f [regex]::Escape($checkpoint), [regex]::Escape($state)
                    $requestLine = @($p29lRequestLines | Where-Object { $_ -match $tupleKey })
                    $transactionLine = @($p29lTransactionLines | Where-Object { $_ -match $tupleKey })
                    $candidateLine = @($p29lCandidateLines | Where-Object { $_ -match $tupleKey })
                    $candidateProjectLine = @($p29lCandidateProjectLines | Where-Object { $_ -match $tupleKey })
                    $candidateProjectIdExpectedLine = @($p29lCandidateProjectIdExpectedLines | Where-Object { $_ -match $tupleKey })
                    $candidateProjectIdActualLine = @($p29lCandidateProjectIdActualLines | Where-Object { $_ -match $tupleKey })
                    $refreshActiveLine = @($p29lRefreshActiveLines | Where-Object { $_ -match $tupleKey })
                    $activeExpectedLine = @($p29lActiveExpectedLines | Where-Object { $_ -match $tupleKey })
                    $activeActualLine = @($p29lActiveActualLines | Where-Object { $_ -match $tupleKey })
                    if ($requestLine.Count -ne 1 -or $transactionLine.Count -ne 1 -or $candidateLine.Count -ne 1 -or
                        $candidateProjectLine.Count -ne 1 -or $candidateProjectIdExpectedLine.Count -ne 1 -or
                        $candidateProjectIdActualLine.Count -ne 1 -or $refreshActiveLine.Count -ne 1 -or
                        $activeExpectedLine.Count -ne 1 -or $activeActualLine.Count -ne 1) {
                        $missingMarkers += "Phase29L tuple was incomplete at checkpoint=$checkpoint"
                        continue
                    }
                    $requestMatch = [regex]::Match($requestLine[0], 'id=(\d+)/(\d+) arg=(\d+) gen=(\d+)/(\d+)')
                    if (!$requestMatch.Success -or $requestMatch.Groups[1].Value -ne $requestMatch.Groups[2].Value -or
                        $requestMatch.Groups[2].Value -ne $requestMatch.Groups[3].Value -or
                        $requestMatch.Groups[4].Value -ne $requestMatch.Groups[5].Value) {
                        $missingMarkers += "Phase29L request ownership tuple mismatch at checkpoint=$checkpoint"
                    }
                    $transactionMatch = [regex]::Match($transactionLine[0], 'id=(\d+)/(\d+) gen=(\d+)/(\d+) ptr=1')
                    if (!$transactionMatch.Success -or $transactionMatch.Groups[1].Value -ne $transactionMatch.Groups[2].Value -or
                        $transactionMatch.Groups[3].Value -ne $transactionMatch.Groups[4].Value) {
                        $missingMarkers += "Phase29L transaction ownership tuple mismatch at checkpoint=$checkpoint"
                    }
                    $candidateMatch = [regex]::Match($candidateLine[0], 'id=(\d+)/(\d+) gen=(\d+)/(\d+)')
                    if (!$candidateMatch.Success -or $candidateMatch.Groups[1].Value -ne $candidateMatch.Groups[2].Value -or
                        $candidateMatch.Groups[3].Value -ne $candidateMatch.Groups[4].Value) {
                        $missingMarkers += "Phase29L candidate ownership tuple mismatch at checkpoint=$checkpoint"
                    }
                    $candidateProjectMatch = [regex]::Match($candidateProjectLine[0], 'gen=(\d+)/(\d+) match=1')
                    if (!$candidateProjectMatch.Success -or $candidateProjectMatch.Groups[1].Value -ne $candidateProjectMatch.Groups[2].Value) {
                        $missingMarkers += "Phase29L candidate project generation mismatch at checkpoint=$checkpoint"
                    }
                    $candidateProjectIdExpectedMatch = [regex]::Match($candidateProjectIdExpectedLine[0], 'id=(\S+)$')
                    $candidateProjectIdActualMatch = [regex]::Match($candidateProjectIdActualLine[0], 'id=(\S+) match=1$')
                    if (!$candidateProjectIdExpectedMatch.Success -or !$candidateProjectIdActualMatch.Success -or
                        $candidateProjectIdExpectedMatch.Groups[1].Value -ne $candidateProjectIdActualMatch.Groups[1].Value) {
                        $missingMarkers += "Phase29L candidate project ID mismatch at checkpoint=$checkpoint"
                    }
                    $refreshActiveMatch = [regex]::Match($refreshActiveLine[0],
                        'refresh=(\d+)/(\d+) active=(\d+)/(\d+) match=1')
                    if (!$refreshActiveMatch.Success -or $refreshActiveMatch.Groups[1].Value -ne $refreshActiveMatch.Groups[2].Value) {
                        $missingMarkers += "Phase29L refresh/active tuple mismatch at checkpoint=$checkpoint"
                    } elseif ($committedValue -eq '1' -and
                        ($refreshActiveMatch.Groups[3].Value -ne $candidateProjectMatch.Groups[2].Value -or
                         $refreshActiveMatch.Groups[4].Value -ne $candidateProjectMatch.Groups[2].Value)) {
                        $missingMarkers += "Phase29L post-commit active generation does not match the committed candidate at checkpoint=$checkpoint"
                    }
                    $activeExpectedMatch = [regex]::Match($activeExpectedLine[0], 'expected=(\S+)$')
                    $activeActualMatch = [regex]::Match($activeActualLine[0], 'actual=(\S+)$')
                    if (!$activeExpectedMatch.Success -or !$activeActualMatch.Success) {
                        $missingMarkers += "Phase29L active project ID tuple was not parseable at checkpoint=$checkpoint"
                    } elseif ($activeExpectedMatch.Groups[1].Value -ne $activeActualMatch.Groups[1].Value) {
                        $missingMarkers += "Phase29L active project ID changed at checkpoint=$checkpoint"
                    }
                }
                $p29lOwnerFailureLines = @($p29lOwnerLines | Where-Object {
                    $_ -match 'result=(?!CURRENT|TRANSACTION_NOT_ACTIVE)'
                })
                if ($p29lOwnerFailureLines.Count -ne 0) {
                    $missingMarkers += "Phase29L non-current ownership results count=$($p29lOwnerFailureLines.Count)"
                }
            }

            if ($Phase28QOnly -and -not $Phase29ISentinelOnly -and -not $Phase29COnly) {
                $phase29fMarkers = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29F_DEBUG_START (event=intent|event=request_validation|event=build_submission|event=request_ownership|event=artifact_validation|event=service_lookup|event=service_handoff|event=startup_handshake|event=client_running_observed|event=running_publication|event=phase28q_running_observed) ' -or
                    $_ -match 'DEVELOPER_STUDIO_PHASE29F_DEBUG_START_SERVER event=(service_registration|start_api_entry|server_admission|target_creation|first_dispatch|release_command_consumed|first_execution_dispatch|running_publication) '
                })
                $requestIntent = @($phase29fMarkers | Where-Object { $_ -match 'DEBUG_START event=intent ' })
                $startEntries = @($phase29fMarkers | Where-Object { $_ -match 'DEBUG_START_SERVER event=start_api_entry ' })
                $admissions = @($phase29fMarkers | Where-Object { $_ -match 'DEBUG_START_SERVER event=server_admission result=DEBUG_START_SERVER_ADMITTED ' })
                $ownerCreates = @($phase29fMarkers | Where-Object { $_ -match 'DEBUG_START_SERVER event=target_creation result=DEBUG_START_EXECUTION_OWNER_CREATED ' })
                $firstDispatches = @($phase29fMarkers | Where-Object { $_ -match 'DEBUG_START_SERVER event=first_dispatch result=DEBUG_START_ENTRY_DISPATCH_RETURNED ' })
                $firstExecutions = @($phase29fMarkers | Where-Object { $_ -match 'DEBUG_START_SERVER event=first_execution_dispatch result=DEBUG_START_FIRST_EXECUTION_DISPATCH_RETURNED ' })
                $runningPublications = @($phase29fMarkers | Where-Object { $_ -match 'DEBUG_START_SERVER event=running_publication result=DEBUG_START_AUTHORITATIVE_RUNNING ' })
                $clientRunning = @($phase29fMarkers | Where-Object { $_ -match 'DEBUG_START event=client_running_observed ' })
                $phase28qRunning = @($phase29fMarkers | Where-Object { $_ -match 'DEBUG_START event=phase28q_running_observed ' })
                if ($requestIntent.Count -ne 1 -or $startEntries.Count -ne 1 -or
                    $admissions.Count -ne 1 -or $ownerCreates.Count -ne 1 -or
                    $firstDispatches.Count -ne 1 -or $firstExecutions.Count -ne 1 -or
                    $runningPublications.Count -ne 1 -or $clientRunning.Count -ne 1 -or
                    $phase28qRunning.Count -ne 1) {
                    $missingMarkers += "Phase29F one-shot start counts intent=$($requestIntent.Count) server_received=$($startEntries.Count) admitted=$($admissions.Count) owner=$($ownerCreates.Count) first_dispatch=$($firstDispatches.Count) first_execution=$($firstExecutions.Count) server_running=$($runningPublications.Count) client_running=$($clientRunning.Count) phase28q_running=$($phase28qRunning.Count)"
                }
                $debugIntent = $requestIntent | Select-Object -First 1
                $serverStart = $startEntries | Select-Object -First 1
                if ($debugIntent -and ($debugIntent -notmatch 'app_generation=(\d+).*project_request=(\d+).*request_generation=(\d+).*startup_request_generation=(\d+)' -or
                    [int64]$Matches[1] -eq 0 -or [int64]$Matches[2] -eq 0 -or
                    [int64]$Matches[3] -eq 0 -or [int64]$Matches[4] -eq 0)) {
                    $missingMarkers += "Phase29F debug intent has incomplete application/project/request ownership"
                }
                if ($serverStart -and $serverStart -notmatch 'handle=0000000000000001 service_generation=0000000000000001') {
                    $missingMarkers += "Phase29F server start did not carry the expected nonzero current service handle/generation"
                }
            }

            if ($Phase29GBeginDebugReturnOnly) {
                $artifactBoundaries = @(
                    'build_complete', 'symbol_read', 'symbol_snapshot',
                    'breakpoint_mapping_read', 'breakpoint_mapping',
                    'debug_start_handoff_read', 'server_start_handoff'
                )
                $artifactIdentity = $null
                foreach ($boundary in $artifactBoundaries) {
                    $boundaryPattern = [regex]::Escape($boundary)
                    $contextLines = @($serial -split "`r?`n" | Where-Object {
                        $_ -match ('DEVELOPER_STUDIO_PHASE29H_CONTEXT boundary=' + $boundaryPattern + ' ')
                    })
                    $targetLines = @($serial -split "`r?`n" | Where-Object {
                        $_ -match ('DEVELOPER_STUDIO_PHASE29H_TARGET boundary=' + $boundaryPattern + ' ')
                    })
                    $sizeLines = @($serial -split "`r?`n" | Where-Object {
                        $_ -match ('DEVELOPER_STUDIO_PHASE29H_SIZE boundary=' + $boundaryPattern + ' ')
                    })
                    $hashLines = @($serial -split "`r?`n" | Where-Object {
                        $_ -match ('DEVELOPER_STUDIO_PHASE29H_HASH boundary=' + $boundaryPattern + ' ')
                    })
                    $pathLines = @($serial -split "`r?`n" | Where-Object {
                        $_ -match ('DEVELOPER_STUDIO_PHASE29H_PATH boundary=' + $boundaryPattern + ' ')
                    })
                    if ($contextLines.Count -ne 1 -or $targetLines.Count -ne 1 -or
                        $sizeLines.Count -ne 1 -or $hashLines.Count -ne 1 -or $pathLines.Count -lt 1) {
                        $missingMarkers += "Phase29H artifact boundary $boundary counts context=$($contextLines.Count) target=$($targetLines.Count) size=$($sizeLines.Count) hash=$($hashLines.Count) path=$($pathLines.Count)"
                        continue
                    }
                    $contextMatch = [regex]::Match($contextLines[0], 'project_id=([^ ]+) project_generation=(\d+) build_operation=(\d+) arch=([^ ]+)$')
                    $targetMatch = [regex]::Match($targetLines[0], 'profile=([^ ]+)$')
                    if (-not $contextMatch.Success -or -not $targetMatch.Success) {
                        $missingMarkers += "Phase29H artifact boundary $boundary ownership tuple is malformed"
                        continue
                    }
                    $projectId = $contextMatch.Groups[1].Value
                    $projectGeneration = [uint64]$contextMatch.Groups[2].Value
                    $buildOperation = [uint64]$contextMatch.Groups[3].Value
                    $architecture = $contextMatch.Groups[4].Value
                    $targetProfile = $targetMatch.Groups[1].Value
                    $sizeMatch = [regex]::Match($sizeLines[0], 'expected=(\d+) observed=(\d+) result=([^ ]+)$')
                    if (-not $sizeMatch.Success) {
                        $missingMarkers += "Phase29H artifact boundary $boundary size tuple is malformed"
                        continue
                    }
                    $expectedSize = [uint64]$sizeMatch.Groups[1].Value
                    $observedSize = [uint64]$sizeMatch.Groups[2].Value
                    $boundaryResult = $sizeMatch.Groups[3].Value
                    $hashMatch = [regex]::Match($hashLines[0], 'expected=([A-Fa-f0-9-]+) observed=([A-Fa-f0-9-]+)$')
                    if (-not $hashMatch.Success) {
                        $missingMarkers += "Phase29H artifact boundary $boundary hash tuple is malformed"
                        continue
                    }
                    $expectedHash = $hashMatch.Groups[1].Value.ToUpperInvariant()
                    $observedHash = $hashMatch.Groups[2].Value.ToUpperInvariant()
                    $pathByPart = @{}
                    $pathPartCount = $null
                    foreach ($pathLine in $pathLines) {
                        $pathMatch = [regex]::Match($pathLine, 'part=(\d+)/(\d+) value=(.*)$')
                        if (-not $pathMatch.Success) {
                            $missingMarkers += "Phase29H artifact boundary $boundary path chunk is malformed"
                            continue
                        }
                        $partIndex = [int]$pathMatch.Groups[1].Value
                        $partCount = [int]$pathMatch.Groups[2].Value
                        if ($null -ne $pathPartCount -and $partCount -ne $pathPartCount) {
                            $missingMarkers += "Phase29H artifact boundary $boundary path chunk totals disagree"
                        }
                        $pathPartCount = $partCount
                        $pathByPart[$partIndex] = $pathMatch.Groups[3].Value
                    }
                    if ($null -eq $pathPartCount -or $pathByPart.Count -ne $pathPartCount) {
                        $missingMarkers += "Phase29H artifact boundary $boundary path chunks incomplete"
                        continue
                    }
                    $pathParts = for ($part = 1; $part -le $pathPartCount; ++$part) { $pathByPart[$part] }
                    $artifactPath = ($pathParts -join '')
                    if ($artifactPath -eq '-') { $artifactPath = '' }
                    $currentIdentity = [PSCustomObject]@{
                        ProjectId = $projectId
                        ProjectGeneration = $projectGeneration
                        BuildOperation = $buildOperation
                        Architecture = $architecture
                        TargetProfile = $targetProfile
                        Path = $artifactPath
                        ExpectedSize = $expectedSize
                        ObservedSize = $observedSize
                        ExpectedHash = $expectedHash
                        ObservedHash = $observedHash
                        Result = $boundaryResult
                    }
                    if ($currentIdentity.ExpectedSize -eq 0 -or
                        $currentIdentity.ExpectedSize -ne $currentIdentity.ObservedSize -or
                        $currentIdentity.ExpectedHash -notmatch '^[A-F0-9]{64}$' -or
                        $currentIdentity.ExpectedHash -ne $currentIdentity.ObservedHash) {
                        $missingMarkers += "Phase29H artifact identity changed at $boundary"
                    }
                    if ($null -eq $artifactIdentity) {
                        $artifactIdentity = $currentIdentity
                    } elseif ($currentIdentity.ProjectId -ne $artifactIdentity.ProjectId -or
                        $currentIdentity.ProjectGeneration -ne $artifactIdentity.ProjectGeneration -or
                        $currentIdentity.BuildOperation -ne $artifactIdentity.BuildOperation -or
                        $currentIdentity.Architecture -ne $artifactIdentity.Architecture -or
                        $currentIdentity.TargetProfile -ne $artifactIdentity.TargetProfile -or
                        $currentIdentity.Path -ne $artifactIdentity.Path -or
                        $currentIdentity.ExpectedSize -ne $artifactIdentity.ExpectedSize -or
                        $currentIdentity.ExpectedHash -ne $artifactIdentity.ExpectedHash) {
                        $missingMarkers += "Phase29H artifact identity tuple changed at $boundary"
                    }
                }
                $symbolSnapshotLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29H_SYMBOL_SNAPSHOT mapper_generation='
                })
                $symbolSnapshotMatch = if ($symbolSnapshotLines.Count -eq 1) {
                    [regex]::Match($symbolSnapshotLines[0], 'mapper_generation=(\d+) project_generation=(\d+) build_operation=(\d+) path=([^ ]+) size=(\d+) sha256=([A-Fa-f0-9]{64})$')
                } else { [regex]::Match('', '(?!)') }
                if ($symbolSnapshotLines.Count -ne 1 -or -not $symbolSnapshotMatch.Success) {
                    $missingMarkers += "Phase29H symbol snapshot identity count or format invalid count=$($symbolSnapshotLines.Count)"
                } elseif ($null -ne $artifactIdentity -and
                    ([uint64]$symbolSnapshotMatch.Groups[1].Value -eq 0 -or
                     [uint64]$symbolSnapshotMatch.Groups[2].Value -ne $artifactIdentity.ProjectGeneration -or
                     [uint64]$symbolSnapshotMatch.Groups[3].Value -ne $artifactIdentity.BuildOperation -or
                     $symbolSnapshotMatch.Groups[4].Value -ne $artifactIdentity.Path -or
                     [uint64]$symbolSnapshotMatch.Groups[5].Value -ne $artifactIdentity.ExpectedSize -or
                     $symbolSnapshotMatch.Groups[6].Value.ToUpperInvariant() -ne $artifactIdentity.ExpectedHash)) {
                    $missingMarkers += 'Phase29H parsed symbol snapshot differs from the completed artifact identity'
                }
                $elfResultLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29H_SYMBOL_ELF '
                })
                $dwarfResultLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29H_SYMBOL_DWARF '
                })
                $elfResultMatch = if ($elfResultLines.Count -eq 1) {
                    [regex]::Match($elfResultLines[0], 'elf_valid=1 elf_class=2 elf_type=2 machine=62 program_headers=(\d+) section_headers=(\d+)$')
                } else { [regex]::Match('', '(?!)') }
                $dwarfResultMatch = if ($dwarfResultLines.Count -eq 1) {
                    [regex]::Match($dwarfResultLines[0], 'line_offset=(\d+) line_size=(\d+) info_offset=(\d+) info_size=(\d+) abbrev_offset=(\d+) abbrev_size=(\d+) cus=(\d+) dies=(\d+)$')
                } else { [regex]::Match('', '(?!)') }
                if ($elfResultLines.Count -ne 1 -or -not $elfResultMatch.Success -or
                    $dwarfResultLines.Count -ne 1 -or -not $dwarfResultMatch.Success) {
                    $missingMarkers += "Phase29H ELF/DWARF parse evidence count or format invalid elf=$($elfResultLines.Count) dwarf=$($dwarfResultLines.Count)"
                }
                $sourceAssociationLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29G_SOURCE_ROOT_ASSOCIATION '
                })
                $sourceAssociationMatch = if ($sourceAssociationLines.Count -eq 1) {
                    [regex]::Match($sourceAssociationLines[0], 'project_generation=(\d+) source_root=src build_root=/P28Q compilation_directory=- candidate=src/helper\.cpp normalized=src/helper\.cpp normalization=contained lookup=success error=none')
                } else { [regex]::Match('', '(?!)') }
                if ($sourceAssociationLines.Count -ne 1 -or -not $sourceAssociationMatch.Success) {
                    $missingMarkers += "Phase29H source association count or identity invalid count=$($sourceAssociationLines.Count)"
                } elseif ($null -ne $artifactIdentity -and
                    [uint64]$sourceAssociationMatch.Groups[1].Value -ne $artifactIdentity.ProjectGeneration) {
                    $missingMarkers += 'Phase29H source association project generation differs from the artifact snapshot'
                }
                if ($serial -match 'DEVELOPER_STUDIO_PHASE29H_ARTIFACT_MISMATCH field=(?!none)' -or
                    $serial -match 'DEBUG_START_BREAKPOINT_MAPPING_FAILED error=artifact_changed' -or
                    $serial -match 'DEBUG_START_SYMBOL_ARTIFACT_LOAD_FAILED error=malformed_dwarf') {
                    $missingMarkers += 'Phase29H observed artifact identity mismatch or malformed DWARF before start'
                }

                $phase29gLines = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29G_(BEGIN_DEBUG|SOURCE_ROOT_ASSOCIATION)'
                })
                $returnLines = @($phase29gLines | Where-Object {
                    $_ -match 'BEGIN_DEBUG_SESSION_RETURN result=success '
                })
                if ($returnLines.Count -ne 1) {
                    $missingMarkers += "Phase29G beginDebugSession successful return count=$($returnLines.Count)"
                }
                $requiredOrder = @(
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_START_API_CALL result=entered',
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_START_API_RETURN result=GX_OK',
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_POST_START_STATE_BEGIN result=accepted',
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_EXECUTABLE_MODULE_REGISTRATION_RETURN result=success',
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_SERVER_RELEASE_CALLBACK_ENTER result=entered',
                    'DEVELOPER_STUDIO_PHASE29F_DEBUG_START_SERVER event=running_publication result=DEBUG_START_AUTHORITATIVE_RUNNING',
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_SERVER_RELEASE_CALLBACK_RETURN result=GX_OK',
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_RELEASE_API_RETURN result=GX_OK',
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_SERVER_RUNNING_CONFIRMED result=release_api_GX_OK',
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_CLIENT_RUNNING_PUBLICATION_RETURN result=running',
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_UI_STATUS_HOST_LOG_RETURN result=success',
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_PRE_RETURN result=success',
                    'DEVELOPER_STUDIO_PHASE29G_BEGIN_DEBUG_BEGIN_DEBUG_SESSION_RETURN result=success'
                )
                $lastPosition = -1
                foreach ($requiredPhase29gMarker in $requiredOrder) {
                    $position = $serial.IndexOf($requiredPhase29gMarker, [StringComparison]::Ordinal)
                    if ($position -lt 0 -or $position -le $lastPosition) {
                        $missingMarkers += "Phase29G return-path order failed at $requiredPhase29gMarker"
                        break
                    }
                    $lastPosition = $position
                }
                $mappingPass = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29A_STOP_MAPPING_PASS'
                })
                $mappingFail = @($serial -split "`r?`n" | Where-Object {
                    $_ -match 'DEVELOPER_STUDIO_PHASE29A_STOP_MAPPING_FAIL'
                })
                if (($mappingPass.Count + $mappingFail.Count) -ne 1) {
                    $missingMarkers += "Phase29G first stop mapping attempt count pass=$($mappingPass.Count) fail=$($mappingFail.Count)"
                } else {
                    if ($mappingPass.Count -eq 1) {
                        Write-Host 'phase29g_first_stop_mapping=PASS'
                    } else {
                        Write-Host 'phase29g_first_stop_mapping=FAIL (independent later blocker)'
                    }
                }
            }

            $manifestEvidence = @($serial -split "`r?`n" | Where-Object {
                $_ -match 'DEVELOPER_STUDIO_PHASE29E_MANIFEST path=/P28Q/app/app\.json '
            })
            $manifestGenerationEvidence = @($serial -split "`r?`n" | Where-Object {
                $_ -match 'DEVELOPER_STUDIO_PHASE29E_MANIFEST_GENERATION '
            })
            $manifestReadEvidence = @($serial -split "`r?`n" | Where-Object {
                $_ -match 'DEVELOPER_STUDIO_PHASE29E_MANIFEST_READ '
            })
            $identityIdEvidence = @($serial -split "`r?`n" | Where-Object {
                $_ -match 'DEVELOPER_STUDIO_PHASE29E_IDENTITY project_id_expected='
            })
            $identityDisplayEvidence = @($serial -split "`r?`n" | Where-Object {
                $_ -match 'DEVELOPER_STUDIO_PHASE29E_IDENTITY .*display_name_expected='
            })
            $identitySchemaEvidence = @($serial -split "`r?`n" | Where-Object {
                $_ -match 'DEVELOPER_STUDIO_PHASE29E_IDENTITY schema_expected='
            })
            $identityEntryEvidence = @($serial -split "`r?`n" | Where-Object {
                $_ -match 'DEVELOPER_STUDIO_PHASE29E_IDENTITY entry0_architecture_expected='
            })
            $identityToolchainEvidence = @($serial -split "`r?`n" | Where-Object {
                $_ -match 'DEVELOPER_STUDIO_PHASE29E_IDENTITY entry_point_expected='
            })
            $identityMismatchEvidence = @($serial -split "`r?`n" | Where-Object {
                $_ -match 'DEVELOPER_STUDIO_PHASE29E_MISMATCH '
            })
            if ($manifestEvidence.Count -ne 1 -or $manifestGenerationEvidence.Count -ne 1 -or $manifestReadEvidence.Count -ne 1 -or
                $identityIdEvidence.Count -ne 1 -or $identityDisplayEvidence.Count -ne 1 -or
                $identitySchemaEvidence.Count -ne 1 -or $identityEntryEvidence.Count -ne 1 -or
                $identityToolchainEvidence.Count -ne 1 -or $identityMismatchEvidence.Count -ne 1) {
                $missingMarkers += "Phase29E manifest diagnostic count manifest=$($manifestEvidence.Count) generation=$($manifestGenerationEvidence.Count) read=$($manifestReadEvidence.Count) identity=$($identityIdEvidence.Count)/$($identityDisplayEvidence.Count)/$($identitySchemaEvidence.Count)/$($identityEntryEvidence.Count)/$($identityToolchainEvidence.Count) mismatch=$($identityMismatchEvidence.Count)"
            } else {
                $fixtureManifestPath = Join-Path $phase28qFixtureDirectory 'app/app.json'
                $fixtureProjectPath = Join-Path $phase28qFixtureDirectory 'guidexos.project'
                $fixtureManifest = Get-Content -Raw -LiteralPath $fixtureManifestPath | ConvertFrom-Json
                $fixtureProject = Get-Content -Raw -LiteralPath $fixtureProjectPath | ConvertFrom-Json
                $manifestBytes = (Get-Item -LiteralPath $fixtureManifestPath).Length
                $manifestHash = Get-Fnv1a64Hex $fixtureManifestPath
                $projectBytes = (Get-Item -LiteralPath $fixtureProjectPath).Length
                $projectHash = Get-Fnv1a64Hex $fixtureProjectPath
                $manifestMatch = [regex]::Match($manifestEvidence[0], 'request_id=1 request_generation=(\d+) tx=(\d+) role=application validation_count=1')
                if (!$manifestMatch.Success) {
                    $missingMarkers += 'Phase29E manifest request/candidate generation tuple is malformed'
                } else {
                    $requestGenerationValue = [uint64]$manifestMatch.Groups[1].Value
                    $transactionValue = [uint64]$manifestMatch.Groups[2].Value
                    $generationLine = $manifestGenerationEvidence[0]
                    $generationMatch = [regex]::Match($generationLine, 'tx=(\d+) candidate=(\d+) candidate_generation=(\d+) candidate_project_generation=0 expected_identity_generation=(\d+) parsed_identity_generation=(\d+)')
                    if (!$generationMatch.Success) {
                        $missingMarkers += 'Phase29E manifest generation evidence tuple is malformed'
                    } else {
                        $generationTransactionValue = [uint64]$generationMatch.Groups[1].Value
                        $candidateIdValue = [uint64]$generationMatch.Groups[2].Value
                        $candidateGenerationValue = [uint64]$generationMatch.Groups[3].Value
                        $expectedGenerationValue = [uint64]$generationMatch.Groups[4].Value
                        $parsedGenerationValue = [uint64]$generationMatch.Groups[5].Value
                        if ($transactionValue -eq 0 -or $transactionValue -ne $generationTransactionValue -or
                            $requestGenerationValue -eq 0 -or $candidateIdValue -eq 0 -or $candidateGenerationValue -eq 0 -or
                            $candidateGenerationValue -ne $expectedGenerationValue -or
                            $candidateGenerationValue -ne $parsedGenerationValue) {
                            $missingMarkers += 'Phase29E request and candidate generation namespaces were not independently valid'
                        }
                    }
                }
                if ($manifestReadEvidence[0] -notmatch "project_metadata_size=$projectBytes project_metadata_bytes=$projectBytes project_metadata_hash_fnv1a64=$projectHash manifest_size=$manifestBytes bytes_read=$manifestBytes content_hash_fnv1a64=$manifestHash result_code=none") {
                    $missingMarkers += 'Phase29E manifest or project metadata bytes/hash differ from the staged fixture'
                }
                if ($identityIdEvidence[0] -notmatch ('project_id_expected=' + [regex]::Escape($fixtureProject.projectId) + ' app_id_parsed=' + [regex]::Escape($fixtureManifest.id)) -or
                    $fixtureProject.projectId -ne $fixtureManifest.id) {
                    $missingMarkers += 'Phase29E parsed app ID differs from the staged project/manifest ID'
                }
                if ($identityDisplayEvidence[0] -notmatch ('display_name_expected=' + [regex]::Escape($fixtureProject.displayName) + ' display_name_parsed=' + [regex]::Escape($fixtureManifest.displayName)) -or
                    $fixtureProject.displayName -ne $fixtureManifest.displayName) {
                    $missingMarkers += 'Phase29E parsed display name differs from the staged project/manifest display name'
                }
                $fixtureEntry = @($fixtureManifest.entries)[0]
                if ($identitySchemaEvidence[0] -notmatch 'schema_expected=1 schema_parsed=1 kind_expected=NativeElf kind_parsed=NativeElf entries_expected=1 entries_parsed=1' -or
                    $identityEntryEvidence[0] -notmatch ('entry0_architecture_expected=' + [regex]::Escape($fixtureProject.architecture) + ' entry0_architecture_parsed=' + [regex]::Escape($fixtureEntry.architecture) + ' path_expected=' + [regex]::Escape($fixtureEntry.path) + ' path_parsed=' + [regex]::Escape($fixtureEntry.path)) -or
                    $identityToolchainEvidence[0] -notmatch ('entry_point_expected=' + [regex]::Escape($fixtureProject.entryPoint) + ' entry_point_parsed=' + [regex]::Escape($fixtureEntry.entryPoint) + ' abi_expected=' + [regex]::Escape($fixtureProject.abi) + ' abi_parsed=' + [regex]::Escape($fixtureEntry.abi) + ' runtime_expected=native-elf runtime_parsed=' + [regex]::Escape($fixtureEntry.runtime))) {
                    $missingMarkers += 'Phase29E parsed architecture/path/entry identity differs from the staged fixture'
                }
                if ($identityMismatchEvidence[0] -notmatch 'field=none expected= actual= comparison=field_by_field_case_sensitive_exact_string_and_integer result=none' -or
                    $serial -match 'DEVELOPER_STUDIO_PHASE29E_MISMATCH field=(?!none)') {
                    $missingMarkers += 'Phase29E identity comparison reported a mismatch or an unexpected comparison result'
                }
            }
        }
        if (($qacAcceptanceEnabled -or $qacRetainedOwnerEnabled) -and -not $qacState.ManagedSuccess) {
            if ($qacRetainedOwnerEnabled) {
                $missingMarkers += 'QAC retained acceptance lifecycle did not verify the debugger marker, QEMU exit, and finishChild acknowledgement'
            } else {
                $missingMarkers += 'QAC acceptance lifecycle did not verify QEMU exit and reservation release'
            }
        }
        if ($missingMarkers.Count -ne 0) {
            if ($Phase29LOwnershipGate) {
                $phase29lFailureDomain = if ($serial -match 'invalid_project_root') {
                    'INVALID_PROJECT_ROOT'
                } elseif ($phase29lOwnerMismatch = Find-Phase29LOwnerMismatch -SerialText $serial) {
                    'PROJECT_LOAD_OWNERSHIP_FAILURE'
                } elseif (!$serial.Contains('P28Z APP 00 gx_main_entry_raw') -and
                          $serial.Contains('[KERNEL] Entering main loop (waiting for input)...')) {
                    if ($aliveAtDeadline) { 'APPLICATION_LAUNCH_DISPATCH_TIMEOUT' } else { 'APPLICATION_LAUNCH_DISPATCH_NOT_REACHED' }
                } elseif (!$serial.Contains('P28Z APP 00 gx_main_entry_raw')) {
                    if ($aliveAtDeadline) { 'DEVELOPER_STUDIO_ENTRY_TIMEOUT' } else { 'DEVELOPER_STUDIO_ENTRY_NOT_REACHED' }
                } elseif (!$serial.Contains('DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_READY')) {
                    'PROJECT_LOAD_TIMEOUT_OR_FAILURE'
                } else {
                    'OWNERSHIP_EVIDENCE_VALIDATION_FAILURE'
                }
                Write-Host ("PHASE29L CLASSIFICATION boot={0} domain={1} timeout_owner=Invoke-QemuProofBoot timeout_seconds={2} qemu_alive_at_timeout={3} harness_stop={4} first_missing={5}" -f
                    $runNumber, $phase29lFailureDomain, $TimeoutSeconds, [int]$aliveAtDeadline, $harnessStopReason, $missingMarkers[0]) -ForegroundColor Yellow
            }
            if ($Phase29LOwnershipGate -and $missingMarkers.Count -gt 0 -and $missingMarkers[0] -match '^Phase29L' -and
                ($serial.Contains('DEVELOPER_STUDIO_PHASE28Q_PROJECT_READY') -or
                 $serial.Contains('DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_READY') -or
                 $serial.Contains('P28Z APP 06 project_ready'))) {
                Write-Host "PHASE29L CLASSIFICATION boot=$runNumber domain=EVIDENCE_VALIDATION_FAILURE production_ready=1 first_missing=$($missingMarkers[0])" -ForegroundColor Yellow
            } elseif ($Phase29LOwnershipGate -and ($phase29lOwnerMismatch = Find-Phase29LOwnerMismatch -SerialText $serial)) {
                Write-Host "PHASE29L CLASSIFICATION boot=$runNumber domain=PROJECT_LOAD_OWNERSHIP_FAILURE checkpoint=$($phase29lOwnerMismatch.Groups[1].Value) reason=$($phase29lOwnerMismatch.Groups[3].Value)" -ForegroundColor Yellow
            }
            if ($Phase28QOnly -and $serial -notmatch [regex]::Escape("P28Z APP 00 gx_main_entry_raw") -and
                $serial -notmatch [regex]::Escape("P28Z BOOT 05 gx_main_invoke")) {
                $lastBootMilestone = ($serial -split "`r?`n" | Where-Object { $_ -match "^P28Z BOOT |^\[KERNEL\]" } | Select-Object -Last 1)
                if (!$lastBootMilestone) { $lastBootMilestone = "no kernel/loader milestone" }
                Write-Host ("P28Z CLASSIFICATION boot={0} domain=pre-Developer-Studio last_milestone={1}" -f $runNumber, $lastBootMilestone) -ForegroundColor Yellow
            } elseif ($Phase28QOnly -and $serial -notmatch [regex]::Escape("P28Z APP 00 gx_main_entry_raw")) {
                $lastBootMilestone = ($serial -split "`r?`n" | Where-Object { $_ -match "^P28Z BOOT |^\[KERNEL\]" } | Select-Object -Last 1)
                Write-Host ("P28Z CLASSIFICATION boot={0} domain=loader-invoked-app-entry-unconfirmed last_milestone={1}" -f $runNumber, $lastBootMilestone) -ForegroundColor Yellow
            } elseif ($Phase28QOnly) {
                $lastProjectMilestone = ($serial -split "`r?`n" | Where-Object { $_ -match "^P28Z APP |^P28Z PROJECT |^P28Z FS |DEVELOPER_STUDIO_PHASE29D_STARTUP_" } | Select-Object -Last 1)
                if (!$lastProjectMilestone) { $lastProjectMilestone = "no project-open milestone" }
                Write-Host ("P28Z CLASSIFICATION boot={0} domain=post-render-project-open last_milestone={1}" -f $runNumber, $lastProjectMilestone) -ForegroundColor Yellow
            }
            Write-Host "QEMU boot $runNumber missed required compiler/IDE markers: $($missingMarkers -join ', ')" -ForegroundColor Red
            if ($Phase28QOnly) {
                $finalState = @($serial -split "`r?`n" |
                    Where-Object { $_ -match '^P28Z BOOT_IMAGE |^P28Z BOOT |^P28Z APP |^P28Z PROJECT |^P28Z FS |^P28Y STARTUP |^DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_|^DEVELOPER_STUDIO_PHASE29D_STARTUP_|^DEVELOPER_STUDIO_PHASE29E_|^DEVELOPER_STUDIO_PHASE28Q_' } |
                    Select-Object -Last 24)
                Write-Host ("P28Z FINAL_STATE boot={0} bounded_entries={1}" -f $runNumber, $finalState.Count) -ForegroundColor Yellow
                $finalState | ForEach-Object { Write-Host $_ }
            }
            if ($Phase27E -or $Phase27F) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase27e|phase27f|phase27g|phase27h|phase27i|phase27j|phase27k|phase27l|phase27m|phase27n|phase27o|phase27p|phase27q|phase27r|Phase 27E|Phase 27F|Phase 27G|Phase 27H|Phase 27I|Phase 27J|Phase 27K|Phase 27L|Phase 27M|Phase 27N|Phase 27O|Phase 27P|Phase 27Q|Phase 27R" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase27U) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase27u|Phase 27U|u27_|DEVELOPER_STUDIO_PHASE27U" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase28E) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase28e|Phase 28E|P28E|DEVELOPER_STUDIO_PHASE28E|Compiler:.*(build|error|diagnostic)" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase28F) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase28f|Phase 28F|P28F|DEVELOPER_STUDIO_PHASE28F|Compiler:.*(build|error|diagnostic)" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase28G) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase28g|Phase 28G|P28G|DEVELOPER_STUDIO_PHASE28G|Compiler:.*(build|error|diagnostic)" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase28H -or $Phase28I) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase28h|Phase 28H|P28H|DEVELOPER_STUDIO_PHASE28H|phase28i|Phase 28I|P28I|DEVELOPER_STUDIO_PHASE28I|Compiler:.*(build|error|diagnostic)" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase28J) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase28j|Phase 28J|P28J|DEVELOPER_STUDIO_PHASE28J|Compiler:.*(build|error|diagnostic)" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase28K) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase28k|Phase 28K|P28K|DEVELOPER_STUDIO_PHASE28K|Compiler:.*(build|error|diagnostic)" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase28L -or $Phase28M) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase28l|Phase 28L|P28L|DEVELOPER_STUDIO_PHASE28L|Compiler:.*(build|error|diagnostic)" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase28M) {
                $serial -split "`r?`n" | Where-Object { $_ -match "DEVELOPER_STUDIO_PHASE28M|phase28m|Phase 28M|P28M|DeveloperStudio|Compiler:.*(build|error|diagnostic)" } | ForEach-Object { Write-Host $_ }
                if ($serial) { Write-Host "--- full Phase 28M serial ---"; Write-Host $serial }
            }
            if ($Phase28N) {
                $serial -split "`r?`n" | Where-Object { $_ -match "DEVELOPER_STUDIO_PHASE28N|phase28n|Phase 28N|P28M|DeveloperStudio|Compiler:.*(build|error|diagnostic)" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase27V) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase27v|Phase 27V|DEVELOPER_STUDIO_PHASE27V" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase27W) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase27w|Phase 27W|DEVELOPER_STUDIO_PHASE27W" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase27Z) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase27z|Phase 27Z|DEVELOPER_STUDIO_PHASE27Z" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase27X) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase27x|Phase 27X|DEVELOPER_STUDIO_PHASE27X" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase28A) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase28a|Phase 28A|DEVELOPER_STUDIO_PHASE28A" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase28B) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase28b|Phase 28B|DEVELOPER_STUDIO_PHASE28B" } | ForEach-Object { Write-Host $_ }
            }
            if ($Phase27Y) {
                $serial -split "`r?`n" | Where-Object { $_ -match "phase27y|Phase 27Y|DEVELOPER_STUDIO_PHASE27Y" } | ForEach-Object { Write-Host $_ }
            }
            if (-not $Phase27U -and -not $Phase28FOnly -and -not $Phase28HOnly -and -not $Phase28IOnly -and -not $Phase28JOnly -and -not $Phase28KOnly -and -not $Phase28LOnly -and -not $Phase28MOnly -and -not $Phase28OOnly -and -not $Phase28POnly -and -not $Phase28QOnly -and $serial) { Write-Host $serial }
            if ($stderr) { Write-Host $stderr }
            $reportedExitCode = if ($qacManagedRun) { $qemuExitCode } elseif ($process.HasExited) { $process.ExitCode } else { 'unverified' }
            throw "QEMU compiler/IDE proof failed on boot $runNumber (exit $reportedExitCode)"
        }

        Write-Host "--- QEMU bare-metal compiler proof boot $runNumber ---" -ForegroundColor Cyan
        if ($Phase28OOnly -or $Phase28POnly -or $Phase28QOnly -or $Phase29EManifestOnly) {
            $serial -split "`r?`n" | Where-Object { $_ -match "DEVELOPER_STUDIO_PHASE29C_PROJECT_LOAD_|DEVELOPER_STUDIO_PHASE29E_|DEVELOPER_STUDIO_PHASE28O|DEVELOPER_STUDIO_PHASE28N|DEVELOPER_STUDIO_PHASE28M|phase28o|phase28n|phase28m|Phase 28O|Phase 28N|Phase 28M|P28O|P28M|DeveloperStudio|NativeElf: artifact_begin" } |
                ForEach-Object { Write-Host $_ }
        } elseif ($Phase28NOnly) {
            $serial -split "`r?`n" | Where-Object { $_ -match "DEVELOPER_STUDIO_PHASE28N|DEVELOPER_STUDIO_PHASE28M|phase28n|phase28m|Phase 28N|Phase 28M|P28M|DeveloperStudio|NativeElf: artifact_begin" } |
                ForEach-Object { Write-Host $_ }
        } elseif ($Phase28MOnly) {
            $serial -split "`r?`n" | Where-Object { $_ -match "DEVELOPER_STUDIO_PHASE28M|phase28m|Phase 28M|P28M|DeveloperStudio|NativeElf: artifact_begin" } |
                ForEach-Object { Write-Host $_ }
        } elseif ($Phase28LOnly) {
            $serial -split "`r?`n" | Where-Object { $_ -match "DEVELOPER_STUDIO_PHASE28L|phase28l|Phase 28L|P28L|NativeElf: artifact_begin" } |
                ForEach-Object { Write-Host $_ }
        } elseif ($Phase28JOnly -or $Phase28KOnly) {
            $serial -split "`r?`n" | Where-Object { $_ -match "DEVELOPER_STUDIO_PHASE28J|phase28j|Phase 28J|P28J|DEVELOPER_STUDIO_PHASE28K|phase28k|Phase 28K|P28K|NativeElf: artifact_begin" } |
                ForEach-Object { Write-Host $_ }
        } elseif ($Phase28IOnly) {
            $serial -split "`r?`n" | Where-Object { $_ -match "DEVELOPER_STUDIO_PHASE28I|phase28i|Phase 28I|P28I|DEVELOPER_STUDIO_PHASE28H|phase28h|Phase 28H|P28H|NativeElf: artifact_begin" } |
                ForEach-Object { Write-Host $_ }
        } elseif ($Phase28HOnly) {
            $serial -split "`r?`n" |
                Where-Object { $_ -notmatch "NativeElf: artifact_hex=" -and
                    $_ -match "DEVELOPER_STUDIO_PHASE28H|phase28h|Phase 28H|P28H|NativeElf: artifact_begin" } |
                ForEach-Object { Write-Host $_ }
        } elseif ($Phase28GOnly) {
            $serial -split "`r?`n" |
                Where-Object { $_ -notmatch "NativeElf: artifact_hex=" -and
                    $_ -match "DEVELOPER_STUDIO_PHASE28G|phase28g|Phase 28G|P28G|NativeElf: artifact_begin" } |
                ForEach-Object { Write-Host $_ }
        } elseif ($Phase28FOnly) {
            $serial -split "`r?`n" |
                Where-Object { $_ -notmatch "NativeElf: artifact_hex=" -and
                    $_ -match "DEVELOPER_STUDIO_PHASE28F|phase28f|Phase 28F|P28F|NativeElf: artifact_begin" } |
                ForEach-Object { Write-Host $_ }
        } elseif ($Phase28EOnly) {
            $serial -split "`r?`n" |
                Where-Object { $_ -notmatch "NativeElf: artifact_hex=" -and
                    $_ -match "DEVELOPER_STUDIO_PHASE28E|phase28e|Phase 28E|dedicated application stack" } |
                ForEach-Object { Write-Host $_ }
        } else {
            $serial -split "`r?`n" |
                Where-Object { $_ -notmatch "NativeElf: artifact_hex=" -and
                    $_ -match "Compiler:|ELF Loader:|NativeElf:|phase27c|phase27d|phase27e|phase27f|phase27g|phase27h|phase27i|phase27j|phase27k|phase27l|phase27m|phase27n|phase27o|phase27p|phase27q|phase27r|phase27s|phase27w|phase27x|phase27y|phase27z|phase28a|phase28A|phase28b|Phase28B|^error:" } |
                ForEach-Object { Write-Host $_ }
        }
    }
    finally {
        if ($qacManagedRun -and !$process.HasExited) {
            $script:qacRecoveryRequired = $true
            Write-P29JHostTrace $hostTracePath 'QAC RECOVERY REQUIRED' ("boot={0} managed_child_pid={1} reason=launcher_still_active_during_cleanup" -f $runNumber, $process.Id)
        } elseif (-not $qacManagedRun -and !$process.HasExited) {
            $process.Kill()
        }
        if ($qacManagedRun -and $cancelHandler) {
            Unregister-QacConsoleCancellation -Handler $cancelHandler
        }
        $process.Dispose()
        # The directory-backed FAT drive can release its last handle slightly
        # after QEMU exits. Let the host-side reset/restage below observe a
        # fully closed image before starting the next fresh boot.
        Start-Sleep -Milliseconds 1000
    }
}

try {
    if ($BootCount -lt 1) { throw "BootCount must be at least 1" }
    if (!(Test-Path $espDirectory)) { throw "ESP directory is missing: $espDirectory" }
    if (!(Test-Path $ovmfCodePath)) { throw "Repository OVMF firmware is missing" }
    New-Item -ItemType Directory -Force -Path $tempDirectory, $evidenceDirectory | Out-Null
    $qemu = Get-RequiredTool "qemu-system-x86_64" $qemuPath

    if ($qacRetainedOwnerEnabled) {
        if ($script:qacPhase28QSessionOwnedHere) {
            $admissionCancellationState = @{ CancelRequested = $false }
            $admissionCancelHandler = Register-QacConsoleCancellation -State $admissionCancellationState
            try {
                $session = New-QacDeveloperStudioSession -AdmissionTimeoutSeconds $QacAdmissionTimeoutSeconds `
                    -Retained -CancellationState $admissionCancellationState
                $script:qacPhase28QRetainedSessionId = [string]$session.id
            } finally {
                Unregister-QacConsoleCancellation -Handler $admissionCancelHandler
            }
            Write-P29JHostTrace (Join-Path $tempDirectory 'qac-owner-transitions.log') 'QAC OWNER ACQUIRED' ("reservation={0} owner_pid={1} retained=1 state={2}" -f
                $session.id, $PID, $session.state)
        } else {
            $session = Get-QacOwnedReservation -ReservationId $script:qacPhase28QRetainedSessionId -Retained $true
            if ([string]$session.state -ne 'Granted' -or $null -ne $session.processId) {
                throw "Retained QAC ownership is stale or not ready for a child launch: state=$($session.state) child_pid=$($session.processId)."
            }
            Write-P29JHostTrace (Join-Path $tempDirectory 'qac-owner-transitions.log') 'QAC OWNER VALIDATED' ("reservation={0} owner_pid={1} retained=1 state={2}" -f
                $session.id, $PID, $session.state)
        }
    }

    $makeFallback = "C:\mingw64\bin\mingw32-make.exe"
    $make = Get-RequiredTool "mingw32-make" $makeFallback
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (!(Test-Path $vswhere)) { throw "Visual Studio vswhere.exe is missing" }
    $visualStudioPath = (& $vswhere -latest -property installationPath | Select-Object -First 1).Trim()
    $msbuild = Join-Path $visualStudioPath "MSBuild\Current\Bin\MSBuild.exe"
    if (!(Test-Path $msbuild)) { throw "MSBuild is missing: $msbuild" }

    # The host toolchain only builds the kernel/bootloader test harness. It is
    # never called by the guest compiler while it reads and emits the ELF.
    if ($Phase27E -or $Phase27F) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27e.ps1"))) {
            throw "Developer Studio Phase 27E build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27e.ps1") `
            -ServerRoot $root -PackageDirectory $phase27eAppDirectory `
            -BuildScratchDirectory (Join-Path $tempDirectory 'build-scratch/phase27e')
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27E proof app build failed" }
    }
    if ($Phase27F) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27f.ps1"))) {
            throw "Developer Studio Phase 27F build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27f.ps1") `
            -ServerRoot $root -PackageDirectory $phase27fAppDirectory `
            -BuildScratchDirectory (Join-Path $tempDirectory 'build-scratch/phase27f')
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27F proof app build failed" }
    }
    if ($Phase27G) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27g.ps1"))) {
            throw "Developer Studio Phase 27G build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27g.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27G proof app build failed" }
    }
    if ($Phase27H) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27h.ps1"))) {
            throw "Developer Studio Phase 27H build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27h.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27H proof app build failed" }
    }
    if ($Phase27I) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27i.ps1"))) {
            throw "Developer Studio Phase 27I build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27i.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27I proof app build failed" }
    }
    if ($Phase27J) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27j.ps1"))) {
            throw "Developer Studio Phase 27J build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27j.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27J proof app build failed" }
    }
    if ($Phase27K) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27k.ps1"))) {
            throw "Developer Studio Phase 27K build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27k.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27K proof app build failed" }
    }
    if ($Phase27L) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27l.ps1"))) {
            throw "Developer Studio Phase 27L build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27l.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27L proof app build failed" }
    }
    if ($Phase27M) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27m.ps1"))) {
            throw "Developer Studio Phase 27M build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27m.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27M proof app build failed" }
    }
    if ($Phase27N) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27n.ps1"))) {
            throw "Developer Studio Phase 27N build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27n.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27N proof app build failed" }
    }
    if ($Phase27O) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27o.ps1"))) {
            throw "Developer Studio Phase 27O build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27o.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27O proof app build failed" }
    }
    if ($Phase27P) {
        Write-Host "Phase 27P proof application is built by the in-OS Developer Studio backend during guest execution."
    }
    if ($Phase27Q) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27q.ps1"))) {
            throw "Developer Studio Phase 27Q build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27q.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27Q proof app build failed" }
    }
    if ($Phase27R) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27r.ps1"))) {
            throw "Developer Studio Phase 27R build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27r.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27R proof app build failed" }
    }
    if ($Phase27S) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27s.ps1"))) {
            throw "Developer Studio Phase 27S build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27s.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27S proof app build failed" }
    }
    if ($Phase27T) {
        if (!(Test-Path (Join-Path $developerStudioRoot "scripts/build-phase27t.ps1"))) {
            throw "Developer Studio Phase 27T build script is missing: $developerStudioRoot"
        }
        & powershell -ExecutionPolicy Bypass -File (Join-Path $developerStudioRoot "scripts/build-phase27t.ps1") -ServerRoot $root
        if ($LASTEXITCODE -ne 0) { throw "Developer Studio Phase 27T proof app build failed" }
    }
    $env:EXTRA_CFLAGS = "-DGXOS_COMPILER_BOOTSTRAP_SMOKE_ACTIVE"
    if ($Phase27E -or $Phase27F) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27E_SMOKE" }
    if ($Phase27F) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27F_SMOKE" }
    if ($Phase27G) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27G_SMOKE" }
    if ($Phase27H) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27H_SMOKE" }
    if ($Phase27I) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27I_SMOKE" }
    if ($Phase27J) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27J_SMOKE" }
    if ($Phase27K) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27K_SMOKE" }
    if ($Phase27L) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27L_SMOKE" }
    if ($Phase27M) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27M_SMOKE" }
    if ($Phase27N) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27N_SMOKE" }
    if ($Phase27O) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27O_SMOKE" }
    if ($Phase27P) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27P_SMOKE" }
    if ($Phase27Q) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27Q_SMOKE" }
    if ($Phase27R) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27R_SMOKE" }
    if ($Phase27S) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27S_SMOKE" }
    if ($Phase27T) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27T_SMOKE" }
    if ($Phase27U) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27U_SMOKE" }
    if ($Phase27V) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27V_SMOKE" }
    if ($Phase27W) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27W_SMOKE" }
    if ($Comp4DNativeBuildRun) { $env:EXTRA_CFLAGS += " -DGXOS_COMP4D_SMOKE" }
    if ($Comp4FNativeBuildRun) { $env:EXTRA_CFLAGS += " -DGXOS_COMP4F_SMOKE" }
    if ($Comp4KNativeBuildRun) { $env:EXTRA_CFLAGS += " -DGXOS_COMP4K_SMOKE" }
    if ($Phase27X) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27X_SMOKE" }
    if ($Phase27Y) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27Y_SMOKE" }
    if ($Phase27Z) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE27Z_SMOKE" }
    if ($Phase28A) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28A_SMOKE" }
    if ($Phase28B) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28B_SMOKE" }
    if ($Phase28C) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28C_SMOKE" }
    if ($Phase28D) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28D_SMOKE" }
    if ($Phase28E) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28E_SMOKE" }
    if ($Phase28F) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28F_SMOKE" }
    if ($Phase28G) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28G_SMOKE" }
    if ($Phase28H) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28H_SMOKE" }
    if ($Phase28I) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28I_SMOKE" }
    if ($Phase28J) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28J_SMOKE" }
    if ($Phase28K) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28K_SMOKE" }
    if ($Phase28L) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28L_SMOKE" }
    if ($Phase28M) { $env:EXTRA_CFLAGS += " -DGXOS_PHASE28M_SMOKE" }
    Push-Location $kernelDirectory
    try {
        if ([string]::IsNullOrWhiteSpace($KernelBuildDirectory)) {
            Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $kernelDirectory "build/amd64/obj/core/main.o")
            if ($Phase27E -or $Phase27F -or $Phase27M -or $Phase27O -or $Phase27P -or $Phase27Q -or $Phase27R -or $Phase27S -or $Phase27T -or $Phase27U -or $Phase27V -or $Phase27W -or $Phase27X -or $Phase27Y -or $Phase27Z -or $Phase28A -or $Phase28B -or $Phase28C -or $Phase28D -or $Phase28E -or $Phase28F -or $Phase28G -or $Phase28H -or $Phase28I -or $Phase28J -or $Phase28K -or $Phase28L -or $Phase28M) {
                Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $kernelDirectory "build/amd64/obj/core/native_elf/native_elf_smoke.o")
            }
        }
        $savedErrorActionPreference = $ErrorActionPreference
        try {
            # GCC writes warnings to stderr.  Keep those visible without
            # letting PowerShell's Stop policy abort a successful make.
            $ErrorActionPreference = "Continue"
            $makeArguments = @(
                "all", "ARCH=amd64", "BUILD_DIR=$kernelBuildDirectoryRelative", "EXTRA_CFLAGS=$env:EXTRA_CFLAGS",
                "MBEDTLS_GUIDEXOS_IMPORT_STATE_DEPS="
            )
            # This checkout may intentionally omit the optional third-party
            # mbedTLS tree.  The Makefile's object-specific import markers
            # still name those absent directories, so mark only those known
            # absent paths as old; never synthesize or modify the dependency.
            if (!(Test-Path (Join-Path $root "third_party/mbedtls"))) {
                $makeArguments += @(
                    "-o", "../third_party/mbedtls",
                    "-o", "../third_party/mbedtls/guidexos",
                    "-o", "../third_party/mbedtls/include",
                    "-o", "../third_party/mbedtls/include/mbedtls",
                    "-o", "../third_party/mbedtls/library",
                    "-o", "../third_party/mbedtls/tf-psa-crypto"
                )
            }
            & $make @makeArguments
            $makeExitCode = $LASTEXITCODE
        }
        finally {
            $ErrorActionPreference = $savedErrorActionPreference
        }
        if ($makeExitCode -ne 0) { throw "kernel build failed" }
    }
    finally {
        Pop-Location
    }

    New-Item -ItemType Directory -Force -Path $bootloaderOutputDirectory, $bootloaderIntermediateDirectory | Out-Null
    $bootloaderOutArgument = "/p:OutDir=$($bootloaderOutputDirectory.TrimEnd([char]92))\"
    $bootloaderIntArgument = "/p:IntDir=$($bootloaderIntermediateDirectory.TrimEnd([char]92))\"
    & $msbuild (Join-Path $root "guideXOSBootLoader/guideXOSBootLoader.vcxproj") `
        /p:Configuration=Release /p:Platform=x64 /t:Rebuild /m /nologo /verbosity:minimal `
        /p:TrackFileAccess=false $bootloaderOutArgument $bootloaderIntArgument
    if ($LASTEXITCODE -ne 0) { throw "bootloader build failed" }

    $kernelBinary = Join-Path $kernelBuildDirectory "bin/kernel.elf"
    $bootloaderBinary = Join-Path $bootloaderOutputDirectory "guideXOSBootLoader.exe"
    if (!(Test-Path $kernelBinary) -or !(Test-Path $bootloaderBinary)) {
        throw "fresh kernel or bootloader output is missing"
    }

    $managedFiles = @(
        "r42.c", "r41.c", "bad.c", "r42.elf", "r42b.elf", "r41.elf", "bad.elf",
        "p27magic.elf", "p27arch.elf", "p27entry.elf", "p27out.elf", "p27trunc.elf",
        "p27bnd.elf", "p27addr.elf",
        "d27a.c", "d27b.c", "d27c.c", "d27a.elf", "d27b.elf", "d27c.elf",
        "g27expr.c", "g27local.c", "g27assn.c", "g27preca.c", "g27precb.c", "g27unary.c", "g27logs.c", "g27unknown.c", "g27duplicate.c",
        "h27eq.c", "h27eqfalse.c", "h27cmp.c", "h27if.c", "h27suppress.c", "h27ifelse.c", "h27else.c", "h27nested.c", "h27truthy.c", "h27falsy.c", "h27assign.c", "h27missing.c", "h27invalid.c",
        "i27and11.c", "i27and10.c", "i27and01.c", "i27and00.c", "i27or11.c", "i27or10.c", "i27or01.c", "i27or00.c", "i27canonicaland.c", "i27canonicalor.c", "i27preca.c", "i27precb.c", "i27precc.c", "i27andif.c", "i27orif.c", "i27mixed.c", "i27nested.c", "i27assign.c", "i27shortand.c", "i27shortor.c", "i27invalid.c", "i27singleand.c", "i27singleor.c",
        "j27basic.c", "j27sum.c", "j27zero.c", "j27reeval.c", "j27logical.c", "j27logical_or.c", "j27ifwhile.c", "j27whileif.c", "j27nested.c", "j27bodydecl.c", "j27calls.c", "j27runtime1.c", "j27runtime2.c", "j27return.c", "j27invalid_empty.c", "j27invalid_relational.c", "j27missing.c",
        "k27basic.c", "k27continue.c", "k27break_if.c", "k27continue_if.c", "k27combined.c", "k27skip_tail.c", "k27break_tail.c", "k27nested_break.c", "k27nested_continue.c", "k27host_continue.c", "k27host_break.c", "k27break_outside.c", "k27continue_outside.c", "k27invalid_break.c", "k27invalid_continue.c", "k27missing_break_return.c", "k27missing_continue_return.c", "k27capacity.c",
         "l27zero.c", "l27one.c", "l27multi.c", "l27four.c", "l27nested.c", "l27expr.c", "l27condition.c", "l27loop.c", "l27if.c", "l27control.c", "l27forward.c", "l27backward.c", "l27isolation.c", "l27param.c", "l27entry.c", "l27missing.c", "l27duplicate_param.c", "l27duplicate_function.c", "l27param_limit.c", "l27arg_count.c", "l27unknown.c", "l27recursion.c", "m27recursive.c", "m27local.c", "m27param.c", "m27control.c", "m27loop.c", "m27nested.c", "m27expression.c", "m27mutual.c", "m27boundary.c", "m27overboundary.c", "m27deep.c",
        "g27expr.elf", "g27local.elf", "g27assn.elf", "g27preca.elf", "g27precb.elf", "g27unary.elf", "g27logs.elf", "g27unknown.elf", "g27duplicate.elf", "g27deta.elf", "g27detb.elf", "g27reco.elf",
        "h27eq.elf", "h27eqfalse.elf", "h27cmp.elf", "h27if.elf", "h27suppress.elf", "h27ifelse.elf", "h27else.elf", "h27nested.elf", "h27truthy.elf", "h27falsy.elf", "h27assign.elf", "h27missing.elf", "h27invalid.elf", "h27deta.elf", "h27detb.elf", "h27reco.elf",
        "i27and11.elf", "i27and10.elf", "i27and01.elf", "i27and00.elf", "i27or11.elf", "i27or10.elf", "i27or01.elf", "i27or00.elf", "i27canonicaland.elf", "i27canonicalor.elf", "i27preca.elf", "i27precb.elf", "i27precc.elf", "i27andif.elf", "i27orif.elf", "i27mixed.elf", "i27nested.elf", "i27assign.elf", "i27shortand.elf", "i27shortor.elf", "i27invalid.elf", "i27singleand.elf", "i27singleor.elf", "i27and.elf", "i27or.elf", "deta.elf", "detb.elf",
        "j27basic.elf", "j27sum.elf", "j27zero.elf", "j27reeval.elf", "j27logical.elf", "j27logical_or.elf", "j27ifwhile.elf", "j27whileif.elf", "j27nested.elf", "j27bodydecl.elf", "j27calls.elf", "j27runtime1.elf", "j27runtime2.elf", "j27return.elf", "j27invalid_empty.elf", "j27invalid_relational.elf", "j27missing.elf", "j27deta.elf", "j27detb.elf", "j27reco.elf",
        "k27basic.elf", "k27cont.elf", "k27continue.elf", "k27break.elf", "k27combined.elf", "k27deta.elf", "k27detb.elf",
        "l27primary.elf", "l27deta.elf", "l27detb.elf", "m27primary.elf", "m27deta.elf", "m27detb.elf",
        "r27local.c", "r27global.c", "r27array.c", "r27dynamic.c", "r27oob.c", "r27copy.c", "r27assign.c", "r27param.c", "r27recursive.c", "r27invalid_address.c", "r27invalid_deref.c", "r27invalid_decay.c", "r27invalid_arithmetic.c", "r27invalid_type.c", "r27invalid_uninitialized.c", "r27invalid_global.c", "r27sig_main.c", "r27sig_math.c",
        "r27local.elf", "r27global.elf", "r27array.elf", "r27dynamic.elf", "r27oob.elf", "r27copy.elf", "r27assign.elf", "r27param.elf", "r27recursive.elf", "r27sig.elf", "r27main.elf",
        "s27walk.c", "s27store.c", "s27retreat.c", "s27middle.c", "s27equality.c", "s27copy.c", "s27param_isolation.c", "s27condition.c", "s27onepast.c", "s27onepast_deref.c", "s27beyond.c", "s27before.c", "s27scalar.c", "s27adjacent.c", "s27scalar_adjacent.c", "s27overflow.c", "s27type.c", "s27raw.c", "s27rvalue.c", "s27recursion.c", "s27deep.c", "s27global.c", "s27sig_main.c", "s27sig_math.c",
        "s27walk.elf", "s27store.elf", "s27retreat.elf", "s27middle.elf", "s27onepast.elf", "s27global.elf", "s27main.elf",
        "kernel.elf", "EFI/BOOT/BOOTX64.EFI", "NvVars"
    )
    foreach ($relativePath in $managedFiles) {
        $target = Join-Path $espDirectory $relativePath
        if (Test-Path $target -PathType Container) { throw "ESP target is a directory: $target" }
        if (Test-Path $target) {
            $backup = Join-Path $tempDirectory ("backup-" + ($relativePath -replace '[/\\]', '-'))
            Copy-Item $target $backup -Force
            $backups[$relativePath] = $backup
        }
    }
    if ($Phase27E -or $Phase27F) {
        foreach ($relativeDirectory in @("P27E", "Apps/DS27E")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27F) {
        foreach ($relativeDirectory in @("P27F", "Apps/DS27F")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27G) {
        foreach ($relativeDirectory in @("P27G", "Apps/DS27G")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27H) {
        foreach ($relativeDirectory in @("P27H", "Apps/DS27H")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27I) {
        foreach ($relativeDirectory in @("P27I", "Apps/DS27I")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27J) {
        foreach ($relativeDirectory in @("P27J", "Apps/DS27J")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27K) {
        foreach ($relativeDirectory in @("P27K", "Apps/DS27K")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27L) {
        foreach ($relativeDirectory in @("P27L", "Apps/DS27L")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27M) {
        foreach ($relativeDirectory in @("P27M", "Apps/DS27M")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27N) {
        foreach ($relativeDirectory in @("P27N", "Apps/DS27N")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27O) {
        foreach ($relativeDirectory in @("P27O", "Apps/DS27O")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27P) {
        foreach ($relativeDirectory in @("P27P", "Apps/DS27P")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27Q) {
        foreach ($relativeDirectory in @("P27Q", "Apps/DS27Q")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27R) {
        foreach ($relativeDirectory in @("P27R", "Apps/DS27R")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27S) {
        foreach ($relativeDirectory in @("P27S", "Apps/DS27S")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27T) {
        foreach ($relativeDirectory in @("P27T", "Apps/DS27T")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
            if (Test-Path $target -PathType Container) {
                $backup = Join-Path $tempDirectory ("backup-directory-" + ($relativeDirectory -replace '[/\\]', '-'))
                Copy-Item $target $backup -Recurse -Force
                $directoryBackups[$relativeDirectory] = $backup
            }
        }
    }
    if ($Phase27U) {
        $target = Join-Path $espDirectory "P27U"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P27U"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P27U"] = $backup
        }
    }
    if ($Phase27V) {
        $target = Join-Path $espDirectory "P27V"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P27V"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P27V"] = $backup
        }
    }
    if ($Phase27W) {
        $target = Join-Path $espDirectory "P27W"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P27W"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P27W"] = $backup
        }
    }
    if ($Phase27X) {
        $target = Join-Path $espDirectory "P27X"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P27X"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P27X"] = $backup
        }
    }
    if ($Phase27Y) {
        $target = Join-Path $espDirectory "P27Y"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P27Y"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P27Y"] = $backup
        }
    }
    if ($Phase27Z) {
        $target = Join-Path $espDirectory "P27Z"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P27Z"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P27Z"] = $backup
        }
    }
    if ($Phase28A) {
        $target = Join-Path $espDirectory "P28A"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P28A"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P28A"] = $backup
        }
    }
    if ($Phase28B) {
        $target = Join-Path $espDirectory "P28B"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P28B"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P28B"] = $backup
        }
    }
    if ($Phase28C) {
        $target = Join-Path $espDirectory "P28C"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P28C"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P28C"] = $backup
        }
    }
    if ($Phase28D) {
        $target = Join-Path $espDirectory "P28D"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P28D"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P28D"] = $backup
        }
    }
    if ($Phase28E) {
        $target = Join-Path $espDirectory "P28E"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P28E"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P28E"] = $backup
        }
    }
    if ($Phase28F) {
        $target = Join-Path $espDirectory "P28F"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P28F"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P28F"] = $backup
        }
    }
    if ($Phase28G) {
        $target = Join-Path $espDirectory "P28G"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P28G"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P28G"] = $backup
        }
    }
    if ($Phase28H) {
        $target = Join-Path $espDirectory "P28H"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P28H"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P28H"] = $backup
        }
    }
    if ($Phase28J) {
        $target = Join-Path $espDirectory "P28J"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P28J"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P28J"] = $backup
        }
    }
    if ($Phase28K) {
        $target = Join-Path $espDirectory "P28K"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P28K"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P28K"] = $backup
        }
    }
    if ($Phase28L) {
        $target = Join-Path $espDirectory "P28L"
        if (Test-Path $target -PathType Leaf) { throw "ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-P28L"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["P28L"] = $backup
        }
    }
    if ($Phase28M -or $Phase28QOnly) {
        $target = Join-Path $espDirectory "Apps/DeveloperStudio"
        if (Test-Path $target -PathType Leaf) { throw "Developer Studio ESP target is a file: $target" }
        if (Test-Path $target -PathType Container) {
            $backup = Join-Path $tempDirectory "backup-directory-Apps-DeveloperStudio"
            Copy-Item $target $backup -Recurse -Force
            $directoryBackups["Apps/DeveloperStudio"] = $backup
        }
    }
    if ($Phase27R) {
        $phase27rEspDirectory = Join-Path $espDirectory "P27R"
        $phase27rEspAppDirectory = Join-Path $espDirectory "Apps/DS27R"
        Stage-Phase27RProject $phase27rEspDirectory
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $phase27rEspAppDirectory) | Out-Null
        if (Test-Path -LiteralPath $phase27rEspAppDirectory) {
            Remove-Item -LiteralPath $phase27rEspAppDirectory -Recurse -Force
        }
        Copy-Item $phase27rAppDirectory $phase27rEspAppDirectory -Recurse -Force
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27R/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27R/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27R/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27R project fixture was not staged into ESP"
        }
    }
    if ($Phase27S) {
        $phase27sEspDirectory = Join-Path $espDirectory "P27S"
        $phase27sEspAppDirectory = Join-Path $espDirectory "Apps/DS27S"
        Stage-Phase27SProject $phase27sEspDirectory
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $phase27sEspAppDirectory) | Out-Null
        if (Test-Path -LiteralPath $phase27sEspAppDirectory) { Remove-Item $phase27sEspAppDirectory -Recurse -Force }
        Copy-Item $phase27sAppDirectory $phase27sEspAppDirectory -Recurse -Force
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27S/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27S/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27S/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27S project fixture was not staged into ESP"
        }
    }
    if ($Phase27T) {
        $phase27tEspDirectory = Join-Path $espDirectory "P27T"
        $phase27tEspAppDirectory = Join-Path $espDirectory "Apps/DS27T"
        Stage-Phase27TProject $phase27tEspDirectory
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $phase27tEspAppDirectory) | Out-Null
        if (Test-Path -LiteralPath $phase27tEspAppDirectory) { Remove-Item $phase27tEspAppDirectory -Recurse -Force }
        Copy-Item $phase27tAppDirectory $phase27tEspAppDirectory -Recurse -Force
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27T/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27T/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27T/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27T project fixture was not staged into ESP"
        }
    }
    if ($Phase27U) {
        $phase27uEspDirectory = Join-Path $espDirectory "P27U"
        Stage-Phase27UProject $phase27uEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27U/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27U/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27U/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27U project fixture was not staged into ESP"
        }
    }
    if ($Phase27V) {
        $phase27vEspDirectory = Join-Path $espDirectory "P27V"
        Stage-Phase27VProject $phase27vEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27V/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27V/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27V/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27V/include/point.h") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27V/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27V project fixture was not staged into ESP"
        }
    }
    if ($Phase27W) {
        $phase27wEspDirectory = Join-Path $espDirectory "P27W"
        Stage-Phase27WProject $phase27wEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27W/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27W/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27W/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27W/include/phase27w_value.h") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27W/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27W project fixture was not staged into ESP"
        }
    }
    if ($Phase27X) {
        $phase27xEspDirectory = Join-Path $espDirectory "P27X"
        Stage-Phase27XProject $phase27xEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27X/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27X/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27X/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27X/include/guidexos_app.h") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27X/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27X project fixture was not staged into ESP"
        }
    }
    if ($Phase27Y) {
        $phase27yEspDirectory = Join-Path $espDirectory "P27Y"
        Stage-Phase27YProject $phase27yEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27Y/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27Y/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27Y/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27Y/include/guidexos_app.h") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27Y/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27Y project fixture was not staged into ESP"
        }
    }
    if ($Phase27Z) {
        $phase27zEspDirectory = Join-Path $espDirectory "P27Z"
        Stage-Phase27ZProject $phase27zEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27Z/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27Z/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27Z/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27Z/include/guidexos_app.h") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27Z/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27Z project fixture was not staged into ESP"
        }
    }
    if ($Phase28A) {
        $phase28aEspDirectory = Join-Path $espDirectory "P28A"
        Stage-Phase28AProject $phase28aEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28A/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P28A/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28A/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28A/src/main.cpp") -PathType Leaf)) {
            throw "Phase 28A project fixture was not staged into ESP"
        }
    }
    if ($Phase28B) {
        $phase28bEspDirectory = Join-Path $espDirectory "P28B"
        Stage-Phase28BProject $phase28bEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28B/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P28B/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28B/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28B/src/main.cpp") -PathType Leaf)) {
            throw "Phase 28B project fixture was not staged into ESP"
        }
    }
    if ($Phase28C) {
        $phase28cEspDirectory = Join-Path $espDirectory "P28C"
        Stage-Phase28CProject $phase28cEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28C/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P28C/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28C/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28C/src/main.cpp") -PathType Leaf)) {
            throw "Phase 28C project fixture was not staged into ESP"
        }
    }
    if ($Phase28D) {
        $phase28dEspDirectory = Join-Path $espDirectory "P28D"
        Stage-Phase28DProject $phase28dEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28D/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P28D/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28D/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28D/src/main.cpp") -PathType Leaf)) {
            throw "Phase 28D project fixture was not staged into ESP"
        }
    }
    if ($Phase28E) {
        $phase28eEspDirectory = Join-Path $espDirectory "P28E"
        Stage-Phase28EProject $phase28eEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28E/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P28E/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28E/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28E/src/main.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28E/src/helper.cpp") -PathType Leaf)) {
            throw "Phase 28E project fixture was not staged into ESP"
        }
    }
    if ($Phase28F) {
        $phase28fEspDirectory = Join-Path $espDirectory "P28F"
        Stage-Phase28FProject $phase28fEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28F/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P28F/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28F/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28F/src/main.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28F/src/helper.cpp") -PathType Leaf)) {
            throw "Phase 28F project fixture was not staged into ESP"
        }
    }
    if ($Phase28G) {
        $phase28gEspDirectory = Join-Path $espDirectory "P28G"
        Stage-Phase28GProject $phase28gEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28G/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P28G/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28G/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28G/src/main.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28G/src/helper.cpp") -PathType Leaf)) {
            throw "Phase 28G project fixture was not staged into ESP"
        }
    }
    if ($Phase28H) {
        $phase28hEspDirectory = Join-Path $espDirectory "P28H"
        Stage-Phase28HProject $phase28hEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28H/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P28H/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28H/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28H/src/main.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28H/src/helper.cpp") -PathType Leaf)) {
            throw "Phase 28H project fixture was not staged into ESP"
        }
    }
    if ($Phase28J) {
        $phase28jEspDirectory = Join-Path $espDirectory "P28J"
        Stage-Phase28JProject $phase28jEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28J/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P28J/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28J/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28J/src/main.cpp") -PathType Leaf)) {
            throw "Phase 28J project fixture was not staged into ESP"
        }
    }
    if ($Phase28K) {
        $phase28kEspDirectory = Join-Path $espDirectory "P28K"
        Stage-Phase28KProject $phase28kEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28K/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P28K/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28K/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28K/src/main.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28K/src/helper.cpp") -PathType Leaf)) {
            throw "Phase 28K project fixture was not staged into ESP"
        }
    }
    if ($Phase28L) {
        $phase28lEspDirectory = Join-Path $espDirectory "P28L"
        Stage-Phase28LProject $phase28lEspDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28L/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P28L/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28L/app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28L/src/main.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P28L/src/helper.cpp") -PathType Leaf)) {
            throw "Phase 28L project fixture was not staged into ESP"
        }
    }
    if ($Phase28M) {
        $phase28ProjectName = if ($Phase28QOnly) { "P28Q" } elseif ($Phase28OOnly -or $Phase28POnly) { "P28O" } else { "P28M" }
        $phase28EspDirectory = Join-Path $espDirectory $phase28ProjectName
        if ($Phase28QOnly) { Stage-Phase28QProject $phase28EspDirectory }
        elseif ($Phase28OOnly -or $Phase28POnly) { Stage-Phase28OProject $phase28EspDirectory }
        else { Stage-Phase28MProject $phase28EspDirectory }
        New-Item -ItemType Directory -Force -Path (Join-Path $phase28EspDirectory "out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $phase28EspDirectory "guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $phase28EspDirectory "app/app.json") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $phase28EspDirectory "src/main.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $phase28EspDirectory "src/helper.cpp") -PathType Leaf)) {
            throw "Phase 28O/28M project fixture was not staged into ESP"
        }
        $phase28mEspPackage = Join-Path $espDirectory "Apps/DeveloperStudio"
        if ($Phase29YUseStagedDeveloperStudioPackage) {
            $stagedDeveloperStudioElf = Join-Path $phase28mEspPackage "bin/amd64/developerstudio.elf"
            if (!(Test-Path -LiteralPath (Join-Path $phase28mEspPackage "app.json") -PathType Leaf) -or
                !(Test-Path -LiteralPath $stagedDeveloperStudioElf -PathType Leaf)) {
                throw "Phase 29Y staged Developer Studio AMD64 package is missing from ESP"
            }
            $stagedDeveloperStudioHash = (Get-FileHash -LiteralPath $stagedDeveloperStudioElf -Algorithm SHA256).Hash.ToUpperInvariant()
            if ($stagedDeveloperStudioHash -cne $phase29yQualifiedDeveloperStudioSha256) {
                throw "Phase 29Y staged Developer Studio package identity mismatch: expected $phase29yQualifiedDeveloperStudioSha256, got $stagedDeveloperStudioHash"
            }
            Write-Host ("P29Y STAGED_DEVELOPER_STUDIO sha256={0} expected_sha256={1}" -f
                $stagedDeveloperStudioHash, $phase29yQualifiedDeveloperStudioSha256) -ForegroundColor DarkCyan
        } else {
            if (!(Test-Path -LiteralPath $developerStudioPackageDirectory -PathType Container) -or
                !(Test-Path -LiteralPath (Join-Path $developerStudioPackageDirectory "app.json") -PathType Leaf) -or
                !(Test-Path -LiteralPath (Join-Path $developerStudioPackageDirectory "bin/amd64/developerstudio.elf") -PathType Leaf)) {
                throw "Packaged Developer Studio is missing; build it before Phase 28M"
            }
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $phase28mEspPackage) | Out-Null
            if (Test-Path -LiteralPath $phase28mEspPackage) { Remove-Item -LiteralPath $phase28mEspPackage -Recurse -Force }
            Copy-Item $developerStudioPackageDirectory $phase28mEspPackage -Recurse -Force
        }
        if ($Phase28QOnly) {
            if (!$diagnosticSentinelGuestPath -or !$diagnosticSentinelContent) {
                throw "P29I canonical sentinel definition is missing or invalid: $diagnosticSentinelDefinition"
            }
            $sentinelFileName = Split-Path -Leaf $diagnosticSentinelGuestPath
            $sentinelPackagePath = Join-Path $phase28mEspPackage $sentinelFileName
            [IO.File]::WriteAllText($sentinelPackagePath, $diagnosticSentinelContent, [Text.Encoding]::ASCII)
            if (!(Test-Path -LiteralPath $sentinelPackagePath -PathType Leaf)) {
                throw "Phase 28Q Developer Studio diagnostic sentinel was not staged"
            }
        } elseif ($Phase28OOnly) {
            [IO.File]::WriteAllText((Join-Path $phase28mEspPackage ".phase28o-diagnostic"), "guideXOS-phase28o")
            if (!(Test-Path -LiteralPath (Join-Path $phase28mEspPackage ".phase28o-diagnostic") -PathType Leaf)) {
                throw "Phase 28O Developer Studio diagnostic sentinel was not staged"
            }
        } elseif ($Phase28POnly) {
            [IO.File]::WriteAllText((Join-Path $phase28mEspPackage ".phase28o-diagnostic"), "guideXOS-phase28o")
            [IO.File]::WriteAllText((Join-Path $phase28mEspPackage ".phase28p-diagnostic"), "guideXOS-phase28p")
            if (!(Test-Path -LiteralPath (Join-Path $phase28mEspPackage ".phase28o-diagnostic") -PathType Leaf) -or
                !(Test-Path -LiteralPath (Join-Path $phase28mEspPackage ".phase28p-diagnostic") -PathType Leaf)) {
                throw "Phase 28P Developer Studio diagnostic sentinels were not staged"
            }
        } else {
            [IO.File]::WriteAllText((Join-Path $phase28mEspPackage ".phase28m-diagnostic"), "guideXOS-phase28m")
            if (!(Test-Path -LiteralPath (Join-Path $phase28mEspPackage ".phase28m-diagnostic") -PathType Leaf)) {
                throw "Phase 28M Developer Studio diagnostic sentinel was not staged"
            }
        }
        if ($Phase28N -and -not $Phase28OOnly -and -not $Phase28POnly -and -not $Phase28QOnly) {
            [IO.File]::WriteAllText((Join-Path $phase28mEspPackage ".phase28n-diagnostic"), "guideXOS-phase28n")
            if (!(Test-Path -LiteralPath (Join-Path $phase28mEspPackage ".phase28n-diagnostic") -PathType Leaf)) {
                throw "Phase 28N Developer Studio diagnostic sentinel was not staged"
            }
        }
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "EFI/BOOT") | Out-Null
    Copy-Item (Join-Path $fixtureDirectory "r42.c") (Join-Path $espDirectory "r42.c") -Force
    Copy-Item (Join-Path $fixtureDirectory "r41.c") (Join-Path $espDirectory "r41.c") -Force
    Copy-Item (Join-Path $fixtureDirectory "bad.c") (Join-Path $espDirectory "bad.c") -Force
    Copy-Item (Join-Path $phase27dFixtureDirectory "d27a.c") (Join-Path $espDirectory "d27a.c") -Force
    Copy-Item (Join-Path $phase27dFixtureDirectory "d27b.c") (Join-Path $espDirectory "d27b.c") -Force
    Copy-Item (Join-Path $phase27dFixtureDirectory "d27c.c") (Join-Path $espDirectory "d27c.c") -Force
    Copy-Item (Join-Path $phase27gFixtureDirectory "g27expr.c") (Join-Path $espDirectory "g27expr.c") -Force
    Copy-Item (Join-Path $phase27gFixtureDirectory "g27local.c") (Join-Path $espDirectory "g27local.c") -Force
    Copy-Item (Join-Path $phase27gFixtureDirectory "g27assn.c") (Join-Path $espDirectory "g27assn.c") -Force
    Copy-Item (Join-Path $phase27gFixtureDirectory "g27preca.c") (Join-Path $espDirectory "g27preca.c") -Force
    Copy-Item (Join-Path $phase27gFixtureDirectory "g27precb.c") (Join-Path $espDirectory "g27precb.c") -Force
    Copy-Item (Join-Path $phase27gFixtureDirectory "g27unary.c") (Join-Path $espDirectory "g27unary.c") -Force
    Copy-Item (Join-Path $phase27gFixtureDirectory "g27logs.c") (Join-Path $espDirectory "g27logs.c") -Force
    Copy-Item (Join-Path $phase27gFixtureDirectory "g27unknown.c") (Join-Path $espDirectory "g27unknown.c") -Force
    Copy-Item (Join-Path $phase27gFixtureDirectory "g27duplicate.c") (Join-Path $espDirectory "g27duplicate.c") -Force
    if ($Phase27R) {
        foreach ($sourceName in @(
            "r27local.c", "r27global.c", "r27array.c", "r27dynamic.c", "r27oob.c", "r27copy.c",
            "r27assign.c", "r27param.c", "r27recursive.c", "r27invalid_address.c", "r27invalid_deref.c",
            "r27invalid_decay.c", "r27invalid_arithmetic.c", "r27invalid_type.c", "r27invalid_uninitialized.c", "r27invalid_global.c",
            "r27sig_main.c", "r27sig_math.c")) {
            Copy-Item (Join-Path $phase27rFixtureDirectory $sourceName) (Join-Path $espDirectory $sourceName) -Force
        }
    }
    if ($Phase27S) {
        foreach ($sourceName in @(
            "s27walk.c", "s27store.c", "s27retreat.c", "s27middle.c", "s27equality.c", "s27copy.c", "s27param_isolation.c", "s27condition.c", "s27onepast.c", "s27onepast_deref.c",
            "s27beyond.c", "s27before.c", "s27scalar.c", "s27adjacent.c", "s27scalar_adjacent.c",
            "s27overflow.c", "s27type.c", "s27raw.c", "s27rvalue.c", "s27recursion.c", "s27deep.c", "s27global.c",
            "s27sig_main.c", "s27sig_math.c")) {
            Copy-Item (Join-Path $phase27sFixtureDirectory $sourceName) (Join-Path $espDirectory $sourceName) -Force
        }
    }
    Copy-Item $kernelBinary (Join-Path $espDirectory "kernel.elf") -Force
    Copy-Item $bootloaderBinary (Join-Path $espDirectory "EFI/BOOT/BOOTX64.EFI") -Force
    if ($Phase27E -or $Phase27F) {
        Copy-Item $phase27eFixtureDirectory (Join-Path $espDirectory "P27E") -Recurse -Force
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "Apps") | Out-Null
        Copy-Item $phase27eAppDirectory (Join-Path $espDirectory "Apps/DS27E") -Recurse -Force
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27E/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27E/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27E project fixture was not staged into ESP"
        }
    }
    if ($Phase27F) {
        Copy-Item $phase27fFixtureDirectory (Join-Path $espDirectory "P27F") -Recurse -Force
        Copy-Item $phase27fAppDirectory (Join-Path $espDirectory "Apps/DS27F") -Recurse -Force
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27F/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27F/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27F project fixture was not staged into ESP"
        }
    }
    if ($Phase27G) {
        Copy-Item $phase27gFixtureDirectory (Join-Path $espDirectory "P27G") -Recurse -Force
        Copy-Item $phase27gAppDirectory (Join-Path $espDirectory "Apps/DS27G") -Recurse -Force
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27G/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27G/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27G project fixture was not staged into ESP"
        }
    }
    if ($Phase27H) {
        Stage-Phase27HProject (Join-Path $espDirectory "P27H")
        Copy-Item $phase27hAppDirectory (Join-Path $espDirectory "Apps/DS27H") -Recurse -Force
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27H/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27H/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27H project fixture was not staged into ESP"
        }
    }
    if ($Phase27I) {
        Stage-Phase27IProject (Join-Path $espDirectory "P27I")
        Copy-Item $phase27iAppDirectory (Join-Path $espDirectory "Apps/DS27I") -Recurse -Force
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27I/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27I/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27I project fixture was not staged into ESP"
        }
    }
    if ($Phase27J) {
        Stage-Phase27JProject (Join-Path $espDirectory "P27J")
        Copy-Item $phase27jAppDirectory (Join-Path $espDirectory "Apps/DS27J") -Recurse -Force
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27J/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27J/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27J project fixture was not staged into ESP"
        }
    }
    if ($Phase27K) {
        Stage-Phase27KProject (Join-Path $espDirectory "P27K")
        Copy-Item $phase27kAppDirectory (Join-Path $espDirectory "Apps/DS27K") -Recurse -Force
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27K/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27K/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27K project fixture was not staged into ESP"
        }
    }
    if ($Phase27L) {
        Stage-Phase27LProject (Join-Path $espDirectory "P27L")
        Copy-Item $phase27lAppDirectory (Join-Path $espDirectory "Apps/DS27L") -Recurse -Force
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27L/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27L/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27L project fixture was not staged into ESP"
        }
    }
    if ($Phase27M) {
        Stage-Phase27MProject (Join-Path $espDirectory "P27M")
        Copy-Item $phase27mAppDirectory (Join-Path $espDirectory "Apps/DS27M") -Recurse -Force
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27M/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27M/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27M project fixture was not staged into ESP"
        }
    }
    if ($Phase27N) {
        Stage-Phase27NProject (Join-Path $espDirectory "P27N")
        Copy-Item $phase27nAppDirectory (Join-Path $espDirectory "Apps/DS27N") -Recurse -Force
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27N/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27N/src/helpers.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27N/src/main.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27N/src/math.cpp") -PathType Leaf)) {
            throw "Phase 27N project fixture was not staged into ESP"
        }
    }
    if ($Phase27O) {
        Stage-Phase27OProject (Join-Path $espDirectory "P27O")
        Copy-Item $phase27oAppDirectory (Join-Path $espDirectory "Apps/DS27O") -Recurse -Force
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27O/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27O/src/main.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27O/src/math.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27O/src/state.cpp") -PathType Leaf)) {
            throw "Phase 27O project fixture was not staged into ESP"
        }
    }
    if ($Phase27P) {
        Stage-Phase27PProject (Join-Path $espDirectory "P27P")
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27P/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27P/src/main.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27P/src/math.cpp") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27P/src/state.cpp") -PathType Leaf)) {
            throw "Phase 27P project fixture was not staged into ESP"
        }
    }
    if ($Phase27Q) {
        $phase27qEspDirectory = Join-Path $espDirectory "P27Q"
        $phase27qEspAppDirectory = Join-Path $espDirectory "Apps/DS27Q"
        if (Test-Path $phase27qEspDirectory) {
            Remove-Item -LiteralPath $phase27qEspDirectory -Recurse -Force
        }
        if (Test-Path $phase27qEspAppDirectory) {
            Remove-Item -LiteralPath $phase27qEspAppDirectory -Recurse -Force
        }
        Copy-Item $phase27qFixtureDirectory $phase27qEspDirectory -Recurse -Force
        Copy-Item $phase27qAppDirectory $phase27qEspAppDirectory -Recurse -Force
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27Q/out") | Out-Null
        if (!(Test-Path -LiteralPath (Join-Path $espDirectory "P27Q/guidexos.project") -PathType Leaf) -or
            !(Test-Path -LiteralPath (Join-Path $espDirectory "P27Q/src/main.cpp") -PathType Leaf)) {
            throw "Phase 27Q project fixture was not staged into ESP"
        }
    }

    # Each boot receives a clean guest output namespace. The compiler itself
    # creates/replaces these files through guideXOS VFS path-level operations.
    foreach ($relativePath in @(
        "r42.elf", "r42b.elf", "r41.elf", "bad.elf",
        "p27magic.elf", "p27arch.elf", "p27entry.elf", "p27out.elf", "p27trunc.elf",
        "p27bnd.elf", "p27addr.elf", "d27a.elf", "d27b.elf", "d27c.elf",
        "g27expr.elf", "g27local.elf", "g27assn.elf", "g27preca.elf", "g27precb.elf", "g27unary.elf", "g27logs.elf", "g27unknown.elf", "g27duplicate.elf", "g27deta.elf", "g27detb.elf", "g27reco.elf",
        "h27eq.elf", "h27eqfalse.elf", "h27cmp.elf", "h27if.elf", "h27suppress.elf", "h27ifelse.elf", "h27else.elf", "h27nested.elf", "h27truthy.elf", "h27falsy.elf", "h27assign.elf", "h27missing.elf", "h27invalid.elf", "h27deta.elf", "h27detb.elf", "h27reco.elf",
        "i27and11.elf", "i27and10.elf", "i27and01.elf", "i27and00.elf", "i27or11.elf", "i27or10.elf", "i27or01.elf", "i27or00.elf", "i27canonicaland.elf", "i27canonicalor.elf", "i27preca.elf", "i27precb.elf", "i27precc.elf", "i27andif.elf", "i27orif.elf", "i27mixed.elf", "i27nested.elf", "i27assign.elf", "i27shortand.elf", "i27shortor.elf", "i27invalid.elf", "i27singleand.elf", "i27singleor.elf", "i27and.elf", "i27or.elf", "deta.elf", "detb.elf",
        "j27basic.elf", "j27sum.elf", "j27zero.elf", "j27reeval.elf", "j27logical.elf", "j27logical_or.elf", "j27ifwhile.elf", "j27whileif.elf", "j27nested.elf", "j27bodydecl.elf", "j27calls.elf", "j27runtime1.elf", "j27runtime2.elf", "j27return.elf", "j27invalid_empty.elf", "j27invalid_relational.elf", "j27missing.elf", "j27deta.elf", "j27detb.elf", "j27reco.elf",
        "k27basic.elf", "k27cont.elf", "k27continue.elf", "k27break.elf", "k27combined.elf", "k27deta.elf", "k27detb.elf",
        "l27primary.elf", "l27deta.elf", "l27detb.elf", "m27primary.elf")) {
        $target = Join-Path $espDirectory $relativePath
        if (Test-Path $target) { Remove-Item -LiteralPath $target -Force }
    }

    for ($run = 1; $run -le $BootCount; ++$run) {
        $finalEspAudit = $null
        if ($run -gt 1) {
            foreach ($source in @(
                @{ Fixture = (Join-Path $fixtureDirectory "r42.c"); Target = "r42.c" },
                @{ Fixture = (Join-Path $fixtureDirectory "r41.c"); Target = "r41.c" },
                @{ Fixture = (Join-Path $fixtureDirectory "bad.c"); Target = "bad.c" },
                @{ Fixture = (Join-Path $phase27dFixtureDirectory "d27a.c"); Target = "d27a.c" },
                @{ Fixture = (Join-Path $phase27dFixtureDirectory "d27b.c"); Target = "d27b.c" },
                @{ Fixture = (Join-Path $phase27dFixtureDirectory "d27c.c"); Target = "d27c.c" },
                @{ Fixture = (Join-Path $phase27gFixtureDirectory "g27expr.c"); Target = "g27expr.c" },
                @{ Fixture = (Join-Path $phase27gFixtureDirectory "g27local.c"); Target = "g27local.c" },
                @{ Fixture = (Join-Path $phase27gFixtureDirectory "g27assn.c"); Target = "g27assn.c" },
                @{ Fixture = (Join-Path $phase27gFixtureDirectory "g27preca.c"); Target = "g27preca.c" },
                @{ Fixture = (Join-Path $phase27gFixtureDirectory "g27precb.c"); Target = "g27precb.c" },
                @{ Fixture = (Join-Path $phase27gFixtureDirectory "g27unary.c"); Target = "g27unary.c" },
                @{ Fixture = (Join-Path $phase27gFixtureDirectory "g27logs.c"); Target = "g27logs.c" },
                @{ Fixture = (Join-Path $phase27gFixtureDirectory "g27unknown.c"); Target = "g27unknown.c" },
                @{ Fixture = (Join-Path $phase27gFixtureDirectory "g27duplicate.c"); Target = "g27duplicate.c" }
            )) {
                Copy-Item $source.Fixture (Join-Path $espDirectory $source.Target) -Force
            }
            if ($Phase27K) {
                foreach ($sourceName in @(
                    "k27basic.c", "k27continue.c", "k27break_if.c", "k27continue_if.c", "k27combined.c",
                    "k27skip_tail.c", "k27break_tail.c", "k27nested_break.c", "k27nested_continue.c",
                    "k27host_continue.c", "k27host_break.c", "k27break_outside.c", "k27continue_outside.c",
                    "k27invalid_break.c", "k27invalid_continue.c", "k27missing_break_return.c",
                    "k27missing_continue_return.c", "k27capacity.c")) {
                    Copy-Item (Join-Path $phase27kFixtureDirectory $sourceName) (Join-Path $espDirectory $sourceName) -Force
                }
            }
            if ($Phase27L) {
                foreach ($sourceName in @(
                    "l27zero.c", "l27one.c", "l27multi.c", "l27four.c", "l27nested.c", "l27expr.c",
                    "l27condition.c", "l27loop.c", "l27if.c", "l27control.c", "l27forward.c", "l27backward.c",
                    "l27isolation.c", "l27param.c", "l27entry.c", "l27missing.c", "l27duplicate_param.c",
                    "l27duplicate_function.c", "l27param_limit.c", "l27arg_count.c", "l27unknown.c", "l27recursion.c")) {
                    Copy-Item (Join-Path $phase27lFixtureDirectory $sourceName) (Join-Path $espDirectory $sourceName) -Force
                }
            }
            if ($Phase27M) {
                foreach ($sourceName in @(
                    "m27recursive.c", "m27local.c", "m27param.c", "m27control.c", "m27loop.c",
                    "m27nested.c", "m27expression.c", "m27mutual.c", "m27boundary.c",
                    "m27overboundary.c", "m27deep.c")) {
                    Copy-Item (Join-Path $phase27mFixtureDirectory $sourceName) (Join-Path $espDirectory $sourceName) -Force
                }
            }
            if ($Phase27R) {
                foreach ($sourceName in @(
                    "r27local.c", "r27global.c", "r27array.c", "r27dynamic.c", "r27oob.c", "r27copy.c",
                    "r27assign.c", "r27param.c", "r27recursive.c", "r27invalid_address.c", "r27invalid_deref.c",
                    "r27invalid_decay.c", "r27invalid_arithmetic.c", "r27invalid_type.c", "r27invalid_uninitialized.c", "r27invalid_global.c",
                    "r27sig_main.c", "r27sig_math.c")) {
                    Copy-Item (Join-Path $phase27rFixtureDirectory $sourceName) (Join-Path $espDirectory $sourceName) -Force
                }
            }
            foreach ($relativePath in @(
                "r42.elf", "r42b.elf", "r41.elf", "bad.elf",
                "p27magic.elf", "p27arch.elf", "p27entry.elf", "p27out.elf", "p27trunc.elf",
                "p27bnd.elf", "p27addr.elf", "d27a.elf", "d27b.elf", "d27c.elf",
                "g27expr.elf", "g27local.elf", "g27assn.elf", "g27preca.elf", "g27precb.elf", "g27unary.elf", "g27logs.elf", "g27unknown.elf", "g27duplicate.elf", "g27deta.elf", "g27detb.elf", "g27reco.elf",
                "h27eq.elf", "h27eqfalse.elf", "h27cmp.elf", "h27if.elf", "h27suppress.elf", "h27ifelse.elf", "h27else.elf", "h27nested.elf", "h27truthy.elf", "h27falsy.elf", "h27assign.elf", "h27missing.elf", "h27invalid.elf", "h27deta.elf", "h27detb.elf", "h27reco.elf",
                "i27and11.elf", "i27and10.elf", "i27and01.elf", "i27and00.elf", "i27or11.elf", "i27or10.elf", "i27or01.elf", "i27or00.elf", "i27canonicaland.elf", "i27canonicalor.elf", "i27preca.elf", "i27precb.elf", "i27precc.elf", "i27andif.elf", "i27orif.elf", "i27mixed.elf", "i27nested.elf", "i27assign.elf", "i27shortand.elf", "i27shortor.elf", "i27invalid.elf", "i27singleand.elf", "i27singleor.elf", "i27and.elf", "i27or.elf", "deta.elf", "detb.elf",
                "j27basic.elf", "j27sum.elf", "j27zero.elf", "j27reeval.elf", "j27logical.elf", "j27logical_or.elf", "j27ifwhile.elf", "j27whileif.elf", "j27nested.elf", "j27bodydecl.elf", "j27calls.elf", "j27runtime1.elf", "j27runtime2.elf", "j27return.elf", "j27invalid_empty.elf", "j27invalid_relational.elf", "j27missing.elf", "j27deta.elf", "j27detb.elf", "j27reco.elf",
                "k27basic.elf", "k27cont.elf", "k27continue.elf", "k27break.elf", "k27combined.elf", "k27deta.elf", "k27detb.elf",
                "l27primary.elf", "l27deta.elf", "l27detb.elf", "m27primary.elf", "m27deta.elf", "m27detb.elf",
                "r27local.elf", "r27global.elf", "r27array.elf", "r27dynamic.elf", "r27oob.elf", "r27copy.elf", "r27assign.elf", "r27param.elf", "r27recursive.elf", "r27sig.elf", "r27main.elf")) {
                $target = Join-Path $espDirectory $relativePath
                if (Test-Path $target) { Remove-Item -LiteralPath $target -Force }
            }
        }
        if (($Phase27E -or $Phase27F) -and $run -gt 1) {
            $projectTarget = Join-Path $espDirectory "P27E"
            if (Test-Path $projectTarget) { Remove-Item -LiteralPath $projectTarget -Recurse -Force }
            Copy-Item $phase27eFixtureDirectory $projectTarget -Recurse -Force
        }
        if ($Phase27F -and $run -gt 1) {
            $projectTarget = Join-Path $espDirectory "P27F"
            if (Test-Path $projectTarget) { Remove-Item -LiteralPath $projectTarget -Recurse -Force }
            Copy-Item $phase27fFixtureDirectory $projectTarget -Recurse -Force
        }
        if ($Phase27G -and $run -gt 1) {
            $projectTarget = Join-Path $espDirectory "P27G"
            if (Test-Path $projectTarget) { Remove-Item -LiteralPath $projectTarget -Recurse -Force }
            Copy-Item $phase27gFixtureDirectory $projectTarget -Recurse -Force
        }
        if ($Phase27H -and $run -gt 1) {
            $projectTarget = Join-Path $espDirectory "P27H"
            if (Test-Path $projectTarget) { Remove-Item -LiteralPath $projectTarget -Recurse -Force }
            Stage-Phase27HProject $projectTarget
        }
        if ($Phase27I -and $run -gt 1) {
            $projectTarget = Join-Path $espDirectory "P27I"
            if (Test-Path $projectTarget) { Remove-Item -LiteralPath $projectTarget -Recurse -Force }
            Stage-Phase27IProject $projectTarget
        }
        if ($Phase27J -and $run -gt 1) {
            $projectTarget = Join-Path $espDirectory "P27J"
            if (Test-Path $projectTarget) { Remove-Item -LiteralPath $projectTarget -Recurse -Force }
            Stage-Phase27JProject $projectTarget
        }
        if ($Phase27K -and $run -gt 1) {
            $projectTarget = Join-Path $espDirectory "P27K"
            if (Test-Path $projectTarget) { Remove-Item $projectTarget -Recurse -Force }
            Stage-Phase27KProject $projectTarget
        }
            if ($Phase27L -and $run -gt 1) {
                $projectTarget = Join-Path $espDirectory "P27L"
                if (Test-Path $projectTarget) { Remove-Item $projectTarget -Recurse -Force }
                Stage-Phase27LProject $projectTarget
            }
            if ($Phase27M -and $run -gt 1) {
                $projectTarget = Join-Path $espDirectory "P27M"
                if (Test-Path $projectTarget) { Remove-Item $projectTarget -Recurse -Force }
                Stage-Phase27MProject $projectTarget
            }
            if ($Phase27N -and $run -gt 1) {
                $projectTarget = Join-Path $espDirectory "P27N"
                if (Test-Path $projectTarget) { Remove-Item -LiteralPath $projectTarget -Recurse -Force }
                Stage-Phase27NProject $projectTarget
            }
            if ($Phase27O -and $run -gt 1) {
                $projectTarget = Join-Path $espDirectory "P27O"
                if (Test-Path $projectTarget) { Remove-Item -LiteralPath $projectTarget -Recurse -Force }
                Stage-Phase27OProject $projectTarget
            }
            if ($Phase27P -and $run -gt 1) {
                $projectTarget = Join-Path $espDirectory "P27P"
                if (Test-Path $projectTarget) { Remove-Item -LiteralPath $projectTarget -Recurse -Force }
                Stage-Phase27PProject $projectTarget
            }
            if ($Phase27R -and $run -gt 1) {
                Stage-Phase27RProject (Join-Path $espDirectory "P27R")
                New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27R/out") | Out-Null
            }
            if ($Phase27S -and $run -gt 1) {
                Stage-Phase27SProject (Join-Path $espDirectory "P27S")
                New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27S/out") | Out-Null
            }
    if ($Phase27T -and $run -gt 1) {
        Stage-Phase27TProject (Join-Path $espDirectory "P27T")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27T/out") | Out-Null
    }
    if ($Phase27U -and $run -gt 1) {
        Stage-Phase27UProject (Join-Path $espDirectory "P27U")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27U/out") | Out-Null
    }
    if ($Phase27W -and $run -gt 1) {
        Stage-Phase27WProject (Join-Path $espDirectory "P27W")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27W/out") | Out-Null
    }
    if ($Phase27X -and $run -gt 1) {
        Stage-Phase27XProject (Join-Path $espDirectory "P27X")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27X/out") | Out-Null
    }
    if ($Phase27Y -and $run -gt 1) {
        Stage-Phase27YProject (Join-Path $espDirectory "P27Y")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27Y/out") | Out-Null
    }
    if ($Phase27Z -and $run -gt 1) {
        Stage-Phase27ZProject (Join-Path $espDirectory "P27Z")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P27Z/out") | Out-Null
    }
    if ($Phase28A -and $run -gt 1) {
        Stage-Phase28AProject (Join-Path $espDirectory "P28A")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28A/out") | Out-Null
    }
    if ($Phase28B -and $run -gt 1) {
        Stage-Phase28BProject (Join-Path $espDirectory "P28B")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28B/out") | Out-Null
    }
    if ($Phase28C -and $run -gt 1) {
        Stage-Phase28CProject (Join-Path $espDirectory "P28C")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28C/out") | Out-Null
    }
    if ($Phase28D -and $run -gt 1) {
        Stage-Phase28DProject (Join-Path $espDirectory "P28D")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28D/out") | Out-Null
    }
    if ($Phase28E -and $run -gt 1) {
        Stage-Phase28EProject (Join-Path $espDirectory "P28E")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28E/out") | Out-Null
    }
    if ($Phase28F -and $run -gt 1) {
        Stage-Phase28FProject (Join-Path $espDirectory "P28F")
        New-Item -ItemType Directory -Force -Path (Join-Path $espDirectory "P28F/out") | Out-Null
    }
    if ($Phase28G -and $run -gt 1) {
        $phase28gRunDirectory = Join-Path $espDirectory "P28G"
        if (Test-Path -LiteralPath $phase28gRunDirectory) {
            Remove-Item -LiteralPath $phase28gRunDirectory -Recurse -Force
        }
        Stage-Phase28GProject $phase28gRunDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $phase28gRunDirectory "out") | Out-Null
    }
    if ($Phase28H -and $run -gt 1) {
        $phase28hRunDirectory = Join-Path $espDirectory "P28H"
        if (Test-Path -LiteralPath $phase28hRunDirectory) {
            Remove-Item -LiteralPath $phase28hRunDirectory -Recurse -Force
        }
        Stage-Phase28HProject $phase28hRunDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $phase28hRunDirectory "out") | Out-Null
    }
    if ($Phase28J -and $run -gt 1) {
        $phase28jRunDirectory = Join-Path $espDirectory "P28J"
        if (Test-Path -LiteralPath $phase28jRunDirectory) {
            Remove-Item -LiteralPath $phase28jRunDirectory -Recurse -Force
        }
        Stage-Phase28JProject $phase28jRunDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $phase28jRunDirectory "out") | Out-Null
    }
    if ($Phase28K -and $run -gt 1) {
        $phase28kRunDirectory = Join-Path $espDirectory "P28K"
        if (Test-Path -LiteralPath $phase28kRunDirectory) {
            Remove-Item -LiteralPath $phase28kRunDirectory -Recurse -Force
        }
        Stage-Phase28KProject $phase28kRunDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $phase28kRunDirectory "out") | Out-Null
    }
    if ($Phase28L -and $run -gt 1) {
        $phase28lRunDirectory = Join-Path $espDirectory "P28L"
        if (Test-Path -LiteralPath $phase28lRunDirectory) {
            Remove-Item -LiteralPath $phase28lRunDirectory -Recurse -Force
        }
        Stage-Phase28LProject $phase28lRunDirectory
        New-Item -ItemType Directory -Force -Path (Join-Path $phase28lRunDirectory "out") | Out-Null
    }
    if ($Phase28M -and $run -gt 1) {
        $phase28RunName = if ($Phase28QOnly) { "P28Q" } elseif ($Phase28OOnly -or $Phase28POnly) { "P28O" } else { "P28M" }
        $phase28RunDirectory = Join-Path $espDirectory $phase28RunName
        if ($Phase28QOnly) { Stage-Phase28QProject $phase28RunDirectory }
        elseif ($Phase28OOnly -or $Phase28POnly) { Stage-Phase28OProject $phase28RunDirectory }
        else { Stage-Phase28MProject $phase28RunDirectory }
        New-Item -ItemType Directory -Force -Path (Join-Path $phase28RunDirectory "out") | Out-Null
    }
        # Every QEMU invocation gets its own disposable directory-backed FAT
        # image. Guest writes must not become the input state of the next
        # requested fresh boot.
        $activeEspStageId = if ($Phase29ISentinelOnly -or $Phase29LOwnershipGate) { New-P29JStageId } else { [guid]::NewGuid().ToString('N') }
        $activeEspDirectory = Join-Path $tempDirectory ("esp-boot{0}-{1}" -f $run, $activeEspStageId)
        $resolvedTempDirectory = [IO.Path]::GetFullPath($tempDirectory).TrimEnd([IO.Path]::DirectorySeparatorChar)
        $resolvedActiveEspDirectory = [IO.Path]::GetFullPath($activeEspDirectory).TrimEnd([IO.Path]::DirectorySeparatorChar)
        if (!$resolvedActiveEspDirectory.StartsWith($resolvedTempDirectory + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
            throw "P28Z BOOT_IMAGE safety check rejected active ESP path: $activeEspDirectory"
        }
        if (Test-Path -LiteralPath $activeEspDirectory) {
            Remove-Item -LiteralPath $activeEspDirectory -Recurse -Force
        }
        Copy-Item $espDirectory $activeEspDirectory -Recurse -Force
        if ($Phase28OOnly) {
            $activePhase28OProjectDirectory = Join-Path $activeEspDirectory "P28O"
            # The Phase 28O fixture is the checked-in source tree on boot 1,
            # so Stage-Phase28OProject intentionally does not copy or mutate
            # it. Materialize the empty compiler output tree in each disposable
            # ESP copy so the guest FAT filesystem does not need nested mkdirs.
            New-Item -ItemType Directory -Force -Path @(
                (Join-Path $activePhase28OProjectDirectory "build/bin/amd64"),
                (Join-Path $activePhase28OProjectDirectory "build/obj/amd64")
            ) | Out-Null
        }
        if ($Phase29ISentinelOnly -or $Phase29LOwnershipGate) {
            $hostTracePath = Join-Path $tempDirectory ("boot{0}.host-trace.log" -f $run)
            Write-P29JHostTrace $hostTracePath 'P29J HOST 01 stage_created' ("boot={0} stage_id={1} runner_pid={2} runner_start_utc={3} esp={4} source={5}" -f
                $run, $activeEspStageId, $PID, [DateTime]::UtcNow.ToString('o'), [IO.Path]::GetFullPath($activeEspDirectory), [IO.Path]::GetFullPath($espDirectory))
        }
        if ($Phase28QOnly) {
            if (!$diagnosticSentinelGuestPath -or !$diagnosticSentinelContent) {
                throw "P29I canonical sentinel definition is missing or invalid: $diagnosticSentinelDefinition"
            }
            $sentinelRelativePath = $diagnosticSentinelGuestPath.TrimStart('/').Replace('/', [IO.Path]::DirectorySeparatorChar)
            $activePhase28QSentinel = Join-Path $activeEspDirectory $sentinelRelativePath
            if (!(Test-Path -LiteralPath $activePhase28QSentinel -PathType Leaf)) {
                throw "P28Y STARTUP staging failed on fresh boot ${run}: Phase 28Q launch request sentinel missing from active ESP"
            }
            $activeSentinelText = [IO.File]::ReadAllText($activePhase28QSentinel)
            if ($activeSentinelText -cne $diagnosticSentinelContent) {
                throw "P29I final staging verification failed on fresh boot ${run}: canonical sentinel content mismatch"
            }
            Write-Host ("P28Y STARTUP boot={0} launch_request_staged=present" -f $run)
            if ($Phase29ISentinelOnly -or $Phase29LOwnershipGate) {
                Write-P29JHostTrace $hostTracePath 'P29J HOST staging_writes_complete' ("boot={0} stage_id={1} esp={2}" -f
                    $run, $activeEspStageId, [IO.Path]::GetFullPath($activeEspDirectory))
            }
            $finalEspAudit = Assert-Phase28ZBootImage $run $activeEspDirectory $activeEspStageId
        }
        Invoke-QemuProofBoot $run $qemu $finalEspAudit
    }

    # The guest compiler writes its artifacts through the boot-time VFS.  The
    # default smoke image is memory-backed during a boot, so the guest emits
    # exact generated bytes over serial for independent host-side inspection.
    $finalSerial = Read-SerialText (Join-Path $tempDirectory ("boot{0}.serial.log" -f $BootCount))
    $serialArtifacts = @("r42")
    foreach ($candidate in @("d27a", "d27b", "d27c", "f28main", "g28main", "h28main", "j28main", "k28main", "l28main")) {
        if ($finalSerial -match [regex]::Escape("artifact_begin=$candidate")) {
            $serialArtifacts += $candidate
        }
    }
    foreach ($artifact in $serialArtifacts) {
        Export-SerialArtifact $finalSerial $artifact (Join-Path $evidenceDirectory ($artifact + ".elf"))
    }
    if ($Phase27G) {
        Export-SerialArtifact $finalSerial "g27local" (Join-Path $evidenceDirectory "g27local.elf")
    }
    if ($Phase27H) {
        Export-SerialArtifact $finalSerial "h27ifelse" (Join-Path $evidenceDirectory "h27ifelse.elf")
    }
    if ($Phase27I) {
        Export-SerialArtifact $finalSerial "i27and" (Join-Path $evidenceDirectory "i27and.elf")
        Export-SerialArtifact $finalSerial "i27or" (Join-Path $evidenceDirectory "i27or.elf")
    }
    if ($Phase27J) {
        Export-SerialArtifact $finalSerial "j27sum" (Join-Path $evidenceDirectory "j27sum.elf")
    }
    if ($Phase27K) {
        Export-SerialArtifact $finalSerial "k27break" (Join-Path $evidenceDirectory "k27break.elf")
        Export-SerialArtifact $finalSerial "k27continue" (Join-Path $evidenceDirectory "k27continue.elf")
        Export-SerialArtifact $finalSerial "k27combined" (Join-Path $evidenceDirectory "k27combined.elf")
    }
    if ($Phase27L) {
        Export-SerialArtifact $finalSerial "l27primary" (Join-Path $evidenceDirectory "l27primary.elf")
    }
    if ($Phase27M) {
        Export-SerialArtifact $finalSerial "m27primary" (Join-Path $evidenceDirectory "m27primary.elf")
    }
    if ($Phase27N) {
        Export-SerialArtifact $finalSerial "n27primary" (Join-Path $evidenceDirectory "n27primary.elf")
    }
    if ($Phase27O) {
        Export-SerialArtifact $finalSerial "o27primary" (Join-Path $evidenceDirectory "o27primary.elf")
    }
    if ($Phase27Q) {
        Export-SerialArtifact $finalSerial "q27main" (Join-Path $evidenceDirectory "q27main.elf")
    }
    if ($Phase27R) {
        Export-SerialArtifact $finalSerial "r27main" (Join-Path $evidenceDirectory "r27main.elf")
    }
    if ($Phase27S) {
        Export-SerialArtifact $finalSerial "s27main" (Join-Path $evidenceDirectory "s27main.elf")
    }
    if ($Phase27T) {
        Export-SerialArtifact $finalSerial "t27glob" (Join-Path $evidenceDirectory "t27glob.elf")
    }
    if ($Phase27T) {
        Export-SerialArtifact $finalSerial "t27main" (Join-Path $evidenceDirectory "t27main.elf")
    }
    if ($Phase27U) {
        Export-SerialArtifact $finalSerial "u27main" (Join-Path $evidenceDirectory "u27main.elf")
    }
    if ($Phase27V) {
        Export-SerialArtifact $finalSerial "v27main" (Join-Path $evidenceDirectory "v27main.elf")
    }
    if ($Phase27W) {
        Export-SerialArtifact $finalSerial "w27main" (Join-Path $evidenceDirectory "w27main.elf")
    }
    if ($Phase27X) {
        Export-SerialArtifact $finalSerial "x27main" (Join-Path $evidenceDirectory "x27main.elf")
    }
    if ($Phase27Y) {
        Export-SerialArtifact $finalSerial "y27main" (Join-Path $evidenceDirectory "y27main.elf")
    }
    if ($Phase27Z) {
        Export-SerialArtifact $finalSerial "z27main" (Join-Path $evidenceDirectory "z27main.elf")
    }
    if ($Phase28A) {
        Export-SerialArtifact $finalSerial "a28main" (Join-Path $evidenceDirectory "a28main.elf")
    }
    if ($Phase28B) {
        Export-SerialArtifact $finalSerial "b28main" (Join-Path $evidenceDirectory "b28main.elf")
    }
    if ($Phase28C) {
        Export-SerialArtifact $finalSerial "c28main" (Join-Path $evidenceDirectory "c28main.elf")
    }
    if ($Phase28D) {
        Export-SerialArtifact $finalSerial "d28main" (Join-Path $evidenceDirectory "d28main.elf")
    }
    if ($Phase28E) {
        Export-SerialArtifact $finalSerial "e28main" (Join-Path $evidenceDirectory "e28main.elf")
    }
    if ($Phase28F) {
        Export-SerialArtifact $finalSerial "f28main" (Join-Path $evidenceDirectory "f28main.elf")
    }
    if ($Phase28G) {
        Export-SerialArtifact $finalSerial "g28main" (Join-Path $evidenceDirectory "g28main.elf")
    }
    if ($Phase28H) {
        Export-SerialArtifact $finalSerial "h28main" (Join-Path $evidenceDirectory "h28main.elf")
    }
    if ($Phase28J) {
        Export-SerialArtifact $finalSerial "j28main" (Join-Path $evidenceDirectory "j28main.elf")
    }
    if ($Phase28K) {
        Export-SerialArtifact $finalSerial "k28main" (Join-Path $evidenceDirectory "k28main.elf")
    }
    if ($Phase28L) {
        Export-SerialArtifact $finalSerial "l28main" (Join-Path $evidenceDirectory "l28main.elf")
    }

    $readelf = Get-RequiredTool "readelf" ""
    $objdump = Get-RequiredTool "objdump" ""
    Write-Host "--- external audit of guest-generated r42.elf ---" -ForegroundColor Cyan
    & $readelf -h -l (Join-Path $evidenceDirectory "r42.elf")
    # The bootstrap intentionally omits section metadata. Ask objdump to audit
    # the ELF's known file-backed code range as a raw AMD64 view.
    & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
        --start-address=0x10001000 --stop-address=0x10001006 (Join-Path $evidenceDirectory "r42.elf")
    if ($LASTEXITCODE -ne 0) { throw "external ELF inspection failed" }
    Write-Host "--- external audit of guest-generated d27a.elf ---" -ForegroundColor Cyan
    & $readelf -h -l (Join-Path $evidenceDirectory "d27a.elf")
    & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
        --start-address=0x10001000 --stop-address=0x10001022 (Join-Path $evidenceDirectory "d27a.elf")
    if ($LASTEXITCODE -ne 0) { throw "external Phase 27D ELF inspection failed" }
    if ($Phase27Q) {
        Write-Host "--- external audit of guest-generated q27main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "q27main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "q27main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27Q ELF inspection failed" }
    }
    if ($Phase27R) {
        Write-Host "--- external audit of guest-generated r27main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "r27main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "r27main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27R ELF inspection failed" }
    }
    if ($Phase27S) {
        Write-Host "--- external audit of guest-generated s27main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "s27main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "s27main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27S ELF inspection failed" }
    }
    if ($Phase27T) {
        Write-Host "--- external audit of guest-generated t27main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "t27main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "t27main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27T ELF inspection failed" }
    }
    if ($Phase27U) {
        Write-Host "--- external audit of guest-generated u27main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "u27main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "u27main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27U ELF inspection failed" }
    }
    if ($Phase27V) {
        Write-Host "--- external audit of guest-generated v27main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "v27main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "v27main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27V ELF inspection failed" }
    }
    if ($Phase27W) {
        Write-Host "--- external audit of guest-generated w27main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "w27main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "w27main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27W ELF inspection failed" }
    }
    if ($Phase27X) {
        Write-Host "--- external audit of guest-generated x27main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "x27main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "x27main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27X ELF inspection failed" }
    }
    if ($Phase27Y) {
        Write-Host "--- external audit of guest-generated y27main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "y27main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "y27main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27Y ELF inspection failed" }
    }
    if ($Phase27Z) {
        Write-Host "--- external audit of guest-generated z27main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "z27main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "z27main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27Z ELF inspection failed" }
    }
    if ($Phase28A) {
        Write-Host "--- external audit of guest-generated a28main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "a28main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "a28main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 28A ELF inspection failed" }
    }
    if ($Phase28B) {
        Write-Host "--- external audit of guest-generated b28main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "b28main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "b28main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 28B ELF inspection failed" }
    }
    if ($Phase28C) {
        Write-Host "--- external audit of guest-generated c28main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "c28main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "c28main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 28C ELF inspection failed" }
    }
    if ($Phase28D) {
        Write-Host "--- external audit of guest-generated d28main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "d28main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "d28main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 28D ELF inspection failed" }
    }
    if ($Phase28E) {
        Write-Host "--- external audit of guest-generated e28main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "e28main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "e28main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 28E ELF inspection failed" }
    }
    if ($Phase28F) {
        Write-Host "--- external audit of guest-generated f28main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "f28main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "f28main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 28F ELF inspection failed" }
    }
    if ($Phase28G) {
        Write-Host "--- external audit of guest-generated g28main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "g28main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "g28main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 28G ELF inspection failed" }
    }
    if ($Phase28H) {
        Write-Host "--- external audit of guest-generated h28main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "h28main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "h28main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 28H ELF inspection failed" }
    }
    if ($Phase28J) {
        Write-Host "--- external audit of guest-generated j28main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "j28main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "j28main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 28J ELF inspection failed" }
    }
    if ($Phase28K) {
        Write-Host "--- external audit of guest-generated k28main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "k28main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "k28main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 28K ELF inspection failed" }
    }
    if ($Phase28L) {
        Write-Host "--- external audit of guest-generated l28main.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "l28main.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "l28main.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 28L ELF inspection failed" }
    }
    if ($Phase27N) {
        Write-Host "--- external audit of guest-generated n27primary.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "n27primary.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "n27primary.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27N ELF inspection failed" }
    }
    if ($Phase27O) {
        Write-Host "--- external audit of guest-generated o27primary.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "o27primary.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10004000 (Join-Path $evidenceDirectory "o27primary.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27O ELF inspection failed" }
    }
    if ($Phase29LOwnershipOnly) {
        Write-Host "Phase 29L project-load ownership validation completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase29LFullAcceptance) {
        Write-Host "Phase 29L ownership and full Phase 28Q lifecycle validation completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase29EManifestOnly) {
        Write-Host "Phase 29E manifest identity validation completed across $BootCount fresh boot(s) through debugger-start issuance." -ForegroundColor Green
    } elseif ($Phase29ISentinelOnly) {
        Write-Host "Phase 29I guest diagnostic sentinel detection completed across $BootCount fresh boot(s) through Phase 29C load_started." -ForegroundColor Green
    } elseif ($Phase29GBeginDebugReturnOnly) {
        Write-Host "Phase 29G beginDebugSession return and first-stop mapping proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase29FDebugStartOnly) {
        Write-Host "Phase 29F debug-start admission/handoff proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28QOnly) {
        Write-Host "Phase 28Q native debugger pause proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28OOnly) {
        Write-Host "Phase 28O debugger workspace persistence proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28POnly) {
        Write-Host "Phase 28P debugger data-tip proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28NOnly) {
        Write-Host "Phase 28N source editor debugger integration proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28MOnly) {
        Write-Host "Phase 28M integrated Developer Studio UI proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28LOnly) {
        Write-Host "Phase 28L focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28KOnly) {
        Write-Host "Phase 28K focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28JOnly) {
        Write-Host "Phase 28J focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28IOnly) {
        Write-Host "Phase 28I focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28HOnly) {
        Write-Host "Phase 28H focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28GOnly) {
        Write-Host "Phase 28G focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28FOnly) {
        Write-Host "Phase 28F focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28EOnly) {
        Write-Host "Phase 28E focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28DOnly) {
        Write-Host "Phase 28D focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28COnly) {
        Write-Host "Phase 28C focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28BOnly) {
        Write-Host "Phase 28B focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase28AOnly) {
        Write-Host "Phase 28A focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27ZOnly) {
        Write-Host "Phase 27Z focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27YOnly) {
        Write-Host "Phase 27Y focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27XOnly) {
        Write-Host "Phase 27X focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27WOnly) {
        Write-Host "Phase 27W focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27VOnly) {
        Write-Host "Phase 27V focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27UOnly) {
        Write-Host "Phase 27U focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27Z) {
        Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M/27N/27O/27P/27Q/27R/27S/27T/27U/27V/27W/27X/27Y/27Z QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27Y) {
        Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M/27N/27O/27P/27Q/27R/27S/27T/27U/27V/27W/27X/27Y QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27X) {
        Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M/27N/27O/27P/27Q/27R/27S/27T/27U/27V/27W/27X QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27W) {
        Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M/27N/27O/27P/27Q/27R/27S/27T/27U/27V/27W QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27V) {
        Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M/27N/27O/27P/27Q/27R/27S/27T/27U/27V QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27U) {
        Write-Host "Phase 27U arrays-of-structs QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27T -and -not $Phase27TOnly) {
        Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M/27N/27O/27P/27Q/27R/27S/27T QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27TOnly) {
        Write-Host "Phase 27T focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27S -and -not $Phase27SOnly) {
        Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M/27N/27O/27P/27Q/27R/27S QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27ROnly) {
        Write-Host "Phase 27R focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27SOnly) {
        Write-Host "Phase 27S focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27QOnly) {
        Write-Host "Phase 27Q focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27OOnly) {
        Write-Host "Phase 27O focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27POnly) {
        Write-Host "Phase 27P focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27NOnly) {
        Write-Host "Phase 27B/27C/27D/27N focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27MOnly) {
        Write-Host "--- external audit of guest-generated m27primary.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "m27primary.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10001600 (Join-Path $evidenceDirectory "m27primary.elf")
        if ($LASTEXITCODE -ne 0) { throw "external focused Phase 27M ELF inspection failed" }
        Write-Host "Phase 27B/27C/27D/27M focused QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27G) {
        Write-Host "--- external audit of guest-generated g27local.elf ---" -ForegroundColor Cyan
        & $readelf -h -l (Join-Path $evidenceDirectory "g27local.elf")
        & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
            --start-address=0x10001000 --stop-address=0x10001180 (Join-Path $evidenceDirectory "g27local.elf")
        if ($LASTEXITCODE -ne 0) { throw "external Phase 27G ELF inspection failed" }
        if ($Phase27H) {
            Write-Host "--- external audit of guest-generated h27ifelse.elf ---" -ForegroundColor Cyan
            & $readelf -h -l (Join-Path $evidenceDirectory "h27ifelse.elf")
            & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
                --start-address=0x10001000 --stop-address=0x10001400 (Join-Path $evidenceDirectory "h27ifelse.elf")
            if ($LASTEXITCODE -ne 0) { throw "external Phase 27H ELF inspection failed" }
            if ($Phase27I) {
                Write-Host "--- external audit of guest-generated i27and.elf ---" -ForegroundColor Cyan
                & $readelf -h -l (Join-Path $evidenceDirectory "i27and.elf")
                & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
                    --start-address=0x10001000 --stop-address=0x10001200 (Join-Path $evidenceDirectory "i27and.elf")
                if ($LASTEXITCODE -ne 0) { throw "external Phase 27I AND inspection failed" }
                Write-Host "--- external audit of guest-generated i27or.elf ---" -ForegroundColor Cyan
                & $readelf -h -l (Join-Path $evidenceDirectory "i27or.elf")
                & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
                    --start-address=0x10001000 --stop-address=0x10001200 (Join-Path $evidenceDirectory "i27or.elf")
                if ($LASTEXITCODE -ne 0) { throw "external Phase 27I OR inspection failed" }
                if ($Phase27J) {
                    Write-Host "--- external audit of guest-generated j27sum.elf ---" -ForegroundColor Cyan
                    & $readelf -h -l (Join-Path $evidenceDirectory "j27sum.elf")
                    & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
                        --start-address=0x10001000 --stop-address=0x10001400 (Join-Path $evidenceDirectory "j27sum.elf")
                    if ($LASTEXITCODE -ne 0) { throw "external Phase 27J loop inspection failed" }
                    if ($Phase27K) {
                        foreach ($artifact in @("k27break.elf", "k27continue.elf", "k27combined.elf")) {
                            Write-Host "--- external audit of guest-generated $artifact ---" -ForegroundColor Cyan
                            & $readelf -h -l (Join-Path $evidenceDirectory $artifact)
                            & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
                                --start-address=0x10001000 --stop-address=0x10001600 (Join-Path $evidenceDirectory $artifact)
                            if ($LASTEXITCODE -ne 0) { throw "external Phase 27K ELF inspection failed: $artifact" }
                        }
                        if ($Phase27L) {
                            Write-Host "--- external audit of guest-generated l27primary.elf ---" -ForegroundColor Cyan
                            & $readelf -h -l (Join-Path $evidenceDirectory "l27primary.elf")
                            & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
                                --start-address=0x10001000 --stop-address=0x10001600 (Join-Path $evidenceDirectory "l27primary.elf")
                            if ($LASTEXITCODE -ne 0) { throw "external Phase 27L ELF inspection failed" }
                            if ($Phase27M) {
                                Write-Host "--- external audit of guest-generated m27primary.elf ---" -ForegroundColor Cyan
                                & $readelf -h -l (Join-Path $evidenceDirectory "m27primary.elf")
                                & $objdump -D -Mintel -b binary -m i386:x86-64 --adjust-vma=0x10000000 `
                                    --start-address=0x10001000 --stop-address=0x10001600 (Join-Path $evidenceDirectory "m27primary.elf")
                                if ($LASTEXITCODE -ne 0) { throw "external Phase 27M ELF inspection failed" }
                                if ($Phase27R) {
                                    Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M/27N/27O/27P/27Q/27R QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
                                } elseif ($Phase27Q) {
                                    Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M/27N/27O/27P/27Q QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
                                } elseif ($Phase27O) {
                                    Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M/27N/27O QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
                                } elseif ($Phase27N) {
                                    Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M/27N QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
                                } else {
                                    Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L/27M QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
                                }
                            } else {
                                Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K/27L QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
                            }
                        } else {
                            Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J/27K QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
                        }
                    } else {
                        Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I/27J QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
                    }
                } else {
                    Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H/27I QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
                }
            } else {
                Write-Host "Phase 27B/27C/27D/27E/27F/27G/27H QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
            }
        } else {
            Write-Host "Phase 27B/27C/27D/27E/27F/27G QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
        }
    } elseif ($Phase27F) {
        Write-Host "Phase 27B/27C/27D/27E/27F QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } elseif ($Phase27E) {
        Write-Host "Phase 27B/27C/27D/27E QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    } else {
        Write-Host "Phase 27B/27C/27D QEMU proof completed across $BootCount fresh boot(s)." -ForegroundColor Green
    }
}
finally {
    if ($null -eq $oldExtraCFlags) { Remove-Item Env:EXTRA_CFLAGS -ErrorAction SilentlyContinue }
    else { $env:EXTRA_CFLAGS = $oldExtraCFlags }

    if ($script:qacRecoveryRequired) {
        Write-Host "QAC recovery is required; leaving the staged ESP untouched and preserving evidence at: $tempDirectory" -ForegroundColor Red
    } else {
    # QEMU may release the FAT image handles just after it exits. Retry the
    # exact generated paths so a proof run never leaves build artifacts in ESP.
    Start-Sleep -Milliseconds 250
    foreach ($relativePath in @(
        "r42.c", "r41.c", "bad.c", "d27a.c", "d27b.c", "d27c.c", "r42.elf", "r42b.elf", "r41.elf", "bad.elf", "d27a.elf", "d27b.elf", "d27c.elf",
        "p27magic.elf", "p27arch.elf", "p27entry.elf", "p27out.elf", "p27trunc.elf",
        "p27bnd.elf", "p27addr.elf",
        "g27expr.c", "g27local.c", "g27assn.c", "g27preca.c", "g27precb.c", "g27unary.c", "g27logs.c", "g27unknown.c", "g27duplicate.c",
        "h27eq.c", "h27eqfalse.c", "h27cmp.c", "h27if.c", "h27suppress.c", "h27ifelse.c", "h27else.c", "h27nested.c", "h27truthy.c", "h27falsy.c", "h27assign.c", "h27missing.c", "h27invalid.c",
        "i27and11.c", "i27and10.c", "i27and01.c", "i27and00.c", "i27or11.c", "i27or10.c", "i27or01.c", "i27or00.c", "i27canonicaland.c", "i27canonicalor.c", "i27preca.c", "i27precb.c", "i27precc.c", "i27andif.c", "i27orif.c", "i27mixed.c", "i27nested.c", "i27assign.c", "i27shortand.c", "i27shortor.c", "i27invalid.c", "i27singleand.c", "i27singleor.c",
        "j27basic.c", "j27sum.c", "j27zero.c", "j27reeval.c", "j27logical.c", "j27logical_or.c", "j27ifwhile.c", "j27whileif.c", "j27nested.c", "j27bodydecl.c", "j27calls.c", "j27runtime1.c", "j27runtime2.c", "j27return.c", "j27invalid_empty.c", "j27invalid_relational.c", "j27missing.c",
        "k27basic.c", "k27continue.c", "k27break_if.c", "k27continue_if.c", "k27combined.c", "k27skip_tail.c", "k27break_tail.c", "k27nested_break.c", "k27nested_continue.c", "k27host_continue.c", "k27host_break.c", "k27break_outside.c", "k27continue_outside.c", "k27invalid_break.c", "k27invalid_continue.c", "k27missing_break_return.c", "k27missing_continue_return.c", "k27capacity.c",
        "l27zero.c", "l27one.c", "l27multi.c", "l27four.c", "l27nested.c", "l27expr.c", "l27condition.c", "l27loop.c", "l27if.c", "l27control.c", "l27forward.c", "l27backward.c", "l27isolation.c", "l27param.c", "l27entry.c", "l27missing.c", "l27duplicate_param.c", "l27duplicate_function.c", "l27param_limit.c", "l27arg_count.c", "l27unknown.c", "l27recursion.c",
        "m27recursive.c", "m27local.c", "m27param.c", "m27control.c", "m27loop.c", "m27nested.c", "m27expression.c", "m27mutual.c", "m27boundary.c", "m27overboundary.c", "m27deep.c",
        "r27local.c", "r27global.c", "r27array.c", "r27dynamic.c", "r27oob.c", "r27copy.c", "r27assign.c", "r27param.c", "r27recursive.c", "r27invalid_address.c", "r27invalid_deref.c", "r27invalid_decay.c", "r27invalid_arithmetic.c", "r27invalid_type.c", "r27invalid_uninitialized.c", "r27invalid_global.c", "r27sig_main.c", "r27sig_math.c",
        "s27walk.c", "s27store.c", "s27retreat.c", "s27middle.c", "s27equality.c", "s27copy.c", "s27param_isolation.c", "s27condition.c", "s27onepast.c", "s27onepast_deref.c", "s27beyond.c", "s27before.c", "s27scalar.c", "s27adjacent.c", "s27scalar_adjacent.c", "s27overflow.c", "s27type.c", "s27raw.c", "s27rvalue.c", "s27recursion.c", "s27deep.c", "s27global.c", "s27sig_main.c", "s27sig_math.c",
        "l27primary.elf", "l27deta.elf", "l27detb.elf", "m27primary.elf", "m27deta.elf", "m27detb.elf",
        "g27expr.elf", "g27local.elf", "g27assn.elf", "g27preca.elf", "g27precb.elf", "g27unary.elf", "g27logs.elf", "g27unknown.elf", "g27duplicate.elf", "g27deta.elf", "g27detb.elf", "g27reco.elf",
        "h27eq.elf", "h27eqfalse.elf", "h27cmp.elf", "h27if.elf", "h27suppress.elf", "h27ifelse.elf", "h27else.elf", "h27nested.elf", "h27truthy.elf", "h27falsy.elf", "h27assign.elf", "h27missing.elf", "h27invalid.elf", "h27deta.elf", "h27detb.elf", "h27reco.elf",
        "i27and11.elf", "i27and10.elf", "i27and01.elf", "i27and00.elf", "i27or11.elf", "i27or10.elf", "i27or01.elf", "i27or00.elf", "i27canonicaland.elf", "i27canonicalor.elf", "i27preca.elf", "i27precb.elf", "i27precc.elf", "i27andif.elf", "i27orif.elf", "i27mixed.elf", "i27nested.elf", "i27assign.elf", "i27shortand.elf", "i27shortor.elf", "i27invalid.elf", "i27singleand.elf", "i27singleor.elf", "i27and.elf", "i27or.elf", "deta.elf", "detb.elf",
        "kernel.elf", "EFI/BOOT/BOOTX64.EFI", "NvVars")) {
        $target = Join-Path $espDirectory $relativePath
        for ($attempt = 0; $attempt -lt 5 -and (Test-Path -LiteralPath $target); ++$attempt) {
            Remove-Item -LiteralPath $target -Force -ErrorAction SilentlyContinue
            if (Test-Path -LiteralPath $target) { Start-Sleep -Milliseconds 100 }
        }
        if ($backups.ContainsKey($relativePath)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $backups[$relativePath] $target -Force
        }
    }
    if ($Phase27E -or $Phase27F) {
        foreach ($relativeDirectory in @("P27E", "Apps/DS27E")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27F) {
        foreach ($relativeDirectory in @("P27F", "Apps/DS27F")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27G) {
        foreach ($relativeDirectory in @("P27G", "Apps/DS27G")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27H) {
        foreach ($relativeDirectory in @("P27H", "Apps/DS27H")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27I) {
        foreach ($relativeDirectory in @("P27I", "Apps/DS27I")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27J) {
        foreach ($relativeDirectory in @("P27J", "Apps/DS27J")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27K) {
        foreach ($relativeDirectory in @("P27K", "Apps/DS27K")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27L) {
        foreach ($relativeDirectory in @("P27L", "Apps/DS27L")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27M) {
        foreach ($relativeDirectory in @("P27M", "Apps/DS27M")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27N) {
        foreach ($relativeDirectory in @("P27N", "Apps/DS27N")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27O) {
        foreach ($relativeDirectory in @("P27O", "Apps/DS27O")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27P) {
        foreach ($relativeDirectory in @("P27P", "Apps/DS27P")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27Q) {
        foreach ($relativeDirectory in @("P27Q", "Apps/DS27Q")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27R) {
        foreach ($relativeDirectory in @("P27R", "Apps/DS27R")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27S) {
        foreach ($relativeDirectory in @("P27S", "Apps/DS27S")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27T) {
        foreach ($relativeDirectory in @("P27T", "Apps/DS27T")) {
            $target = Join-Path $espDirectory $relativeDirectory
            if (Test-Path -LiteralPath $target -PathType Container) {
                Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
            }
            if ($directoryBackups.ContainsKey($relativeDirectory)) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
            }
        }
    }
    if ($Phase27U) {
        $relativeDirectory = "P27U"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28M -or $Phase28QOnly) {
        $relativeDirectory = "Apps/DeveloperStudio"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase27W) {
        $relativeDirectory = "P27W"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase27X) {
        $relativeDirectory = "P27X"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase27Y) {
        $relativeDirectory = "P27Y"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase27Z) {
        $relativeDirectory = "P27Z"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28A) {
        $relativeDirectory = "P28A"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28B) {
        $relativeDirectory = "P28B"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28C) {
        $relativeDirectory = "P28C"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28D) {
        $relativeDirectory = "P28D"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28E) {
        $relativeDirectory = "P28E"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28F) {
        $relativeDirectory = "P28F"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28G) {
        $relativeDirectory = "P28G"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28H) {
        $relativeDirectory = "P28H"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28J) {
        $relativeDirectory = "P28J"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28K) {
        $relativeDirectory = "P28K"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    if ($Phase28L) {
        $relativeDirectory = "P28L"
        $target = Join-Path $espDirectory $relativeDirectory
        if (Test-Path -LiteralPath $target -PathType Container) {
            Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        }
        if ($directoryBackups.ContainsKey($relativeDirectory)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item $directoryBackups[$relativeDirectory] $target -Recurse -Force
        }
    }
    }
    if (-not [string]::IsNullOrWhiteSpace($EvidenceOutputDirectory) -and (Test-Path -LiteralPath $tempDirectory)) {
        $evidenceDestination = if ([IO.Path]::IsPathRooted($EvidenceOutputDirectory)) {
            [IO.Path]::GetFullPath($EvidenceOutputDirectory)
        } else {
            [IO.Path]::GetFullPath((Join-Path $root $EvidenceOutputDirectory))
        }
        New-Item -ItemType Directory -Force -Path $evidenceDestination | Out-Null
        Get-ChildItem -LiteralPath $tempDirectory -File -Filter 'boot*.log' -ErrorAction SilentlyContinue |
            Copy-Item -Destination $evidenceDestination -Force
        $ownerTransitionPath = Join-Path $tempDirectory 'qac-owner-transitions.log'
        if (Test-Path -LiteralPath $ownerTransitionPath -PathType Leaf) {
            Copy-Item -LiteralPath $ownerTransitionPath -Destination $evidenceDestination -Force
        }
        $artifactSource = Join-Path $tempDirectory 'artifacts'
        if (Test-Path -LiteralPath $artifactSource -PathType Container) {
            Copy-Item -LiteralPath $artifactSource -Destination (Join-Path $evidenceDestination 'artifacts') -Recurse -Force
        }
        Write-Host "Boot evidence preserved at: $evidenceDestination" -ForegroundColor DarkCyan
    }
    if ($Phase28LOnly -or $Phase28MOnly -or $Phase28NOnly -or $Phase28OOnly -or $Phase28POnly -or $Phase28QOnly -or $Phase29COnly -or $Phase29LOwnershipOnly -or $Phase29LFullAcceptance -or $Phase29ISentinelOnly -or $Phase29EManifestOnly) {
        $proofLabel = if ($Phase29LOwnershipOnly -or $Phase29LFullAcceptance) { "Phase 29L ownership" } elseif ($Phase29EManifestOnly) { "Phase 29E manifest identity" } elseif ($Phase29ISentinelOnly) { "Phase 29I sentinel" } elseif ($Phase29COnly) { "Phase 29C" } elseif ($Phase28QOnly) { "Phase 28Q" } elseif ($Phase28POnly) { "Phase 28P" } elseif ($Phase28OOnly) { "Phase 28O" } elseif ($Phase28NOnly) { "Phase 28N" } elseif ($Phase28MOnly) { "Phase 28M" } else { "Phase 28L" }
        Write-Host "$proofLabel evidence preserved at: $tempDirectory"
    } elseif (Test-Path $tempDirectory) {
        Remove-Item -LiteralPath $tempDirectory -Recurse -Force -ErrorAction SilentlyContinue
    }
    if ($qacRetainedOwnerEnabled -and $script:qacPhase28QSessionOwnedHere -and
        -not [string]::IsNullOrWhiteSpace($script:qacPhase28QRetainedSessionId) -and -not $script:qacRecoveryRequired) {
        try {
            $released = Release-QacOwnedReservation -ReservationId $script:qacPhase28QRetainedSessionId -Retained $true -AllowGranted
            Write-P29JHostTrace (Join-Path $tempDirectory 'qac-owner-transitions.log') 'QAC OWNER TERMINAL' ("reservation={0} state={1} owner_pid={2}" -f
                $script:qacPhase28QRetainedSessionId, $released.state, $PID)
            Write-Host ("QAC retained owner terminal state: reservation={0} state={1}" -f $script:qacPhase28QRetainedSessionId, $released.state) -ForegroundColor DarkCyan
        } catch {
            $script:qacRecoveryRequired = $true
            Write-Host ("QAC retained owner release unresolved: reservation={0} error={1}" -f $script:qacPhase28QRetainedSessionId, $_.Exception.Message) -ForegroundColor Red
            throw
        }
    }
}
