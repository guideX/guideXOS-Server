param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force $out | Out-Null
Push-Location $root
try {
    & python tests/fixtures/s22r37/build.py $out
    if ($LASTEXITCODE -ne 0) { throw 'ELF build failed' }
    $test = Join-Path $out 'protected-elf-contract-test.exe'
    & g++ -std=c++14 -Wall -Wextra -Werror tests/protected_elf_contract_test.cpp -o $test
    if ($LASTEXITCODE -ne 0) { throw 'Parser test compilation failed' }
    & $test (Join-Path $out 'APP.ELF')
    if ($LASTEXITCODE -ne 0) { throw 'Parser test failed' }
    & (Join-Path $PSScriptRoot 'test-amd64-memory-foundation.ps1') -OutputDirectory (Join-Path $out 'memory') -ProtectedElf (Join-Path $out 'APP.ELF')
} finally { Pop-Location }
