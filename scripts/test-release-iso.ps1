[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$IsoPath,
    [string]$ManifestPath
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$iso = (Resolve-Path -LiteralPath $IsoPath).Path
if ([string]::IsNullOrWhiteSpace($ManifestPath)) {
    $ManifestPath = Join-Path ([IO.Path]::GetDirectoryName($iso)) ([IO.Path]::GetFileNameWithoutExtension($iso) + '.manifest.json')
}
$python = Join-Path $root 'out\release-tools\venv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $python -PathType Leaf)) {
    $python = (Get-Command python.exe -CommandType Application -ErrorAction Stop).Source
}
# This entry point is static only. Guest qualification has a separate QAC runner.
& $python (Join-Path $root 'tools\input3d_verify_release.py') --iso $iso --manifest $ManifestPath
if ($LASTEXITCODE -ne 0) { throw 'Static release verification failed' }
