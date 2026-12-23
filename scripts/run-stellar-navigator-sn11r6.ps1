[CmdletBinding()]
param(
    [string]$Candidate = '',
    [string]$Repository = 'D:\dev\guideXOSServer_STELLAR_NAVIGATOR',
    [switch]$VerifyCandidateOnly,
    [switch]$SelfTest
)
$ErrorActionPreference = 'Stop'
if (-not $Candidate) {
    $Candidate = if (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'integrity-report.json')) {
        $PSScriptRoot
    } else { 'E:\bkup\artifacts\SN11R6_20261222\candidate-r3' }
}
$Candidate = (Resolve-Path -LiteralPath $Candidate).Path
$Repository = (Resolve-Path -LiteralPath $Repository).Path
$listed = @{}
foreach ($line in Get-Content -LiteralPath (Join-Path $Candidate 'SHA256SUMS.txt')) {
    if ($line -notmatch '^([0-9a-f]{64})  (.+)$') { throw 'Invalid checksum entry.' }
    $digest = $Matches[1]; $relative = $Matches[2]
    $path = [IO.Path]::GetFullPath((Join-Path $Candidate $relative))
    if (-not $path.StartsWith($Candidate + '\', [StringComparison]::OrdinalIgnoreCase) -or
        $listed.ContainsKey($relative)) { throw "Invalid candidate path $relative" }
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -cne $digest) {
        throw "Candidate checksum mismatch: $relative"
    }
    $listed[$relative] = $true
}
$files = @(Get-ChildItem -LiteralPath $Candidate -Recurse -File)
if ($files.Count -ne ($listed.Count + 1)) { throw 'Candidate checksum coverage is incomplete.' }
$integrity = Get-Content -LiteralPath (Join-Path $Candidate 'integrity-report.json') -Raw | ConvertFrom-Json
$diskReport = Join-Path $Candidate 'media-build\stellar-navigator-sn10r8-verification.json'
$disk = Get-Content -LiteralPath $diskReport -Raw | ConvertFrom-Json
if ($integrity.milestone -ne 'SN11R6') { throw 'Expected SN11R6 candidate.' }
if (-not $integrity.passed -or -not $disk.passed) { throw 'Candidate integrity report failed.' }
$arguments = @{
    TrailsR4 = $false
    ProjectionR6 = ($integrity.milestone -eq 'SN11R6')
    ViewerR3 = $true
    TimeoutSeconds = 1200
    LaneAcquireTimeoutSeconds = 1800
    DisplayBackend = 'gtk'
    ArtifactRoot = (Join-Path (Split-Path -Parent $Candidate) 'qac-acceptance')
    CandidateEspPath = (Join-Path $Candidate 'esp')
    CandidateVerificationPath = (Join-Path $Candidate 'candidate-verification.json')
    CandidateDiskPath = (Join-Path $Candidate 'media-build\stellar-navigator-sn10r8-mbr.raw')
    CandidateDiskVerificationPath = $diskReport
    KernelArtifactPath = (Join-Path $Candidate 'esp\kernel.elf')
    ExpectedKernelSha256 = '759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf'
    ExpectedNativeElfSha256 = [string]$integrity.nativeElfSha256
    ExpectedManifestSha256 = [string]$integrity.manifestSha256
    ExpectedDiskSha256 = [string]$integrity.diskSha256
    VerifyCandidateOnly = $VerifyCandidateOnly
    SelfTest = $SelfTest
}
& (Join-Path $Repository 'scripts\run-stellar-navigator-qac-acceptance.ps1') @arguments
exit $LASTEXITCODE
