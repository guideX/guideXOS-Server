param([Parameter(Mandatory)][string]$EvidenceDirectory)
$ErrorActionPreference = 'Stop'
$root = Join-Path $EvidenceDirectory ('fixture-test-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $root | Out-Null
$path = Join-Path $root 'disposable-test.img'
[IO.File]::WriteAllBytes($path, [byte[]](1, 2, 3, 4))
$manifestPath = Join-Path $root 'manifest.json'
$manifest = @{ purpose = 'NDB-DURABILITY2-disposable'; path = $path; length = 4; sha256 = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash }
$verify = Join-Path $PSScriptRoot '../scripts/verify-ndb-disposable-fixture.ps1'
function Save-TestManifest { $manifest | ConvertTo-Json | Set-Content -LiteralPath $manifestPath }
Save-TestManifest
& $verify -FixtureRoot $root -ManifestPath $manifestPath | ConvertTo-Json -Compress
foreach ($case in @('hash', 'length', 'purpose', 'outside')) {
    $original = $manifest.Clone()
    switch ($case) {
        hash { $manifest.sha256 = '0' * 64 }
        length { $manifest.length = 5 }
        purpose { $manifest.purpose = 'other' }
        outside { $manifest.path = Join-Path $EvidenceDirectory 'outside.img' }
    }
    Save-TestManifest
    $rejected = $false
    try { & $verify -FixtureRoot $root -ManifestPath $manifestPath | Out-Null }
    catch { $rejected = $true }
    if (-not $rejected) { throw "Expected rejection for $case" }
    "PASS rejected $case"
    $manifest = $original
}
Save-TestManifest
"PASS fixture verification; artifacts=$root"
