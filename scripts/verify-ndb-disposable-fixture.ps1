param(
    [Parameter(Mandatory)][string]$FixtureRoot,
    [Parameter(Mandatory)][string]$ManifestPath
)
$ErrorActionPreference = 'Stop'
$manifest = Get-Content -LiteralPath $ManifestPath -Raw | ConvertFrom-Json
if ($manifest.purpose -ne 'NDB-DURABILITY2-disposable' -or
    $manifest.sha256 -notmatch '^[0-9a-fA-F]{64}$' -or
    $manifest.length -le 0) { throw 'Invalid fixture manifest' }
if (-not [IO.Path]::IsPathRooted($FixtureRoot) -or
    -not [IO.Path]::IsPathRooted($manifest.path) -or
    $manifest.path.StartsWith('\\') -or $FixtureRoot.StartsWith('\\')) {
    throw 'Local absolute paths required'
}
$root = [IO.Path]::GetFullPath($FixtureRoot).TrimEnd('\')
$path = [IO.Path]::GetFullPath($manifest.path)
if (-not $path.StartsWith($root + '\', [StringComparison]::OrdinalIgnoreCase) -or
    [IO.Path]::GetExtension($path) -ne '.img') { throw 'Fixture outside root or not an image file' }
# Reject junctions and symlinks anywhere in the resolved path.
$item = Get-Item -LiteralPath $path -Force
if ($item.PSIsContainer) { throw 'Fixture must be a regular file' }
while ($null -ne $item) {
    if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        throw 'Reparse points are not permitted'
    }
    if ($item -is [IO.FileInfo]) { $item = $item.Directory } else { $item = $item.Parent }
}
$stream = [IO.File]::Open($path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
try {
    if ($stream.Length -ne $manifest.length) { throw 'Fixture length mismatch' }
    $hash = [Security.Cryptography.SHA256]::Create()
    try { $actual = [BitConverter]::ToString($hash.ComputeHash($stream)).Replace('-', '') }
    finally { $hash.Dispose() }
    if ($actual -ne $manifest.sha256) { throw 'Fixture hash mismatch' }
    [pscustomobject]@{ path = $path; length = $stream.Length; sha256 = $actual; purpose = $manifest.purpose }
} finally { $stream.Dispose() }
