[CmdletBinding()]
param([switch]$VerifyCandidateOnly)
$ErrorActionPreference = 'Stop'
$Candidate = 'E:\bkup\artifacts\SN11R3_20261218\candidate-r1'
$Runner = Join-Path $PSScriptRoot 'run-stellar-navigator-qac-acceptance.ps1'
$Arguments = @{
    ViewerR3 = $true
    TimeoutSeconds = 600
    LaneAcquireTimeoutSeconds = 20
    DisplayBackend = 'gtk'
    ArtifactRoot = 'E:\bkup\artifacts\SN11R3_20261218\qac-acceptance'
    CandidateEspPath = "$Candidate\esp"
    CandidateVerificationPath = "$Candidate\candidate-verification.json"
    CandidateDiskPath = "$Candidate\media-build\stellar-navigator-sn10r8-mbr.raw"
    CandidateDiskVerificationPath = "$Candidate\media-build\stellar-navigator-sn10r8-verification.json"
    KernelArtifactPath = "$Candidate\esp\kernel.elf"
    ExpectedKernelSha256 = '759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf'
    ExpectedNativeElfSha256 = '622e0f43824562d5db609322867888d2fd2a1ff742a955365c44dce382f120f3'
    ExpectedManifestSha256 = '5c0f836f2b82fcde4561b63da6cbbc09b43de7be28364dab5f3910c431610cee'
    ExpectedDiskSha256 = 'a0a943b7a5efdae9dff819f4ff24c84f0f04b3d5492cb55fbcc5e3fecac2c517'
    VerifyCandidateOnly = $VerifyCandidateOnly
}
& $Runner @Arguments
exit $LASTEXITCODE

