param(
    [string]$InputDir = "assets/Backgrounds",
    [string]$OutputDir = "out/wallpaper-pack",
    [string]$OutputImage = "ESP/ramdisk.img",
    [int]$ImageSizeMB = 64,
    [switch]$SmokeCaFixture,
    [string]$RoughtimePolicySource,
    [string]$ImageViewerRuntimeSmokePath,
    [string]$NativePackageDir,
    [string[]]$NativePackageDirs
)

$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RootDir = Split-Path -Parent $ScriptDir
. (Join-Path $ScriptDir "navigator_https_trust_profile.ps1")
$httpsPolicyToken = if ([string]::IsNullOrWhiteSpace($env:GXOS_NAVIGATOR_HTTPS_POLICY)) { $null } else { $env:GXOS_NAVIGATOR_HTTPS_POLICY.Trim() }
Assert-NavigatorHttpsPolicyOverrideAllowed -Value $httpsPolicyToken
$InputDir = if ([System.IO.Path]::IsPathRooted($InputDir)) { $InputDir } else { Join-Path $RootDir $InputDir }
$OutputDir = if ([System.IO.Path]::IsPathRooted($OutputDir)) { $OutputDir } else { Join-Path $RootDir $OutputDir }
$OutputImage = if ([System.IO.Path]::IsPathRooted($OutputImage)) { $OutputImage } else { Join-Path $RootDir $OutputImage }
$nativePackageInputs = @()
if (-not [string]::IsNullOrWhiteSpace($NativePackageDir)) { $nativePackageInputs += $NativePackageDir }
if ($NativePackageDirs) { $nativePackageInputs += $NativePackageDirs }
$NativePackageDirs = @($nativePackageInputs | Where-Object { -not [string]::IsNullOrWhiteSpace($_) } | ForEach-Object {
    if ([System.IO.Path]::IsPathRooted($_)) { $_ } else { Join-Path $RootDir $_ }
})
$TrackedOutputRootCaBundlePath = Join-Path $OutputDir "certs\ca-bundle.pem"
$TrackedOutputRootCaManifestCompatPath = Join-Path $OutputDir "certs\CABUNDLE.MAN"
$NavigatorCaBundleManifestScript = Join-Path $ScriptDir "validate-navigator-ca-bundle.ps1"
$NavigatorProductionCaBundleSourcePath = Join-Path $RootDir "assets\certs\mozilla-cacert-2026-08-13.pem"
$NavigatorProductionCaBundleGeneratedUtc = "2026-08-13T03:12:01.0000000Z"
$NavigatorProductionCaBundleRotationId = "mozilla-2026-08-13"
$NavigatorNavhttps24CandidateManifestPath = Join-Path $RootDir "assets\certs\candidates\digicert-tls-ecc-p384-root-g5-navhttps24-qualification.json"
$NavigatorNavhttps24CandidateManifestSha256 = "9b13087e2e8d49f18f6e6f97ed7727feb5d863d37ffc52e269d5f2e60f685c27"
$NavigatorNavhttps24CandidateBundleSha256 = "05161ad2ac04a0df956ef803e127aa877cc5131e0a727ed8e5de43f02e8868c4"
# Fixture manifests are payload inputs, so keep their provenance timestamp
# stable across repeated smoke staging. Production uses its own pinned value.
$NavigatorFixtureCaBundleGeneratedUtc = "2026-08-13T03:12:02.0000000Z"
. (Join-Path $ScriptDir "navigator-public-https-reviewed-targets.ps1")
$ImageViewerRuntimeSmokePath = if ([string]::IsNullOrWhiteSpace($ImageViewerRuntimeSmokePath)) {
    $env:GXOS_IMAGEVIEWER_RUNTIME_SMOKE_PNG_PATH
} else {
    $ImageViewerRuntimeSmokePath
}
$ImageViewerRuntimeSmokePath = if ([string]::IsNullOrWhiteSpace($ImageViewerRuntimeSmokePath)) { "" } else { $ImageViewerRuntimeSmokePath.Trim() }
$TrackedOutputRootCaBundleBytes = if (Test-Path -LiteralPath $TrackedOutputRootCaBundlePath -PathType Leaf) {
    [System.IO.File]::ReadAllBytes($TrackedOutputRootCaBundlePath)
} else {
    $null
}
$TrackedOutputRootCaManifestCompatBytes = if (Test-Path -LiteralPath $TrackedOutputRootCaManifestCompatPath -PathType Leaf) {
    [System.IO.File]::ReadAllBytes($TrackedOutputRootCaManifestCompatPath)
} else {
    $null
}

$NavigatorCaBundleSizeCapBytes = 512KB
$NavigatorRealPublicProbeDefaultTarget = Get-NavigatorPublicHttpsDefaultTarget
$NavigatorRealPublicProbeTrustMarker = "# guideXOS Navigator real public HTTPS probe trust bundle"
$NavigatorRealPublicProbeTrustDetail = "# deterministic validated fixture roots are retained for smoke coverage; explicit public internet roots are appended below."
$NavigatorRealPublicProbeLocalBundlePath = Join-Path $ScriptDir "fixtures\public-roots\ca-bundle.pem.local"

function Resolve-StagedSourcePath([string]$PathValue) {
    if ([string]::IsNullOrWhiteSpace($PathValue)) { return $null }
    $candidate = $PathValue.Trim()
    if (-not [System.IO.Path]::IsPathRooted($candidate)) {
        $candidate = Join-Path $RootDir $candidate
    }
    return $candidate
}

