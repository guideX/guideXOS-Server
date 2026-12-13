[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$sampleRoot = Join-Path $repoRoot 'sdk\samples\schedulerpreemptionpilot'
$cmakeFile = Join-Path $sampleRoot 'CMakeLists.txt'
$cmakeText = Get-Content -LiteralPath $cmakeFile -Raw

function Assert-True {
    param([string]$Name, [bool]$Condition)
    if (-not $Condition) { throw "FAIL $Name" }
    Write-Host "PASS $Name"
}

$picFlagCount = [regex]::Matches($cmakeText, '(?m)(?:^|\s)-fPIC(?:\s|$)').Count
Assert-True 'both pilot compiler branches enable position independent code' ($picFlagCount -ge 2)
Assert-True 'pilot compiler configuration does not disable position independent code' ($cmakeText -notmatch '(?i)-fno-pic|-fno-pie')

$cmake = Get-Command cmake.exe -ErrorAction Stop
$ninja = Get-Command ninja.exe -ErrorAction Stop
$llvmBin = 'C:\Program Files\LLVM\bin'
$clang = Join-Path $llvmBin 'clang.exe'
$clangxx = Join-Path $llvmBin 'clang++.exe'
$lld = Join-Path $llvmBin 'ld.lld.exe'
$objdump = Join-Path $llvmBin 'llvm-objdump.exe'
foreach ($tool in @($clang, $clangxx, $lld, $objdump)) {
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) { throw "Required LLVM tool missing: $tool" }
}
if (-not $ninja.Source) { throw 'Ninja was not resolved.' }

$runId = [Guid]::NewGuid().ToString('N')
$buildRoot = Join-Path $repoRoot "out\validation\scheduler-preemption-pilot-pic-contract\build-$runId"
$stageRoot = Join-Path $repoRoot "out\validation\scheduler-preemption-pilot-pic-contract\stage-$runId"
New-Item -ItemType Directory -Force -Path $buildRoot, $stageRoot | Out-Null

$configureArgs = @(
    '-S', $sampleRoot,
    '-B', $buildRoot,
    '-G', 'Ninja',
    "-DCMAKE_MAKE_PROGRAM=$($ninja.Source)",
    "-DCMAKE_CXX_COMPILER=$clangxx",
    '-DCMAKE_CXX_COMPILER_TARGET=x86_64-unknown-elf',
    "-DCMAKE_ASM_COMPILER=$clang",
    '-DCMAKE_ASM_COMPILER_TARGET=x86_64-unknown-elf',
    '-DGUIDEXOS_SAMPLE_ARCH=amd64',
    "-DGUIDEXOS_APP_OUTPUT_DIR=$stageRoot",
    '-DSECURITY3G_PILOT_PASSES=32',
    '-DSECURITY3G_RFLAGS_PROBE_ITERATIONS=50000000'
)
Write-Host 'Configuring the isolated Native ELF pilot regression build.'
& $cmake.Source @configureArgs
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed with exit code $LASTEXITCODE." }
& $cmake.Source --build $buildRoot --target schedulerpreemptionpilot.elf
if ($LASTEXITCODE -ne 0) { throw "Pilot build failed with exit code $LASTEXITCODE." }

$elfPath = Join-Path $stageRoot 'bin\amd64\schedulerpreemptionpilot.elf'
if (-not (Test-Path -LiteralPath $elfPath -PathType Leaf)) { throw "Pilot ELF was not produced: $elfPath" }
$disassembly = (& $objdump -d -C --x86-asm-syntax=intel $elfPath 2>&1 | Out-String)
if ($LASTEXITCODE -ne 0) { throw "llvm-objdump failed with exit code $LASTEXITCODE." }
$disassemblyLines = $disassembly -split "`r?`n"
$digitReferences = @($disassemblyLines | Where-Object { $_ -match 'digits' })
$ripRelativeDigitReferences = @($digitReferences | Where-Object { $_ -match '\[(?:rip|eip)\s*[+-]' })
$absoluteImageDataReferences = @($disassemblyLines | Where-Object {
    $_ -match '\[[^\]]*0x2[0-9a-f]{5,}[^\]]*\]'
})

Assert-True 'built pilot contains a RIP-relative reference to its static hex digit table' ($ripRelativeDigitReferences.Count -ge 1)
Assert-True 'built pilot has no absolute image-address memory operand' ($absoluteImageDataReferences.Count -eq 0)

$hash = (Get-FileHash -LiteralPath $elfPath -Algorithm SHA256).Hash.ToLowerInvariant()
Write-Host "PIC relocation contract PASS. ELF SHA-256: $hash"
Write-Host "Disassembly: $objdump -d -C --x86-asm-syntax=intel `"$elfPath`""
