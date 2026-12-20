param([Parameter(Mandatory=$true)][string]$BuildDir)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$fixtures = Join-Path $root 'tests/fixtures/navhttps23'
$mbed = Join-Path $root 'third_party/mbedtls'
if (Test-Path -LiteralPath $BuildDir) { throw 'Use a new isolated NAVHTTPS23 build directory.' }
& python -B (Join-Path $root 'tools/build_output_guard.py') --build $BuildDir
if ($LASTEXITCODE -ne 0) { throw 'Invalid build directory.' }
$revision = (& git -C $mbed rev-parse HEAD).Trim()
if ($revision -ne '0fe989b6b514192783c469039edd325fd0989806') { throw 'Unexpected Mbed TLS revision.' }
$manifest = Get-Content (Join-Path $fixtures 'manifest.json') -Raw | ConvertFrom-Json
foreach ($entry in $manifest.fixtures.PSObject.Properties) {
    if ((Get-FileHash -LiteralPath (Join-Path $fixtures $entry.Name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $entry.Value.sha256) {
        throw "Fixture hash mismatch: $($entry.Name)"
    }
}
$times = & python -B -c 'import sys; from datetime import datetime,timezone,timedelta; from cryptography import x509; from pathlib import Path; c=x509.load_pem_x509_certificate(Path(sys.argv[1]).read_bytes()); print(int(datetime(2026,11,19,12,tzinfo=timezone.utc).timestamp()),int((c.not_valid_before_utc-timedelta(seconds=1)).timestamp()))' (Join-Path $fixtures 'valid_leaf.pem')
if ($LASTEXITCODE -ne 0) { throw 'Could not derive fixture times.' }
$valid, $future = $times.Split(' ')
& cmake -S (Join-Path $root 'tests/navhttps23') -B $BuildDir -G Ninja "-DGUIDEXOS_REPO_ROOT=$root" "-DMBEDTLS_ROOT=$mbed"
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
& cmake --build $BuildDir --target navhttps23_mbedtls_verifier --parallel 6
if ($LASTEXITCODE -ne 0) { throw 'Verifier build failed.' }
$arguments = @('valid_g5_chain.pem','expired_g5_chain.pem','alternate_global_g3_chain.pem',
    'alternate_candidate_only_chain.pem','g5_root.pem','global_root_g3.pem') | ForEach-Object { Join-Path $fixtures $_ }
$arguments += Join-Path $root 'tests/fixtures/navhttps18/isrg-root-x1.pem'
$arguments += Join-Path $fixtures 'tampered_leaf_chain.pem'
$arguments += Join-Path $fixtures 'tampered_issuing_ca_chain.pem'
$arguments += @($valid, $future)
$output = @(& (Join-Path $BuildDir 'navhttps23_mbedtls_verifier.exe') @arguments 2>&1)
$code = $LASTEXITCODE
$output | Write-Output
if ($code -ne 0 -or @($output | Where-Object { $_ -match '^MBEDTLS_CASE name=' }).Count -ne 11 -or
    -not ($output -contains 'NAVHTTPS23_MBEDTLS_RESULT: PASS')) { throw 'NAVHTTPS23 verifier failed.' }
Write-Output 'NAVHTTPS23_MBEDTLS_RESULT: PASS cases=11'