function Get-StagedRelativePath([string]$BasePath, [string]$FullPath) {
    $baseFull = [System.IO.Path]::GetFullPath($BasePath)
    $fileFull = [System.IO.Path]::GetFullPath($FullPath)
    if (-not $baseFull.EndsWith([System.IO.Path]::DirectorySeparatorChar)) {
        $baseFull += [System.IO.Path]::DirectorySeparatorChar
    }
    if (-not $fileFull.StartsWith($baseFull, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Staged file is outside the wallpaper pack output directory: $fileFull"
    }
    return $fileFull.Substring($baseFull.Length).Replace('\', '/')
}

function Get-NavigatorRealPublicProbeTarget {
    $urlValue = $env:GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_URL
    if (-not [string]::IsNullOrWhiteSpace($urlValue)) {
        return $urlValue.Trim()
    }

    $targetValue = $env:GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_TARGET
    if (-not [string]::IsNullOrWhiteSpace($targetValue)) {
        return $targetValue.Trim()
    }

    return $NavigatorRealPublicProbeDefaultTarget
}

function Get-NavigatorRealPublicProbeCaBundleSource {
    $source = Resolve-StagedSourcePath $env:GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_CA_BUNDLE_SOURCE
    if ($source) {
        return $source
    }
    if (Test-Path -LiteralPath $NavigatorRealPublicProbeLocalBundlePath -PathType Leaf) {
        return [System.IO.Path]::GetFullPath($NavigatorRealPublicProbeLocalBundlePath)
    }
    return $null
}

function Get-NavigatorPemBundleInfo {
    param(
        [Parameter(Mandatory = $true)][string]$LiteralPath,
        [Parameter(Mandatory = $true)][string]$Label
    )

    if (-not (Test-Path -LiteralPath $LiteralPath -PathType Leaf)) {
        throw "$Label source not found: $LiteralPath"
    }

    $item = Get-Item -LiteralPath $LiteralPath
    if ($item.Length -le 0) {
        throw "$Label is empty: $LiteralPath"
    }
    if ($item.Length -gt $NavigatorCaBundleSizeCapBytes) {
        throw "$Label exceeds the 512 KiB safety cap: $LiteralPath"
    }

    $text = [System.IO.File]::ReadAllText($item.FullName, [System.Text.Encoding]::ASCII)
    $matches = [regex]::Matches(
        $text,
        '-----BEGIN CERTIFICATE-----(?<body>[\s\S]*?)-----END CERTIFICATE-----',
        [System.Text.RegularExpressions.RegexOptions]::Singleline)
    if ($matches.Count -le 0) {
        throw "$Label does not contain any PEM certificates: $LiteralPath"
    }

    $parsedCount = 0
    foreach ($match in $matches) {
        $base64 = ($match.Groups["body"].Value -replace '\s', '')
        if ([string]::IsNullOrWhiteSpace($base64)) {
            throw "$Label contains an empty PEM certificate block: $LiteralPath"
        }
        try {
            $bytes = [Convert]::FromBase64String($base64)
            $cert = [System.Security.Cryptography.X509Certificates.X509Certificate2]::new($bytes)
            $parsedCount++
            $cert.Dispose()
        } catch {
            throw "$Label contains a malformed PEM certificate that the smoke harness refused to stage: $LiteralPath"
        }
    }
    if ($parsedCount -le 0) {
        throw "$Label parsed zero certificates: $LiteralPath"
    }

    return [pscustomobject]@{
        Path = $item.FullName
        Bytes = [int64]$item.Length
        ParsedCertCount = [int]$parsedCount
        Text = $text
    }
}

function Test-NavigatorPathWithin {
    param(
        [Parameter(Mandatory = $true)][string]$BasePath,
        [Parameter(Mandatory = $true)][string]$CandidatePath
    )

    $baseFull = [System.IO.Path]::GetFullPath($BasePath)
    $candidateFull = [System.IO.Path]::GetFullPath($CandidatePath)
    if (-not $baseFull.EndsWith([System.IO.Path]::DirectorySeparatorChar)) {
        $baseFull += [System.IO.Path]::DirectorySeparatorChar
    }
    return $candidateFull.StartsWith($baseFull, [System.StringComparison]::OrdinalIgnoreCase)
}

function Get-NavigatorRepoRelativePath {
    param([Parameter(Mandatory = $true)][string]$LiteralPath)

    $rootFull = [System.IO.Path]::GetFullPath($RootDir)
    $pathFull = [System.IO.Path]::GetFullPath($LiteralPath)
    if (-not $rootFull.EndsWith([System.IO.Path]::DirectorySeparatorChar)) {
        $rootFull += [System.IO.Path]::DirectorySeparatorChar
    }
    if ($pathFull.StartsWith($rootFull, [System.StringComparison]::OrdinalIgnoreCase)) {
        return $pathFull.Substring($rootFull.Length).Replace('\', '/')
    }
    return $pathFull
}

function Get-NavigatorManifestModeToken {
    param([AllowNull()][string]$Value)

    if ([string]::IsNullOrWhiteSpace($Value)) {
        return "normal"
    }

    $token = $Value.Trim().ToLowerInvariant()
    switch ($token) {
        "normal" { return "normal" }
        "missing" { return "missing" }
        "hash-mismatch" { return "hash-mismatch" }
        "test-only" { return "test-only" }
        default { throw "Unsupported Navigator CA manifest mode: $Value" }
    }
}

function Get-NavigatorTrustProfileModeToken {
    param([AllowNull()][string]$Value)
    if ([string]::IsNullOrWhiteSpace($Value)) { return "normal" }
    $token = $Value.Trim().ToLowerInvariant()
    switch ($token) {
        "normal" { return "normal" }
        "missing" { return "missing" }
        "hash-mismatch" { return "hash-mismatch" }
        "unsupported-version" { return "unsupported-version" }
        "missing-approval" { return "missing-approval" }
        default { throw "Unsupported Navigator trust profile mode: $Value" }
    }
}

function Get-NavigatorCaBundleManifestProfile {
    param(
        [Parameter(Mandatory = $true)]
        [ValidateSet("smoke", "user", "production", "candidate")]
        [string]$Role,
        [AllowNull()][string]$SourcePath,
        [bool]$ExplicitPublicProbeMaterial,
        [AllowNull()][string]$RotationId,
        [bool]$CandidateProductionReady
    )

    if ($Role -eq "smoke") {
        return [pscustomobject]@{
            BundleType = "smoke-fixture"
            SourceDescription = "repo-fixture:" + (Get-NavigatorRepoRelativePath -LiteralPath $SourcePath)
            RotationId = $null
            ProductionReady = "auto"
        }
    }
    if ($ExplicitPublicProbeMaterial) {
        return [pscustomobject]@{
            BundleType = "production-public-probe-merged"
            SourceDescription = $(if ($Role -eq "candidate") {
                    if ($SourcePath) { "merged:explicit-public-root-input+GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_CA_BUNDLE_SOURCE" } else { "merged:explicit-public-root-input" }
                } elseif ($SourcePath) {
                    "merged:explicit-public-root-input+" + (Get-NavigatorRepoRelativePath -LiteralPath $SourcePath)
                } else {
                    "merged:explicit-public-root-input"
                })
            RotationId = $RotationId
            ProductionReady = "yes"
        }
    }
    if ($Role -eq "candidate") {
        return [pscustomobject]@{
            BundleType = "shipped-root-candidate"
            SourceDescription = "GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_CA_BUNDLE_SOURCE"
            RotationId = $RotationId
            ProductionReady = $(if ($CandidateProductionReady) { "yes" } else { "no" })
        }
    }
    if ($Role -eq "user") {
        return [pscustomobject]@{
            BundleType = "user-dev"
            SourceDescription = "GXOS_NAVIGATOR_USER_CA_BUNDLE_SOURCE"
            RotationId = $null
            ProductionReady = "auto"
        }
    }
    if ($Role -eq "production" -and $SourcePath -and
        [System.IO.Path]::GetFullPath($SourcePath).Equals(
            [System.IO.Path]::GetFullPath($NavigatorProductionCaBundleSourcePath),
            [System.StringComparison]::OrdinalIgnoreCase)) {
        return [pscustomobject]@{
            BundleType = "shipped-public"
            SourceDescription = "curl-ca-extract:Mozilla-2026-08-13"
            RotationId = $NavigatorProductionCaBundleRotationId
            ProductionReady = "no"
        }
    }
    return [pscustomobject]@{
        BundleType = "production-source"
        SourceDescription = "GXOS_NAVIGATOR_PRODUCTION_CA_BUNDLE_SOURCE"
        RotationId = $null
        ProductionReady = "auto"
    }
}

if (-not ("GxosPngCrc32" -as [type])) {
    Add-Type -TypeDefinition @"
using System;

public static class GxosPngCrc32
{
    private static readonly uint[] Table = CreateTable();

    private static uint[] CreateTable()
    {
        uint[] table = new uint[256];
        for (uint i = 0; i < table.Length; ++i)
        {
            uint c = i;
            for (int j = 0; j < 8; ++j)
            {
                c = (c & 1u) != 0u ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            table[i] = c;
        }
        return table;
    }

    public static uint Compute(byte[] data, int offset, int count)
    {
        uint c = 0xFFFFFFFFu;
        int end = offset + count;
        for (int i = offset; i < end; ++i)
        {
            c = Table[(c ^ data[i]) & 0xFF] ^ (c >> 8);
        }
        return c ^ 0xFFFFFFFFu;
    }
}
"@
}

function ConvertTo-PngUInt32Be {
    param([Parameter(Mandatory = $true)][uint32]$Value)

    $bytes = [System.BitConverter]::GetBytes($Value)
    [Array]::Reverse($bytes)
    return $bytes
}

function Read-PngUInt32Be {
    param(
        [Parameter(Mandatory = $true)][byte[]]$Bytes,
        [Parameter(Mandatory = $true)][int]$Offset
    )

    return ([uint32]$Bytes[$Offset] -shl 24) -bor
        ([uint32]$Bytes[$Offset + 1] -shl 16) -bor
        ([uint32]$Bytes[$Offset + 2] -shl 8) -bor
        [uint32]$Bytes[$Offset + 3]
}

function New-PngSmokeFixtureWithPadding {
    param(
        [Parameter(Mandatory = $true)][string]$SourcePath,
        [Parameter(Mandatory = $true)][string]$TargetPath,
        [Parameter(Mandatory = $true)][int]$PaddingBytes
    )

    if (-not (Test-Path -LiteralPath $SourcePath -PathType Leaf)) {
        throw "PNG smoke source not found: $SourcePath"
    }

    $bytes = [System.IO.File]::ReadAllBytes((Resolve-Path $SourcePath))
    if ($bytes.Length -lt 33) {
        throw "PNG smoke source is too small to be valid: $SourcePath"
    }

    $signature = 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A
    for ($i = 0; $i -lt $signature.Length; ++$i) {
        if ($bytes[$i] -ne $signature[$i]) {
            throw "PNG smoke source is not a valid PNG: $SourcePath"
        }
    }

    $iendOffset = -1
    for ($offset = 8; $offset + 12 -le $bytes.Length; ) {
        $chunkLength = Read-PngUInt32Be -Bytes $bytes -Offset $offset
        $chunkType = [System.Text.Encoding]::ASCII.GetString($bytes, $offset + 4, 4)
        $chunkEnd = $offset + 12 + [int]$chunkLength
        if ($chunkEnd -gt $bytes.Length) {
            throw "PNG smoke source has a truncated chunk: $SourcePath"
        }
        if ($chunkType -eq "IEND") {
            $iendOffset = $offset
            break
        }
        $offset = $chunkEnd
    }

    if ($iendOffset -lt 0) {
        throw "PNG smoke source does not contain an IEND chunk: $SourcePath"
    }

    $padding = New-Object byte[] $PaddingBytes
    for ($i = 0; $i -lt $padding.Length; ++$i) {
        $padding[$i] = [byte]0x41
    }

    $chunkTypeBytes = [System.Text.Encoding]::ASCII.GetBytes("tEXt")
    $keywordBytes = [System.Text.Encoding]::ASCII.GetBytes("Comment")
    $chunkData = New-Object byte[] ($keywordBytes.Length + 1 + $padding.Length)
    [Array]::Copy($keywordBytes, 0, $chunkData, 0, $keywordBytes.Length)
    $chunkData[$keywordBytes.Length] = 0
    [Array]::Copy($padding, 0, $chunkData, $keywordBytes.Length + 1, $padding.Length)

    $crcInput = New-Object byte[] ($chunkTypeBytes.Length + $chunkData.Length)
    [Array]::Copy($chunkTypeBytes, 0, $crcInput, 0, $chunkTypeBytes.Length)
    [Array]::Copy($chunkData, 0, $crcInput, $chunkTypeBytes.Length, $chunkData.Length)
    $crc = [GxosPngCrc32]::Compute($crcInput, 0, $crcInput.Length)

    $chunkBytes = New-Object byte[] (12 + $chunkData.Length)
    [Array]::Copy((ConvertTo-PngUInt32Be -Value ([uint32]$chunkData.Length)), 0, $chunkBytes, 0, 4)
    [Array]::Copy($chunkTypeBytes, 0, $chunkBytes, 4, 4)
    [Array]::Copy($chunkData, 0, $chunkBytes, 8, $chunkData.Length)
    [Array]::Copy((ConvertTo-PngUInt32Be -Value $crc), 0, $chunkBytes, 8 + $chunkData.Length, 4)

    $outputBytes = New-Object byte[] ($iendOffset + $chunkBytes.Length + ($bytes.Length - $iendOffset))
    [Array]::Copy($bytes, 0, $outputBytes, 0, $iendOffset)
    [Array]::Copy($chunkBytes, 0, $outputBytes, $iendOffset, $chunkBytes.Length)
    [Array]::Copy($bytes, $iendOffset, $outputBytes, $iendOffset + $chunkBytes.Length, $bytes.Length - $iendOffset)

    $outputDir = Split-Path -Parent $TargetPath
    if ($outputDir -and -not (Test-Path -LiteralPath $outputDir)) {
        New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
    }
    [System.IO.File]::WriteAllBytes($TargetPath, $outputBytes)
}

function Invoke-NavigatorCaBundleManifestValidation {
    param(
        [Parameter(Mandatory = $true)][string]$BundlePath,
        [Parameter(Mandatory = $true)][string]$BundleType,
        [Parameter(Mandatory = $true)][string]$OutputManifestPath,
        [Parameter(Mandatory = $true)][string]$SourceDescription,
        [AllowNull()][string]$RotationId,
        [string]$ProductionReady = "auto",
        [AllowNull()][string]$GeneratedUtc
    )

    if (-not (Test-Path -LiteralPath $NavigatorCaBundleManifestScript -PathType Leaf)) {
        throw "Navigator CA bundle manifest helper not found: $NavigatorCaBundleManifestScript"
    }

    $manifestArgs = @(
        "-NoProfile",
        "-ExecutionPolicy", "Bypass",
        "-File", $NavigatorCaBundleManifestScript,
        "-BundlePath", $BundlePath,
        "-BundleType", $BundleType,
        "-OutputManifestPath", $OutputManifestPath,
        "-SourceDescription", $SourceDescription
    )
    if (-not [string]::IsNullOrWhiteSpace($RotationId)) {
        $manifestArgs += @("-RotationId", $RotationId.Trim())
    }
    if (-not [string]::IsNullOrWhiteSpace($GeneratedUtc)) {
        $manifestArgs += @("-GeneratedUtc", $GeneratedUtc.Trim())
    }
    if ($ProductionReady -ne "auto") {
        $manifestArgs += @("-ProductionReady", $ProductionReady)
    }

    $output = @(& powershell @manifestArgs 2>&1)
    if ($LASTEXITCODE -ne 0) {
        throw "Navigator CA bundle manifest helper failed for $BundlePath."
    }

    $manifest = Get-Content -LiteralPath $OutputManifestPath -Raw | ConvertFrom-Json
    return [pscustomobject]@{
        ManifestPath = [System.IO.Path]::GetFullPath($OutputManifestPath)
        Manifest = $manifest
        Output = @($output | ForEach-Object { "$_" })
    }
}

function Write-NavigatorTrustProfile {
    param(
        [Parameter(Mandatory = $true)][string]$ProfilePath,
        [Parameter(Mandatory = $true)]$Manifest,
        [Parameter(Mandatory = $true)][ValidateSet("fixture-only", "candidate")][string]$ProfileClass,
        [Parameter(Mandatory = $true)][string]$SourceDate,
        [AllowNull()][string]$CandidateQualificationManifestSha256
    )

    $profile = New-NavigatorTrustProfileDocument -Manifest $Manifest -ProfileClass $ProfileClass -SourceDate $SourceDate
    if (-not [string]::IsNullOrWhiteSpace($CandidateQualificationManifestSha256)) {
        if ($ProfileClass -ne "candidate" -or $CandidateQualificationManifestSha256 -notmatch '^[0-9a-fA-F]{64}$') {
            throw "NAVHTTPS24 qualification metadata can only bind a candidate profile to a valid manifest SHA-256."
        }
        $profile["navhttps24_candidate_qualification_manifest_sha256"] = $CandidateQualificationManifestSha256.ToLowerInvariant()
    }
    $json = $profile | ConvertTo-Json -Depth 6
    [System.IO.File]::WriteAllText($ProfilePath, $json + [Environment]::NewLine, [System.Text.Encoding]::ASCII)
    return $profile
}

function Update-NavigatorTrustProfileMode {
    param([Parameter(Mandatory = $true)][string]$ProfilePath, [Parameter(Mandatory = $true)][string]$Mode)
    switch ($Mode) {
        "normal" { return }
        "missing" {
            if (Test-Path -LiteralPath $ProfilePath -PathType Leaf) { Remove-Item -LiteralPath $ProfilePath -Force }
            return
        }
        default {
            if (-not (Test-Path -LiteralPath $ProfilePath -PathType Leaf)) {
                throw "Trust profile mutation requires a generated profile: $ProfilePath"
            }
            $profile = Get-Content -LiteralPath $ProfilePath -Raw | ConvertFrom-Json
            switch ($Mode) {
                "hash-mismatch" {
                    $sha = [string]$profile.bundle_sha256
                    $profile.bundle_sha256 = $(if ($sha[0] -eq '0') { '1' } else { '0' }) + $sha.Substring(1)
                }
                "unsupported-version" { $profile.schema_version = "guidexos.navigator.trust-profile.v99"; $profile.profile_version = 99 }
                "missing-approval" { $profile.profile_class = "release-approved"; $profile.approval_state = "release-approved"; $profile.authorization_evidence = "none"; $profile.approval_authenticated = $true }
            }
            $json = $profile | ConvertTo-Json -Depth 6
            [System.IO.File]::WriteAllText($ProfilePath, $json + [Environment]::NewLine, [System.Text.Encoding]::ASCII)
        }
    }
}

function Update-NavigatorCaBundleManifestMode {
    param(
        [Parameter(Mandatory = $true)][string]$ManifestPath,
        [Parameter(Mandatory = $true)][string]$Mode
    )

    switch ($Mode) {
        "normal" { return }
        "missing" {
            if (Test-Path -LiteralPath $ManifestPath -PathType Leaf) {
                Remove-Item -LiteralPath $ManifestPath -Force
            }
            return
        }
        default {
            if (-not (Test-Path -LiteralPath $ManifestPath -PathType Leaf)) {
                throw "Navigator CA manifest mutation requires an existing manifest: $ManifestPath"
            }

            $manifest = Get-Content -LiteralPath $ManifestPath -Raw | ConvertFrom-Json
            switch ($Mode) {
                "hash-mismatch" {
                    $sha = [string]$manifest.sha256
                    if ([string]::IsNullOrWhiteSpace($sha) -or $sha.Length -ne 64) {
                        throw "Navigator CA manifest mutation could not read a 64-character sha256 from $ManifestPath"
                    }
                    $manifest.sha256 = $(if ($sha[0] -eq '0') { '1' } else { '0' }) + $sha.Substring(1)
                }
                "test-only" {
                    $manifest.test_only = "yes"
                }
            }

            $json = $manifest | ConvertTo-Json -Depth 4
            [System.IO.File]::WriteAllText($ManifestPath, $json + [Environment]::NewLine, [System.Text.Encoding]::ASCII)
        }
    }
}

$WallpaperNames = @(
    "blueflower",
    "dinos",
    "flower",
    "guidexosspace",
    "guidexosspace3",
    "redflower",
    "ameoba",
    "ameobagx",
    "tronporche",
    "Wallpaper2",
    "merlin",
    "merlin2",
    "greenmedow",
    "cpu",
    "mountains"
)

$BareMetalAliases = @{
    "blueflower"    = @{ Full = "blueflwr.gxi"; Thumb = "bluef_t.gxi" }
    "dinos"         = @{ Full = "dinos.gxi";    Thumb = "dinos_t.gxi" }
    "flower"        = @{ Full = "flower.gxi";   Thumb = "flower_t.gxi" }
    "guidexosspace" = @{ Full = "gspace.gxi";   Thumb = "gspace_t.gxi" }
    "guidexosspace3" = @{ Full = "gspace2.gxi"; Thumb = "gspac2_t.gxi" }
    "redflower"     = @{ Full = "redflwr.gxi";  Thumb = "redf_t.gxi" }
    "ameoba"        = @{ Full = "ameoba.gxi";   Thumb = "ameoba_t.gxi" }
    "ameobagx"      = @{ Full = "ameobagx.gxi"; Thumb = "amebgx_t.gxi" }
    "tronporche"    = @{ Full = "tronpor.gxi";  Thumb = "tronp_t.gxi" }
    "Wallpaper2"    = @{ Full = "wallp2.gxi";   Thumb = "wallp2_t.gxi" }
    "merlin"        = @{ Full = "merlin.gxi";   Thumb = "merlin_t.gxi" }
    "merlin2"       = @{ Full = "merlin2.gxi";  Thumb = "merlin2_t.gxi" }
    "greenmedow"    = @{ Full = "greenmedow.gxi"; Thumb = "greenmedow_t.gxi" }
    "cpu"           = @{ Full = "cpu.gxi";      Thumb = "cpu_t.gxi" }
    "mountains"     = @{ Full = "mountains.gxi"; Thumb = "mountains_t.gxi" }
}

Add-Type -AssemblyName System.Drawing

function Write-U16LE([byte[]]$Buffer, [int]$Offset, [int]$Value) {
    $Buffer[$Offset] = [byte]($Value -band 0xFF)
    $Buffer[$Offset + 1] = [byte](($Value -shr 8) -band 0xFF)
}

function Write-U32LE([byte[]]$Buffer, [int]$Offset, [uint32]$Value) {
    $Buffer[$Offset] = [byte]($Value -band 0xFF)
    $Buffer[$Offset + 1] = [byte](($Value -shr 8) -band 0xFF)
    $Buffer[$Offset + 2] = [byte](($Value -shr 16) -band 0xFF)
    $Buffer[$Offset + 3] = [byte](($Value -shr 24) -band 0xFF)
}

function Write-Ascii([byte[]]$Buffer, [int]$Offset, [string]$Text, [int]$Length) {
    $bytes = [System.Text.Encoding]::ASCII.GetBytes($Text)
    for ($i = 0; $i -lt $Length; $i++) {
        $Buffer[$Offset + $i] = if ($i -lt $bytes.Length) { $bytes[$i] } else { [byte]0x20 }
    }
}

function Get-ShortName([string]$Name, [hashtable]$Used) {
    $base = [System.IO.Path]::GetFileNameWithoutExtension($Name).ToUpperInvariant() -replace '[^A-Z0-9]', ''
    $ext = ([System.IO.Path]::GetExtension($Name).TrimStart('.').ToUpperInvariant() -replace '[^A-Z0-9]', '')
    if ($ext.Length -gt 3) { $ext = $ext.Substring(0, 3) }
    if ($base.Length -eq 0) { $base = "FILE" }
    $candidateBase = if ($base.Length -le 8) { $base } else { $base.Substring(0, 6) + "~1" }
    $n = 1
    while ($true) {
        $rawBase = $candidateBase
        if ($Used.ContainsKey(($rawBase.PadRight(8).Substring(0, 8) + $ext.PadRight(3).Substring(0, 3)))) {
            $suffix = "~$n"
            $take = [Math]::Min(8 - $suffix.Length, $base.Length)
            $rawBase = $base.Substring(0, $take) + $suffix
            $n++
        }
        $raw = $rawBase.PadRight(8).Substring(0, 8) + $ext.PadRight(3).Substring(0, 3)
        if (-not $Used.ContainsKey($raw)) {
            $Used[$raw] = $true
            return $raw
        }
    }
}

function Get-LfnChecksum([string]$ShortRaw) {
    $sum = 0
    foreach ($b in [System.Text.Encoding]::ASCII.GetBytes($ShortRaw)) {
        $sum = ((($sum -band 1) -shl 7) + ($sum -shr 1) + $b) -band 0xFF
    }
    return [byte]$sum
}

function New-LfnEntries([string]$LongName, [string]$ShortRaw) {
    $chars = [System.Text.Encoding]::Unicode.GetBytes($LongName)
    $ucs = New-Object System.Collections.Generic.List[UInt16]
    for ($i = 0; $i -lt $chars.Length; $i += 2) {
        $ucs.Add([BitConverter]::ToUInt16($chars, $i))
    }
    $entryCount = [Math]::Ceiling(($ucs.Count + 1) / 13)
    $checksum = Get-LfnChecksum $ShortRaw
    $entries = New-Object System.Collections.Generic.List[byte[]]
    for ($seq = $entryCount; $seq -ge 1; $seq--) {
        $entry = New-Object byte[] 32
        for ($i = 0; $i -lt 32; $i++) { $entry[$i] = 0xFF }
        $entry[0] = [byte]$seq
        if ($seq -eq $entryCount) { $entry[0] = $entry[0] -bor 0x40 }
        $entry[11] = 0x0F
        $entry[12] = 0
        $entry[13] = $checksum
        $entry[26] = 0
        $entry[27] = 0
        $positions = @(1,3,5,7,9,14,16,18,20,22,24,28,30)
        for ($i = 0; $i -lt 13; $i++) {
            $charIndex = (($seq - 1) * 13) + $i
            $value = if ($charIndex -lt $ucs.Count) { $ucs[$charIndex] } elseif ($charIndex -eq $ucs.Count) { 0 } else { 0xFFFF }
            Write-U16LE $entry $positions[$i] $value
        }
        $entries.Add($entry)
    }
    Write-Output -NoEnumerate $entries.ToArray()
}

function New-DirectoryEntry([string]$ShortRaw, [byte]$Attr, [uint32]$Cluster, [uint32]$Size) {
    $entry = New-Object byte[] 32
    Write-Ascii $entry 0 $ShortRaw 11
    $entry[11] = $Attr
    Write-U16LE $entry 20 (($Cluster -shr 16) -band 0xFFFF)
    Write-U16LE $entry 26 ($Cluster -band 0xFFFF)
    Write-U32LE $entry 28 $Size
    return $entry
}

function Write-GximgFile([string]$SourcePath, [string]$TargetPath, [int]$MaxWidth = 0, [int]$MaxHeight = 0) {
    $sourceBitmap = [System.Drawing.Bitmap]::FromFile($SourcePath)
    $bitmap = $sourceBitmap
    if ($MaxWidth -gt 0 -and $MaxHeight -gt 0 -and ($sourceBitmap.Width -gt $MaxWidth -or $sourceBitmap.Height -gt $MaxHeight)) {
        $scaleX = [double]$MaxWidth / [double]$sourceBitmap.Width
        $scaleY = [double]$MaxHeight / [double]$sourceBitmap.Height
        $scale = [Math]::Min($scaleX, $scaleY)
        $targetWidth = [Math]::Max(1, [int][Math]::Round($sourceBitmap.Width * $scale))
        $targetHeight = [Math]::Max(1, [int][Math]::Round($sourceBitmap.Height * $scale))
        $resized = New-Object System.Drawing.Bitmap $targetWidth, $targetHeight
        $graphics = [System.Drawing.Graphics]::FromImage($resized)
        try {
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $graphics.DrawImage($sourceBitmap, 0, 0, $targetWidth, $targetHeight)
        } finally {
            $graphics.Dispose()
        }
        $bitmap = $resized
    }
    try {
        $fs = [System.IO.File]::Open($TargetPath, [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write)
        try {
            $bw = New-Object System.IO.BinaryWriter($fs)
            $bw.Write([System.Text.Encoding]::ASCII.GetBytes("GXIMG001"))
            $bw.Write([uint32]$bitmap.Width)
            $bw.Write([uint32]$bitmap.Height)
            $bw.Write([uint32]1)
            for ($y = 0; $y -lt $bitmap.Height; $y++) {
                for ($x = 0; $x -lt $bitmap.Width; $x++) {
                    $bw.Write([uint32]([int64]$bitmap.GetPixel($x, $y).ToArgb() -band 0xFFFFFFFFL))
                }
            }
            $bw.Flush()
        } finally {
            $fs.Dispose()
        }
    } finally {
        if ($bitmap -ne $sourceBitmap) { $bitmap.Dispose() }
        $sourceBitmap.Dispose()
    }
}

function Write-ResizedPngFile([string]$SourcePath, [string]$TargetPath, [int]$MaxWidth = 0, [int]$MaxHeight = 0) {
    $sourceBitmap = [System.Drawing.Bitmap]::FromFile($SourcePath)
    $bitmap = $sourceBitmap
    if ($MaxWidth -gt 0 -and $MaxHeight -gt 0 -and ($sourceBitmap.Width -gt $MaxWidth -or $sourceBitmap.Height -gt $MaxHeight)) {
        $scaleX = [double]$MaxWidth / [double]$sourceBitmap.Width
        $scaleY = [double]$MaxHeight / [double]$sourceBitmap.Height
        $scale = [Math]::Min($scaleX, $scaleY)
        $targetWidth = [Math]::Max(1, [int][Math]::Round($sourceBitmap.Width * $scale))
        $targetHeight = [Math]::Max(1, [int][Math]::Round($sourceBitmap.Height * $scale))
        $resized = New-Object System.Drawing.Bitmap $targetWidth, $targetHeight
        $graphics = [System.Drawing.Graphics]::FromImage($resized)
        try {
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $graphics.DrawImage($sourceBitmap, 0, 0, $targetWidth, $targetHeight)
        } finally {
            $graphics.Dispose()
        }
        $bitmap = $resized
    }
    try {
        $bitmap.Save($TargetPath, [System.Drawing.Imaging.ImageFormat]::Png)
    } finally {
        if ($bitmap -ne $sourceBitmap) { $bitmap.Dispose() }
        $sourceBitmap.Dispose()
    }
}

function Add-DirectoryRecord([System.Collections.Generic.List[byte[]]]$Entries, [string]$LongName, [string]$ShortRaw, [byte]$Attr, [uint32]$Cluster, [uint32]$Size) {
    foreach ($lfn in (New-LfnEntries $LongName $ShortRaw)) { $Entries.Add($lfn) }
    $Entries.Add((New-DirectoryEntry $ShortRaw $Attr $Cluster $Size))
}

function Write-Fat32Image([string]$ImagePath, [string]$WallpaperDir, [array]$Files, [int]$SizeMB, [switch]$SmokeCaFixture) {
    $bytesPerSector = 512
    # The wallpaper pack stages a fairly large number of image + thumbnail
    # files, so use a slightly larger cluster here to keep the fixed directory
    # block from overflowing as the asset list grows.
    $sectorsPerCluster = 16
    $reservedSectors = 32
    $fatCount = 2
    $totalSectors = [int](($SizeMB * 1024 * 1024) / $bytesPerSector)
    $fatSectors = 256
    $dataStartSector = $reservedSectors + ($fatCount * $fatSectors)
    $clusterBytes = $bytesPerSector * $sectorsPerCluster
    $nextCluster = 2
    $fat = New-Object uint32[] ([int](($fatSectors * $bytesPerSector) / 4))
    $fat[0] = 0x0FFFFFF8
    $fat[1] = 0x0FFFFFFF

    $rootCluster = $nextCluster++
    $wallpaperCluster = $nextCluster++
    $fat[$rootCluster] = 0x0FFFFFFF
    $fat[$wallpaperCluster] = 0x0FFFFFFF

    $pendingFiles = @()
    $hasCerts = $false
    $hasConfig = $false
    $hasConfigCerts = $false
    $hasConfigNavigator = $false
    $hasApps = $false
    $appDirectories = @()
    foreach ($file in $Files) {
        $fullPath = [System.IO.Path]::GetFullPath($file.FullName)
        $relativePath = Get-StagedRelativePath $OutputDir $fullPath
        $directory = [System.IO.Path]::GetDirectoryName($relativePath)
        if ($null -eq $directory) { $directory = "" }
        $directory = $directory.Replace('\', '/')
        switch -Regex ($directory) {
            '^wall$' {
                break
            }
            '^certs$' {
                $hasCerts = $true
                break
            }
            '^config/certs$' {
                $hasConfig = $true
                $hasConfigCerts = $true
                break
            }
            '^config/navigator$' {
                $hasConfig = $true
                $hasConfigNavigator = $true
                break
            }
            '^Apps$' {
                $hasApps = $true
                if ($appDirectories -notcontains 'Apps') { $appDirectories += 'Apps' }
                break
            }
            '^Apps/.+$' {
                $hasApps = $true
                $parts = $directory.Split('/')
                $path = ''
                for ($partIndex = 0; $partIndex -lt $parts.Length; $partIndex++) {
                    $path = if ($path) { "$path/$($parts[$partIndex])" } else { $parts[$partIndex] }
                    if ($appDirectories -notcontains $path) { $appDirectories += $path }
                }
                break
            }
            default {
                throw "Unexpected staged file path for ramdisk image: $relativePath"
            }
        }
        $readDeadline = (Get-Date).AddSeconds(10)
        do {
            try {
                $bytes = [System.IO.File]::ReadAllBytes($fullPath)
                break
            } catch [System.IO.IOException] {
                if ((Get-Date) -ge $readDeadline) {
                    throw
                }
                Start-Sleep -Milliseconds 200
            }
        } while ($true)
        $pendingFiles += [pscustomobject]@{
            Name = $file.Name
            FullName = $fullPath
            RelativePath = $relativePath
            Directory = $directory
            # Keep the staged file metadata from the original enumeration so the
            # generator does not depend on a second filesystem lookup during smoke.
            Size = [uint32]$bytes.Length
            Bytes = $bytes
        }
    }

    $certsCluster = $null
    $configCluster = $null
    $configCertsCluster = $null
    $configNavigatorCluster = $null
    if ($hasCerts) {
        $certsCluster = $nextCluster++
        $fat[$certsCluster] = 0x0FFFFFFF
    }
    if ($hasConfig) {
        $configCluster = $nextCluster++
        $fat[$configCluster] = 0x0FFFFFFF
    }
    if ($hasConfigCerts) {
        $configCertsCluster = $nextCluster++
        $fat[$configCertsCluster] = 0x0FFFFFFF
    }
    if ($hasConfigNavigator) {
        $configNavigatorCluster = $nextCluster++
        $fat[$configNavigatorCluster] = 0x0FFFFFFF
    }
    if ($hasApps) {
        $appDirectoryClusters = @{}
        foreach ($appDirectory in ($appDirectories | Sort-Object { ($_ -split '/').Length })) {
            $cluster = $nextCluster++
            $fat[$cluster] = 0x0FFFFFFF
            $appDirectoryClusters[$appDirectory] = [uint32]$cluster
        }
    }

    $fileRecords = @()
    foreach ($pending in $pendingFiles) {
        $clusters = [Math]::Max(1, [Math]::Ceiling($pending.Size / $clusterBytes))
        $start = $nextCluster
        for ($i = 0; $i -lt $clusters; $i++) {
            $cluster = $nextCluster++
            $fat[$cluster] = if ($i -eq $clusters - 1) { 0x0FFFFFFF } else { [uint32]($cluster + 1) }
        }
        $fileRecords += [pscustomobject]@{
            Name = $pending.Name
            FullName = $pending.FullName
            RelativePath = $pending.RelativePath
            Directory = $pending.Directory
            Size = $pending.Size
            Bytes = $pending.Bytes
            Cluster = [uint32]$start
        }
    }

    $imageOpenDeadline = (Get-Date).AddSeconds(10)
    do {
        try {
            $stream = [System.IO.File]::Open($ImagePath, [System.IO.FileMode]::Create, [System.IO.FileAccess]::ReadWrite)
            break
        } catch [System.IO.IOException] {
            if ((Get-Date) -ge $imageOpenDeadline) {
                throw
            }
            Start-Sleep -Milliseconds 200
        }
    } while ($true)
    try {
        $stream.SetLength($SizeMB * 1024 * 1024)
        $sector = New-Object byte[] $bytesPerSector
        $sector[0] = 0xEB; $sector[1] = 0x58; $sector[2] = 0x90
        Write-Ascii $sector 3 "GUIDEXOS" 8
        Write-U16LE $sector 11 $bytesPerSector
        $sector[13] = [byte]$sectorsPerCluster
        Write-U16LE $sector 14 $reservedSectors
        $sector[16] = [byte]$fatCount
        $sector[21] = 0xF8
        Write-U32LE $sector 32 $totalSectors
        Write-U32LE $sector 36 $fatSectors
        Write-U32LE $sector 44 $rootCluster
        Write-U16LE $sector 48 1
        Write-U16LE $sector 50 6
        $sector[64] = 0x80
        $sector[66] = 0x29
        Write-U32LE $sector 67 0x47585750
        Write-Ascii $sector 71 "GXWALLPAPER" 11
        Write-Ascii $sector 82 "FAT32   " 8
        $sector[510] = 0x55; $sector[511] = 0xAA
        $stream.Write($sector, 0, $sector.Length)

        $fsInfo = New-Object byte[] $bytesPerSector
        Write-U32LE $fsInfo 0 0x41615252
        Write-U32LE $fsInfo 484 0x61417272
        Write-U32LE $fsInfo 488 ([uint32]::MaxValue)
        Write-U32LE $fsInfo 492 $nextCluster
        $fsInfo[510] = 0x55; $fsInfo[511] = 0xAA
        $stream.Position = $bytesPerSector
        $stream.Write($fsInfo, 0, $fsInfo.Length)

        for ($fatIndex = 0; $fatIndex -lt $fatCount; $fatIndex++) {
            $stream.Position = ($reservedSectors + ($fatIndex * $fatSectors)) * $bytesPerSector
            $fatBytes = New-Object byte[] ($fatSectors * $bytesPerSector)
            for ($i = 0; $i -lt $fat.Length; $i++) { Write-U32LE $fatBytes ($i * 4) $fat[$i] }
            $stream.Write($fatBytes, 0, $fatBytes.Length)
        }

        $rootEntries = New-Object 'System.Collections.Generic.List[byte[]]'
        $usedRoot = @{}
        Add-DirectoryRecord $rootEntries "wall" (Get-ShortName "wall" $usedRoot) 0x10 $wallpaperCluster 0
        if ($null -ne $certsCluster) {
            Add-DirectoryRecord $rootEntries "certs" (Get-ShortName "certs" $usedRoot) 0x10 $certsCluster 0
        }
        if ($null -ne $configCluster) {
            Add-DirectoryRecord $rootEntries "config" (Get-ShortName "config" $usedRoot) 0x10 $configCluster 0
        }
        if ($hasApps) {
            Add-DirectoryRecord $rootEntries "Apps" (Get-ShortName "Apps" $usedRoot) 0x10 $appDirectoryClusters['Apps'] 0
        }

        $wallEntries = New-Object 'System.Collections.Generic.List[byte[]]'
        $usedWall = @{}
        $certEntries = if ($null -ne $certsCluster) { New-Object 'System.Collections.Generic.List[byte[]]' } else { $null }
        $usedCert = @{}
        $configEntries = if ($null -ne $configCluster) { New-Object 'System.Collections.Generic.List[byte[]]' } else { $null }
        $usedConfig = @{}
        $configCertEntries = if ($null -ne $configCertsCluster) { New-Object 'System.Collections.Generic.List[byte[]]' } else { $null }
        $usedConfigCert = @{}
        $configNavigatorEntries = if ($null -ne $configNavigatorCluster) { New-Object 'System.Collections.Generic.List[byte[]]' } else { $null }
        $usedConfigNavigator = @{}
        $appDirectoryEntries = @{}
        $appDirectoryUsed = @{}
        foreach ($appDirectory in $appDirectories) {
            $appDirectoryEntries[$appDirectory] = New-Object 'System.Collections.Generic.List[byte[]]'
            $appDirectoryUsed[$appDirectory] = @{}
        }

        if ($null -ne $configEntries) {
            if ($null -ne $configCertsCluster) {
                Add-DirectoryRecord $configEntries "certs" (Get-ShortName "certs" $usedConfig) 0x10 $configCertsCluster 0
            }
            if ($null -ne $configNavigatorCluster) {
                Add-DirectoryRecord $configEntries "navigator" (Get-ShortName "navigator" $usedConfig) 0x10 $configNavigatorCluster 0
            }
        }
        foreach ($appDirectory in ($appDirectories | Sort-Object { ($_ -split '/').Length })) {
            if ($appDirectory -eq 'Apps') { continue }
            $separator = $appDirectory.LastIndexOf('/')
            $parent = $appDirectory.Substring(0, $separator)
            $name = $appDirectory.Substring($separator + 1)
            Add-DirectoryRecord $appDirectoryEntries[$parent] $name `
                (Get-ShortName $name $appDirectoryUsed[$parent]) 0x10 $appDirectoryClusters[$appDirectory] 0
        }

        foreach ($record in $fileRecords) {
            if ($record.Directory -like 'Apps/*') {
                Add-DirectoryRecord $appDirectoryEntries[$record.Directory] $record.Name `
                    (Get-ShortName $record.Name $appDirectoryUsed[$record.Directory]) 0x20 $record.Cluster $record.Size
                continue
            }
            switch ($record.Directory) {
                "wall" {
                    Add-DirectoryRecord $wallEntries $record.Name (Get-ShortName $record.Name $usedWall) 0x20 $record.Cluster $record.Size
                    break
                }
                "certs" {
                    Add-DirectoryRecord $certEntries $record.Name (Get-ShortName $record.Name $usedCert) 0x20 $record.Cluster $record.Size
                    break
                }
                "config/certs" {
                    Add-DirectoryRecord $configCertEntries $record.Name (Get-ShortName $record.Name $usedConfigCert) 0x20 $record.Cluster $record.Size
                    break
                }
                "config/navigator" {
                    Add-DirectoryRecord $configNavigatorEntries $record.Name (Get-ShortName $record.Name $usedConfigNavigator) 0x20 $record.Cluster $record.Size
                    break
                }
            }
        }

        foreach ($pair in @(
            @($rootCluster, $rootEntries),
            @($wallpaperCluster, $wallEntries),
            @($certsCluster, $certEntries),
            @($configCluster, $configEntries),
            @($configCertsCluster, $configCertEntries),
            @($configNavigatorCluster, $configNavigatorEntries)
        )) {
            if ($null -eq $pair[0] -or $null -eq $pair[1]) { continue }
            $cluster = [uint32]$pair[0]
            $entries = $pair[1]
            $dirBytes = New-Object byte[] $clusterBytes
            $offset = 0
            foreach ($entry in $entries) {
                [Array]::Copy($entry, 0, $dirBytes, $offset, 32)
                $offset += 32
            }
            $stream.Position = ($dataStartSector + (($cluster - 2) * $sectorsPerCluster)) * $bytesPerSector
            $stream.Write($dirBytes, 0, $dirBytes.Length)
        }

        foreach ($appDirectory in $appDirectories) {
            $cluster = [uint32]$appDirectoryClusters[$appDirectory]
            $entries = $appDirectoryEntries[$appDirectory]
            $dirBytes = New-Object byte[] $clusterBytes
            $offset = 0
            foreach ($entry in $entries) {
                [Array]::Copy($entry, 0, $dirBytes, $offset, 32)
                $offset += 32
            }
            $stream.Position = ($dataStartSector + (($cluster - 2) * $sectorsPerCluster)) * $bytesPerSector
            $stream.Write($dirBytes, 0, $dirBytes.Length)
        }

        foreach ($record in $fileRecords) {
            $data = $record.Bytes
            $stream.Position = ($dataStartSector + (($record.Cluster - 2) * $sectorsPerCluster)) * $bytesPerSector
            $stream.Write($data, 0, $data.Length)
            Write-Host "      added /$($record.RelativePath.Replace('\', '/')) ($([Math]::Round($record.Size / 1KB, 1)) KB)" -ForegroundColor Gray
        }
    } finally {
        $stream.Dispose()
    }
}

$staged = @()
$stagedRootCaBundle = $false
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
$wallpaperDir = Join-Path $OutputDir "wall"
$certsDir = Join-Path $OutputDir "certs"
$configDir = Join-Path $OutputDir "config"
$appsDir = Join-Path $OutputDir "Apps"
foreach ($stagingDir in @($wallpaperDir, $certsDir, $configDir, $appsDir)) {
    if (-not (Test-Path -LiteralPath $stagingDir)) { continue }

    $removeDeadline = (Get-Date).AddSeconds(10)
    do {
        try {
            Remove-Item -LiteralPath $stagingDir -Recurse -Force -ErrorAction Stop
            break
        } catch [System.IO.IOException] {
            if ((Get-Date) -ge $removeDeadline) {
                throw
            }
            Start-Sleep -Milliseconds 200
        }
    } while ($true)
}
New-Item -ItemType Directory -Force -Path $wallpaperDir | Out-Null
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $OutputImage) | Out-Null

foreach ($packageSourceDir in $NativePackageDirs) {
    if (-not (Test-Path -LiteralPath $packageSourceDir -PathType Container)) {
        throw "Native ELF package directory not found for ramdisk: $packageSourceDir"
    }
    $packageRoot = (Resolve-Path -LiteralPath $packageSourceDir).Path.TrimEnd('\')
    $packageName = Split-Path -Leaf $packageRoot
    $nativeFiles = @(Get-ChildItem -LiteralPath $packageRoot -Recurse -File)
    if ($nativeFiles.Count -eq 0) {
        throw "Native ELF package is empty for ramdisk: $packageRoot"
    }
    $nativeStageRoot = Join-Path $appsDir $packageName
    foreach ($nativeFile in $nativeFiles) {
        $relative = $nativeFile.FullName.Substring($packageRoot.Length + 1).Replace('\', '/')
        $target = Join-Path $nativeStageRoot ($relative.Replace('/', '\'))
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        Copy-Item -LiteralPath $nativeFile.FullName -Destination $target -Force
        $staged += Get-Item -LiteralPath $target
        Write-Host "      staged /Apps/$packageName/$relative in ramdisk" -ForegroundColor Yellow
    }
}

$httpsFaultModeToken = if ([string]::IsNullOrWhiteSpace($env:GXOS_NAVIGATOR_HTTPS_FAULT_MODE)) { $null } else { $env:GXOS_NAVIGATOR_HTTPS_FAULT_MODE.Trim() }
$realPublicProbeEnabled = $env:GXOS_NAVIGATOR_SMOKE_ENABLE_REAL_PUBLIC_HTTPS -eq "1"
$realPublicProbeRequired = $env:GXOS_NAVIGATOR_SMOKE_REQUIRE_REAL_PUBLIC_HTTPS -eq "1"
$realPublicProbeReviewedOverrideEnabled = $env:GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_REVIEWED_OVERRIDE -eq "1"
if ($realPublicProbeRequired) {
    $realPublicProbeEnabled = $true
}
$realPublicProbeTarget = Get-NavigatorRealPublicProbeTarget
$realPublicProbeCaBundleSource = if ($realPublicProbeEnabled) { Get-NavigatorRealPublicProbeCaBundleSource } else { $null }
$realPublicProbeCaBundleInfo = if ($realPublicProbeCaBundleSource) {
    Get-NavigatorPemBundleInfo -LiteralPath $realPublicProbeCaBundleSource -Label "Real public HTTPS probe CA bundle"
} else {
    $null
}
$productionCaSource = Resolve-StagedSourcePath $env:GXOS_NAVIGATOR_PRODUCTION_CA_BUNDLE_SOURCE
$usingDefaultProductionCaSource = $false
if (-not $productionCaSource -and
    [string]::IsNullOrWhiteSpace($env:GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_CA_BUNDLE_SOURCE) -and
    $env:GXOS_NAVIGATOR_DISABLE_SHIPPED_PRODUCTION_CA -ne "1") {
    if (-not (Test-Path -LiteralPath $NavigatorProductionCaBundleSourcePath -PathType Leaf)) {
        throw "Required shipped production CA bundle is absent: $NavigatorProductionCaBundleSourcePath"
    }
    $productionCaSource = [System.IO.Path]::GetFullPath($NavigatorProductionCaBundleSourcePath)
    $usingDefaultProductionCaSource = $true
}
$candidateCaSource = Resolve-StagedSourcePath $env:GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_CA_BUNDLE_SOURCE
$candidateRotationId = if ([string]::IsNullOrWhiteSpace($env:GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_ROTATION_ID)) { $null } else { $env:GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_ROTATION_ID.Trim() }
$candidateProductionReady = $env:GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_PRODUCTION_READY -eq "1"
$productionManifestMode = Get-NavigatorManifestModeToken $env:GXOS_NAVIGATOR_PRODUCTION_CA_MANIFEST_MODE
$userManifestMode = Get-NavigatorManifestModeToken $env:GXOS_NAVIGATOR_USER_CA_MANIFEST_MODE
$trustProfileMode = Get-NavigatorTrustProfileModeToken $env:GXOS_NAVIGATOR_TRUST_PROFILE_MODE

if ($candidateCaSource -and $productionCaSource) {
    throw "Choose either GXOS_NAVIGATOR_PRODUCTION_CA_BUNDLE_SOURCE or GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_CA_BUNDLE_SOURCE, not both."
}

if ($SmokeCaFixture -or $env:GXOS_NAVIGATOR_SMOKE_CA_FIXTURE -eq "1") {
    $smokeCaFixturePath = Join-Path (Split-Path -Parent $ScriptDir) "scripts\fixtures\navigator-smoke-root-ca-bundle.pem"
    if (-not (Test-Path $smokeCaFixturePath)) {
        throw "Smoke CA fixture not found: $smokeCaFixturePath"
    }
    New-Item -ItemType Directory -Force -Path $certsDir | Out-Null
    $targetCa = Join-Path $certsDir "ca-bundle.pem"
    Copy-Item -LiteralPath $smokeCaFixturePath -Destination $targetCa -Force
    $targetCaManifest = Join-Path $certsDir "ca-bundle.manifest"
    $targetCaManifestCompat = Join-Path $certsDir "CABUNDLE.MAN"
    $smokeManifestProfile = Get-NavigatorCaBundleManifestProfile -Role "smoke" -SourcePath $smokeCaFixturePath -ExplicitPublicProbeMaterial:$false
    $smokeManifest = Invoke-NavigatorCaBundleManifestValidation `
        -BundlePath $targetCa `
        -BundleType $smokeManifestProfile.BundleType `
        -OutputManifestPath $targetCaManifest `
        -SourceDescription $smokeManifestProfile.SourceDescription `
        -GeneratedUtc $NavigatorFixtureCaBundleGeneratedUtc
    Copy-Item -LiteralPath $targetCaManifest -Destination $targetCaManifestCompat -Force
    $targetTrustProfile = Join-Path $certsDir "trust-profile.json"
    $null = Write-NavigatorTrustProfile -ProfilePath $targetTrustProfile -Manifest $smokeManifest.Manifest -ProfileClass "fixture-only" -SourceDate "2026-08-13"
    Update-NavigatorTrustProfileMode -ProfilePath $targetTrustProfile -Mode $trustProfileMode
    $staged += Get-Item $targetCa
    $staged += Get-Item $targetCaManifest
    $staged += Get-Item $targetCaManifestCompat
    if (Test-Path -LiteralPath $targetTrustProfile -PathType Leaf) { $staged += Get-Item $targetTrustProfile }
    $stagedRootCaBundle = $true
    Write-Host "      staged smoke-only CA bundle at /certs/ca-bundle.pem" -ForegroundColor Yellow
    Write-Host "      staged CA manifest at /certs/ca-bundle.manifest (type=$($smokeManifest.Manifest.bundle_type), production_ready=$($smokeManifest.Manifest.production_ready), test_only=$($smokeManifest.Manifest.test_only))" -ForegroundColor Yellow
} else {
    $productionBundleSource = if ($candidateCaSource) { $candidateCaSource } else { $productionCaSource }
    if ($productionBundleSource -or $realPublicProbeCaBundleInfo) {
        if ($productionBundleSource -and -not (Test-Path -LiteralPath $productionBundleSource -PathType Leaf)) {
            throw "Production-side CA bundle source not found: $productionBundleSource"
        }
        New-Item -ItemType Directory -Force -Path $certsDir | Out-Null
        $targetCa = Join-Path $certsDir "ca-bundle.pem"
        if ($realPublicProbeCaBundleInfo) {
            if ($productionBundleSource) {
                $baseBundle = [System.IO.File]::ReadAllText($productionBundleSource, [System.Text.Encoding]::ASCII).Trim()
                $publicBundle = $realPublicProbeCaBundleInfo.Text.Trim()
                $sameBundle = [string]::Equals($baseBundle, $publicBundle, [System.StringComparison]::Ordinal)
                $merged = @(
                    $NavigatorRealPublicProbeTrustMarker
                    $(if ($sameBundle) {
                            "# explicit public-root input matches the staged production bundle; duplicate certificates are not embedded."
                        } else {
                            $NavigatorRealPublicProbeTrustDetail
                        })
                    $baseBundle
                    $(if ($sameBundle) { $null } else { $publicBundle })
                    ""
                ) -join "`r`n"
            } else {
                $merged = @(
                    $NavigatorRealPublicProbeTrustMarker
                    "# explicit public-root bundle staged without deterministic validated fixture roots."
                    $realPublicProbeCaBundleInfo.Text.Trim()
                    ""
                ) -join "`r`n"
            }

            $mergedBytes = [System.Text.Encoding]::ASCII.GetByteCount($merged)
            if ($mergedBytes -gt $NavigatorCaBundleSizeCapBytes) {
                throw "Merged production/public CA bundle exceeds the 512 KiB safety cap."
            }
            [System.IO.File]::WriteAllText($targetCa, $merged, [System.Text.Encoding]::ASCII)
        } else {
            Copy-Item -LiteralPath $productionBundleSource -Destination $targetCa -Force
        }
        $targetCaManifest = Join-Path $certsDir "ca-bundle.manifest"
        $targetCaManifestCompat = Join-Path $certsDir "CABUNDLE.MAN"
        $productionRole = if ($candidateCaSource) { "candidate" } else { "production" }
        $productionManifestProfile = Get-NavigatorCaBundleManifestProfile `
            -Role $productionRole `
            -SourcePath $productionBundleSource `
            -ExplicitPublicProbeMaterial:([bool]$realPublicProbeCaBundleInfo) `
            -RotationId $candidateRotationId `
            -CandidateProductionReady:$candidateProductionReady
        $productionManifest = Invoke-NavigatorCaBundleManifestValidation `
            -BundlePath $targetCa `
            -BundleType $productionManifestProfile.BundleType `
            -OutputManifestPath $targetCaManifest `
            -SourceDescription $productionManifestProfile.SourceDescription `
            -RotationId $productionManifestProfile.RotationId `
            -ProductionReady $productionManifestProfile.ProductionReady `
            -GeneratedUtc $(if ($usingDefaultProductionCaSource) { $NavigatorProductionCaBundleGeneratedUtc } else { $null })
        Update-NavigatorCaBundleManifestMode -ManifestPath $targetCaManifest -Mode $productionManifestMode
        if ($productionManifestMode -ne "missing") {
            $productionManifest = [pscustomobject]@{
                ManifestPath = [System.IO.Path]::GetFullPath($targetCaManifest)
                Manifest = Get-Content -LiteralPath $targetCaManifest -Raw | ConvertFrom-Json
                Output = $productionManifest.Output
            }
            Copy-Item -LiteralPath $targetCaManifest -Destination $targetCaManifestCompat -Force
            $profileClass = if ($httpsPolicyToken -and $httpsPolicyToken.Equals("controlled-qualification", [System.StringComparison]::OrdinalIgnoreCase)) { "fixture-only" } else { "candidate" }
            $sourceDate = if ($usingDefaultProductionCaSource) { "2026-08-13" } elseif ($candidateRotationId -match '20[0-9]{2}-[0-9]{2}-[0-9]{2}') { $Matches[0] } else { "unknown" }
            $targetTrustProfile = Join-Path $certsDir "trust-profile.json"
            $navhttps24QualificationManifestSha256 = $null
            if ($candidateRotationId -eq "navhttps24-digicert-g5") {
                if (-not $candidateCaSource -or
                    (Get-FileHash -LiteralPath $candidateCaSource -Algorithm SHA256).Hash.ToLowerInvariant() -ne $NavigatorNavhttps24CandidateBundleSha256) {
                    throw "NAVHTTPS24 requires the exact NAVHTTPS23 DigiCert G5 candidate bundle bytes."
                }
                if (-not (Test-Path -LiteralPath $NavigatorNavhttps24CandidateManifestPath -PathType Leaf) -or
                    (Get-FileHash -LiteralPath $NavigatorNavhttps24CandidateManifestPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $NavigatorNavhttps24CandidateManifestSha256) {
                    throw "NAVHTTPS24 qualification manifest is missing or differs from its pinned SHA-256."
                }
                $navhttps24QualificationManifestSha256 = $NavigatorNavhttps24CandidateManifestSha256
            }
            $null = Write-NavigatorTrustProfile -ProfilePath $targetTrustProfile -Manifest $productionManifest.Manifest -ProfileClass $profileClass -SourceDate $sourceDate -CandidateQualificationManifestSha256 $navhttps24QualificationManifestSha256
            Update-NavigatorTrustProfileMode -ProfilePath $targetTrustProfile -Mode $trustProfileMode
            if (Test-Path -LiteralPath $targetTrustProfile -PathType Leaf) { $staged += Get-Item $targetTrustProfile }
            if ($candidateRotationId -eq "navhttps24-digicert-g5") {
                $targetNavhttps24Manifest = Join-Path $certsDir "navhttps24-candidate-manifest.json"
                Copy-Item -LiteralPath $NavigatorNavhttps24CandidateManifestPath -Destination $targetNavhttps24Manifest -Force
                $staged += Get-Item -LiteralPath $targetNavhttps24Manifest
                $navhttps24FixtureMappings = @(
                    @{ Source = "tests\fixtures\navhttps24\g5-self-signed-path.pem"; Target = "navhttps24-g5-self-signed-path.pem"; Sha256 = "19bee1bcd5609bc62b369a42165370aa9b97bbd35161f58881fef58171abdcdd" },
                    @{ Source = "tests\fixtures\navhttps24\global-g3-cross-signed-path.pem"; Target = "navhttps24-global-g3-cross-signed-path.pem"; Sha256 = "ec6241a29684ccf5baeef3e3ebe28c75b72616e5b6d196e7a13603f7597be987" },
                    @{ Source = "tests\fixtures\navhttps24\leaf-only-chain.pem"; Target = "navhttps24-leaf-only-chain.pem"; Sha256 = "9a2fb9481215b3f56e6717f4cf33e4094bf1ba49017c82909715a90500dd470a" },
                    @{ Source = "tests\fixtures\navhttps24\global-root-g3.pem"; Target = "navhttps24-global-root-g3.pem"; Sha256 = "1914cd2d4cde263315f9e32c7683fc0e1b921919ad12b256d49bf782011c03cc" },
                    @{ Source = "tests\fixtures\navhttps23\expired_g5_chain.pem"; Target = "navhttps24-expired_g5_chain.pem"; Sha256 = "712a122c72de097391abf703e777ca28cbac135622c6e6c60c214db9b8041e8d" },
                    @{ Source = "tests\fixtures\navhttps23\tampered_leaf_chain.pem"; Target = "navhttps24-tampered_leaf_chain.pem"; Sha256 = "77255b9436bc88769740f561595d72e8f11272803ad4d7e7c0058e3ec4d44547" },
                    @{ Source = "tests\fixtures\navhttps23\tampered_issuing_ca_chain.pem"; Target = "navhttps24-tampered_issuing_ca_chain.pem"; Sha256 = "67dcb4b658898cd5b6383c076decb7a4441c6bd14f3fa83b5ed1b7a372744e42" }
                )
                foreach ($fixture in $navhttps24FixtureMappings) {
                    $fixtureSource = Join-Path $RootDir $fixture.Source
                    if (-not (Test-Path -LiteralPath $fixtureSource -PathType Leaf) -or
                        (Get-FileHash -LiteralPath $fixtureSource -Algorithm SHA256).Hash.ToLowerInvariant() -ne $fixture.Sha256) {
                        throw "NAVHTTPS24 fixture failed its pinned integrity check: $($fixture.Source)"
                    }
                    $fixtureTarget = Join-Path $certsDir $fixture.Target
                    Copy-Item -LiteralPath $fixtureSource -Destination $fixtureTarget -Force
                    $staged += Get-Item -LiteralPath $fixtureTarget
                }
            }
        }
        $staged += Get-Item $targetCa
        if (Test-Path -LiteralPath $targetCaManifest -PathType Leaf) {
            $staged += Get-Item $targetCaManifest
            $staged += Get-Item $targetCaManifestCompat
        }
        $stagedRootCaBundle = $true
        if ($realPublicProbeCaBundleInfo) {
            Write-Host "      staged production CA bundle at /certs/ca-bundle.pem with explicit public-root opt-in material" -ForegroundColor Yellow
        } elseif ($candidateCaSource) {
            Write-Host "      staged shipped-root candidate bundle at /certs/ca-bundle.pem" -ForegroundColor Yellow
        } else {
            Write-Host "      staged production CA bundle at /certs/ca-bundle.pem" -ForegroundColor Yellow
        }
        if (Test-Path -LiteralPath $targetCaManifest -PathType Leaf) {
            Write-Host "      staged CA manifest at /certs/ca-bundle.manifest (type=$($productionManifest.Manifest.bundle_type), production_ready=$($productionManifest.Manifest.production_ready), test_only=$($productionManifest.Manifest.test_only))" -ForegroundColor Yellow
            if ($productionManifestMode -ne "normal") {
                Write-Host "      applied production manifest mode override: $productionManifestMode" -ForegroundColor DarkYellow
            }
        } else {
            Write-Host "      production CA manifest intentionally absent at /certs/ca-bundle.manifest" -ForegroundColor DarkYellow
        }
    }
}

if ([string]::IsNullOrWhiteSpace($httpsPolicyToken) -and
    $usingDefaultProductionCaSource -and
    -not $SmokeCaFixture -and
    $env:GXOS_NAVIGATOR_SMOKE_CA_FIXTURE -ne "1") {
    $httpsPolicyToken = "disabled"
    Write-Host "      defaulting bundled Navigator HTTPS policy to Disabled; this build has no authenticated release trust anchor for public HTTPS" -ForegroundColor Yellow
}

$userCaSource = Resolve-StagedSourcePath $env:GXOS_NAVIGATOR_USER_CA_BUNDLE_SOURCE
if ($userCaSource) {
    if (-not (Test-Path $userCaSource)) {
        throw "User CA bundle source not found: $userCaSource"
    }
    $configCertsDir = Join-Path $configDir "certs"
    New-Item -ItemType Directory -Force -Path $configCertsDir | Out-Null
    $targetUserCa = Join-Path $configCertsDir "ca-bundle.pem"
    Copy-Item -LiteralPath $userCaSource -Destination $targetUserCa -Force
    $targetUserManifest = Join-Path $configCertsDir "ca-bundle.manifest"
    $targetUserManifestCompat = Join-Path $configCertsDir "CABUNDLE.MAN"
    $staged += Get-Item $targetUserCa
    $targetUserCaCompat = Join-Path $configCertsDir "CABUNDLE.PEM"
    Copy-Item -LiteralPath $userCaSource -Destination $targetUserCaCompat -Force
    $staged += Get-Item $targetUserCaCompat
    Write-Host "      staged user CA bundle at /config/certs/ca-bundle.pem" -ForegroundColor Yellow
    try {
        $userManifestProfile = Get-NavigatorCaBundleManifestProfile `
            -Role "user" `
            -SourcePath $userCaSource `
            -ExplicitPublicProbeMaterial:$false `
            -RotationId $null `
            -CandidateProductionReady:$false
        $userManifest = Invoke-NavigatorCaBundleManifestValidation `
            -BundlePath $targetUserCa `
            -BundleType $userManifestProfile.BundleType `
            -OutputManifestPath $targetUserManifest `
            -SourceDescription $userManifestProfile.SourceDescription `
            -RotationId $userManifestProfile.RotationId `
            -ProductionReady $userManifestProfile.ProductionReady `
            -GeneratedUtc $NavigatorFixtureCaBundleGeneratedUtc
        Update-NavigatorCaBundleManifestMode -ManifestPath $targetUserManifest -Mode $userManifestMode
        if (Test-Path -LiteralPath $targetUserManifest -PathType Leaf) {
            Copy-Item -LiteralPath $targetUserManifest -Destination $targetUserManifestCompat -Force
            $userManifest = [pscustomobject]@{
                ManifestPath = [System.IO.Path]::GetFullPath($targetUserManifest)
                Manifest = Get-Content -LiteralPath $targetUserManifest -Raw | ConvertFrom-Json
                Output = $userManifest.Output
            }
            $staged += Get-Item $targetUserManifest
            $staged += Get-Item $targetUserManifestCompat
            $targetUserTrustProfile = Join-Path $configCertsDir "trust-profile.json"
            $null = Write-NavigatorTrustProfile -ProfilePath $targetUserTrustProfile -Manifest $userManifest.Manifest -ProfileClass "fixture-only" -SourceDate "unknown"
            Update-NavigatorTrustProfileMode -ProfilePath $targetUserTrustProfile -Mode $trustProfileMode
            if (Test-Path -LiteralPath $targetUserTrustProfile -PathType Leaf) { $staged += Get-Item $targetUserTrustProfile }
            Write-Host "      staged CA manifest at /config/certs/ca-bundle.manifest (type=$($userManifest.Manifest.bundle_type), production_ready=$($userManifest.Manifest.production_ready), test_only=$($userManifest.Manifest.test_only))" -ForegroundColor Yellow
            if ($userManifestMode -ne "normal") {
                Write-Host "      applied user/dev manifest mode override: $userManifestMode" -ForegroundColor DarkYellow
            }
        } else {
            Write-Host "      user/dev CA manifest intentionally absent at /config/certs/ca-bundle.manifest" -ForegroundColor DarkYellow
        }
    } catch {
        Write-Host "      user/dev CA manifest unavailable; continuing with explicit negative-fixture staging ($($_.Exception.Message))" -ForegroundColor DarkYellow
        $global:LASTEXITCODE = 0
    }
}

$configNavigatorDir = Join-Path $configDir "navigator"
New-Item -ItemType Directory -Force -Path $configNavigatorDir | Out-Null

if (-not [string]::IsNullOrWhiteSpace($RoughtimePolicySource)) {
    $policySource = [System.IO.Path]::GetFullPath($RoughtimePolicySource)
    if (-not (Test-Path -LiteralPath $policySource -PathType Leaf)) {
        throw "Roughtime policy fixture is missing: $policySource"
    }
    $policyTarget = Join-Path $configNavigatorDir "roughtime-policy.json"
    Copy-Item -LiteralPath $policySource -Destination $policyTarget -Force
    $staged += Get-Item -LiteralPath $policyTarget
}

if ($env:GXOS_NAVIGATOR_PERSISTENT_NAVIGATION -eq "1") {
    # Keep a short compatibility token early in the generated directory.  The
    # freestanding FAT reader used by the smoke boot can expose the first
    # directory sector reliably even when later LFN entries are unavailable.
    $persistentNavigationMarkerEarly = Join-Path $configNavigatorDir "00PERSNAV.TXT"
    [System.IO.File]::WriteAllText($persistentNavigationMarkerEarly, "enabled`n", [System.Text.Encoding]::ASCII)
    $staged += Get-Item $persistentNavigationMarkerEarly
    $persistentNavigationMarker = Join-Path $configNavigatorDir "persistent-navigation-enabled.txt"
    [System.IO.File]::WriteAllText($persistentNavigationMarker, "enabled`n", [System.Text.Encoding]::ASCII)
    $staged += Get-Item $persistentNavigationMarker
    $persistentNavigationMarkerCompat = Join-Path $configNavigatorDir "PERSNAV.TXT"
    [System.IO.File]::WriteAllText($persistentNavigationMarkerCompat, "enabled`n", [System.Text.Encoding]::ASCII)
    $staged += Get-Item $persistentNavigationMarkerCompat
    Write-Host "      staged Navigator persistent-navigation smoke marker" -ForegroundColor Yellow

    $persistentFixtureSourceDir = Join-Path $RootDir "navigator-smoke\generated"
    foreach ($persistentFixtureName in @(
            "HEAVY.HTM", "TINY.HTM", "FAIL.HTM",
            "HEAVY01.PNG", "HEAVY02.PNG", "HEAVY03.PNG", "HEAVY04.PNG", "HEAVY05.PNG")) {
        $persistentFixtureSource = Join-Path $persistentFixtureSourceDir $persistentFixtureName
        if (-not (Test-Path -LiteralPath $persistentFixtureSource -PathType Leaf)) {
            throw "Persistent Navigator fixture is missing: $persistentFixtureSource"
        }
        $persistentFixtureTarget = Join-Path $configNavigatorDir $persistentFixtureName
        Copy-Item -LiteralPath $persistentFixtureSource -Destination $persistentFixtureTarget -Force
        $staged += Get-Item $persistentFixtureTarget
    }
    Write-Host "      staged short-name persistent Navigator fixtures under /config/navigator" -ForegroundColor Yellow
}

$navigatorChromeAssets = [ordered]@{
    "nav-back.png"      = "assets\Images\NuoveXT\PNG\32\above_thearrow_10194.png"
    "nav-next.png"      = "assets\Images\NuoveXT\PNG\32\Next_arrow_10211.png"
    "reload.png"        = "assets\Images\NuoveXT\PNG\32\refresh_arrow_10190.png"
    "nav-home.png"      = "assets\Images\NuoveXT\PNG\32\gohome_action_ir_10235.png"
    "marks.png"         = "assets\Images\NuoveXT\PNG\32\markers_list_add_favorites_10275.png"
    "nav-add.png"       = "assets\Images\NuoveXT\PNG\32\edit_add_10261.png"
}
for ($frame = 0; $frame -lt 12; $frame++) {
    $navigatorChromeAssets[("surfer-{0:D2}.png" -f $frame)] =
        ("assets\Images\SurfThrobber\PNG\surfer_{0:D2}.png" -f $frame)
}
foreach ($asset in $navigatorChromeAssets.GetEnumerator()) {
    $source = Join-Path $RootDir $asset.Value
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
        Write-Host "      Navigator chrome asset missing; graceful fallback will be used: $($asset.Value)" -ForegroundColor DarkYellow
        continue
    }
    $target = Join-Path $configNavigatorDir $asset.Key
    Copy-Item -LiteralPath $source -Destination $target -Force
    $staged += Get-Item $target
}
if ($httpsPolicyToken) {
    $targetPolicy = Join-Path $configNavigatorDir "https-policy.txt"
    [System.IO.File]::WriteAllText($targetPolicy, $httpsPolicyToken, [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetPolicy
    $targetPolicyCompat = Join-Path $configNavigatorDir "HTTPSPOL.TXT"
    [System.IO.File]::WriteAllText($targetPolicyCompat, $httpsPolicyToken, [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetPolicyCompat
    Write-Host "      staged HTTPS policy config at /config/navigator/https-policy.txt ($httpsPolicyToken)" -ForegroundColor Yellow
}
if ($httpsFaultModeToken) {
    $targetFaultMode = Join-Path $configNavigatorDir "https-fault-mode.txt"
    [System.IO.File]::WriteAllText($targetFaultMode, $httpsFaultModeToken, [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetFaultMode
    $targetFaultModeCompat = Join-Path $configNavigatorDir "HTTPSFLT.TXT"
    [System.IO.File]::WriteAllText($targetFaultModeCompat, $httpsFaultModeToken, [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetFaultModeCompat
    Write-Host "      staged HTTPS smoke fault mode at /config/navigator/https-fault-mode.txt ($httpsFaultModeToken)" -ForegroundColor Yellow
}
if ($realPublicProbeEnabled) {
    $targetProbeUrl = Join-Path $configNavigatorDir "real-public-https-probe-url.txt"
    [System.IO.File]::WriteAllText($targetProbeUrl, $realPublicProbeTarget, [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetProbeUrl
    $targetProbeUrlCompat = Join-Path $configNavigatorDir "RPUBURL.TXT"
    [System.IO.File]::WriteAllText($targetProbeUrlCompat, $realPublicProbeTarget, [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetProbeUrlCompat
    Write-Host "      staged real public HTTPS probe target at /config/navigator/real-public-https-probe-url.txt ($realPublicProbeTarget)" -ForegroundColor Yellow
}
if ($realPublicProbeRequired) {
    $targetProbeRequire = Join-Path $configNavigatorDir "real-public-https-probe-required.txt"
    [System.IO.File]::WriteAllText($targetProbeRequire, "required", [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetProbeRequire
    $targetProbeRequireCompat = Join-Path $configNavigatorDir "RPUBRQ.TXT"
    [System.IO.File]::WriteAllText($targetProbeRequireCompat, "required", [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetProbeRequireCompat
    Write-Host "      staged real public HTTPS probe requirement at /config/navigator/real-public-https-probe-required.txt" -ForegroundColor Yellow
}
if ($realPublicProbeReviewedOverrideEnabled) {
    $targetReviewedOverride = Join-Path $configNavigatorDir "real-public-https-reviewed-override.txt"
    [System.IO.File]::WriteAllText($targetReviewedOverride, "enabled", [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetReviewedOverride
    $targetReviewedOverrideCompat = Join-Path $configNavigatorDir "RPUBROV.TXT"
    [System.IO.File]::WriteAllText($targetReviewedOverrideCompat, "enabled", [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetReviewedOverrideCompat
    Write-Host "      staged reviewed target override at /config/navigator/real-public-https-reviewed-override.txt" -ForegroundColor Yellow
}
if ($realPublicProbeCaBundleInfo) {
    $targetProbeCaSource = Join-Path $configNavigatorDir "real-public-https-ca-bundle-source.txt"
    [System.IO.File]::WriteAllText($targetProbeCaSource, $realPublicProbeCaBundleInfo.Path, [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetProbeCaSource
    $targetProbeCaSourceCompat = Join-Path $configNavigatorDir "RPUBCAS.TXT"
    [System.IO.File]::WriteAllText($targetProbeCaSourceCompat, $realPublicProbeCaBundleInfo.Path, [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetProbeCaSourceCompat

    $targetProbeCaBytes = Join-Path $configNavigatorDir "real-public-https-ca-bundle-bytes.txt"
    [System.IO.File]::WriteAllText($targetProbeCaBytes, $realPublicProbeCaBundleInfo.Bytes.ToString(), [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetProbeCaBytes
    $targetProbeCaBytesCompat = Join-Path $configNavigatorDir "RPUBCABY.TXT"
    [System.IO.File]::WriteAllText($targetProbeCaBytesCompat, $realPublicProbeCaBundleInfo.Bytes.ToString(), [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetProbeCaBytesCompat

    $targetProbeCaCerts = Join-Path $configNavigatorDir "real-public-https-ca-bundle-certs.txt"
    [System.IO.File]::WriteAllText($targetProbeCaCerts, $realPublicProbeCaBundleInfo.ParsedCertCount.ToString(), [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetProbeCaCerts
    $targetProbeCaCertsCompat = Join-Path $configNavigatorDir "RPUBCART.TXT"
    [System.IO.File]::WriteAllText($targetProbeCaCertsCompat, $realPublicProbeCaBundleInfo.ParsedCertCount.ToString(), [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetProbeCaCertsCompat

    Write-Host "      staged real public CA metadata at /config/navigator/real-public-https-ca-bundle-*.txt" -ForegroundColor Yellow
}
if (-not [string]::IsNullOrWhiteSpace($ImageViewerRuntimeSmokePath)) {
    $targetRuntimeSmokePath = Join-Path $configNavigatorDir "imageviewer-runtime-smoke-path.txt"
    [System.IO.File]::WriteAllText($targetRuntimeSmokePath, $ImageViewerRuntimeSmokePath, [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetRuntimeSmokePath
    $targetRuntimeSmokePathCompat = Join-Path $configNavigatorDir "IMGRTPTH.TXT"
    [System.IO.File]::WriteAllText($targetRuntimeSmokePathCompat, $ImageViewerRuntimeSmokePath, [System.Text.Encoding]::ASCII)
    $staged += Get-Item $targetRuntimeSmokePathCompat
    Write-Host "      staged Image Viewer runtime smoke path at /config/navigator/imageviewer-runtime-smoke-path.txt ($ImageViewerRuntimeSmokePath)" -ForegroundColor Yellow
}

foreach ($name in $WallpaperNames) {
    $fullSource = Join-Path $InputDir "$name.png"
    if (-not (Test-Path $fullSource)) {
        throw "Missing expected wallpaper asset: $fullSource"
    }
    $thumbSource = Join-Path $InputDir "${name}_thumb.png"
    $hasDedicatedThumb = Test-Path $thumbSource
    if (-not $hasDedicatedThumb) {
        $thumbSource = $fullSource
    }

    foreach ($suffix in @("", "_thumb")) {
        $pngName = "$name$suffix.png"
        $source = if ($suffix -eq "_thumb") { $thumbSource } else { $fullSource }
        $targetPng = Join-Path $wallpaperDir $pngName
        if ($suffix -eq "_thumb" -and -not $hasDedicatedThumb) {
            Write-ResizedPngFile $source $targetPng -MaxWidth 160 -MaxHeight 120
        } else {
            Copy-Item $source $targetPng -Force
        }
        $staged += Get-Item $targetPng

        $aliases = $BareMetalAliases[$name]
        if (-not $aliases) {
            throw "Missing 8.3 bare-metal alias for wallpaper: $name"
        }
        $gximgName = if ($suffix -eq "_thumb") { $aliases.Thumb } else { $aliases.Full }
        $targetGximg = Join-Path $wallpaperDir $gximgName
        if ($suffix -eq "_thumb") {
            if ($hasDedicatedThumb) {
                Write-GximgFile $source $targetGximg
            } else {
                Write-GximgFile $source $targetGximg -MaxWidth 160 -MaxHeight 120
            }
        } else {
            Write-GximgFile $source $targetGximg -MaxWidth 800 -MaxHeight 600
        }
        $staged += Get-Item $targetGximg
    }
}

# Deterministic large PNG fixture for the bare-metal Image Viewer smoke.
# Keep it above the old 512 KiB cap, but base it on a known-good PNG and pad it
# with harmless metadata so the bare-metal decoder sees the same image content.
$largeSmokeFixtureSource = Join-Path $RootDir "assets\Images\BlueVelvet\16\image.png"
if (-not (Test-Path -LiteralPath $largeSmokeFixtureSource -PathType Leaf)) {
    throw "Missing expected large Image Viewer smoke PNG fixture source: $largeSmokeFixtureSource"
}
$largeSmokeFixtureTarget = Join-Path $wallpaperDir "arrowbgx.png"
New-PngSmokeFixtureWithPadding -SourcePath $largeSmokeFixtureSource -TargetPath $largeSmokeFixtureTarget -PaddingBytes 700KB
$staged += Get-Item $largeSmokeFixtureTarget
Write-Host "      staged large Image Viewer smoke PNG fixture at /system/wall/arrowbgx.png (padded valid PNG)" -ForegroundColor Yellow

$imageViewerSmokeFixtureSource = Join-Path $RootDir "assets\Images\BlueVelvet\16\image.png"
if (-not (Test-Path -LiteralPath $imageViewerSmokeFixtureSource -PathType Leaf)) {
    throw "Missing expected Image Viewer smoke PNG fixture source: $imageViewerSmokeFixtureSource"
}
# Keep the runtime smoke on a short 8.3-style PNG path so the bare-metal VFS sees it consistently.
$imageViewerSmokeFixtureTarget = Join-Path $wallpaperDir "ivsmoke.png"
Copy-Item -LiteralPath $imageViewerSmokeFixtureSource -Destination $imageViewerSmokeFixtureTarget -Force
$staged += Get-Item $imageViewerSmokeFixtureTarget
Write-Host "      staged Image Viewer smoke PNG fixture at /system/wall/ivsmoke.png" -ForegroundColor Yellow

$totalBytes = ($staged | Measure-Object -Property Length -Sum).Sum
$minimumMB = [Math]::Ceiling(($totalBytes + (4MB)) / 1MB)
if ($ImageSizeMB -lt $minimumMB) {
    Write-Host "      Requested image size ${ImageSizeMB}MB is too small; using ${minimumMB}MB" -ForegroundColor Yellow
    $ImageSizeMB = [int]$minimumMB
}

Write-Host "      Building wallpaper runtime filesystem: $OutputImage" -ForegroundColor Cyan
Write-Fat32Image $OutputImage $wallpaperDir ($staged | Sort-Object Name) $ImageSizeMB -SmokeCaFixture:$SmokeCaFixture
if (-not $stagedRootCaBundle -and $null -ne $TrackedOutputRootCaBundleBytes) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $TrackedOutputRootCaBundlePath) | Out-Null
    [System.IO.File]::WriteAllBytes($TrackedOutputRootCaBundlePath, $TrackedOutputRootCaBundleBytes)
    Write-Host "      restored tracked output-only /certs/ca-bundle.pem after image generation" -ForegroundColor DarkGray
}
if (-not $stagedRootCaBundle -and $null -ne $TrackedOutputRootCaManifestCompatBytes) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $TrackedOutputRootCaManifestCompatPath) | Out-Null
    [System.IO.File]::WriteAllBytes($TrackedOutputRootCaManifestCompatPath, $TrackedOutputRootCaManifestCompatBytes)
    Write-Host "      restored tracked output-only /certs/CABUNDLE.MAN after image generation" -ForegroundColor DarkGray
}
Write-Host "      Wallpaper runtime filesystem ready at /system/wall/" -ForegroundColor Green
