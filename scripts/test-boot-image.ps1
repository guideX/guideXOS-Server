param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    # The pinned Mbed TLS tree (scripts/bootstrap-mbedtls.ps1).
    [string]$MbedTlsRoot = (Join-Path $PSScriptRoot '..\third_party\mbedtls'),
    [switch]$NoMutations
)

# CPU7D6: the bootloader's kernel.elf and ramdisk.img check.
#  1. tests/boot_image_test.cpp: boot_image.cpp, elf.cpp and boot_sha256.c over
#     fake UEFI services;
#  2. record writer and seal checks (boot-image-seal.psm1);
#  3. the real bootloader, built by MSBuild in a copy, with and without a record;
#  4. wiring checks for efi_main and for the scripts that stage boot media;
#  5. mutations, each of which must fail a check.
# Needs PowerShell 7, g++ and Visual Studio.

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null
$compiler = (Get-Command g++ -ErrorAction Stop).Source
$crypto = Join-Path (Resolve-Path -LiteralPath $MbedTlsRoot).ProviderPath 'tf-psa-crypto'
$loaderRoot = Join-Path $repoRoot 'guideXOSBootLoader'
$sealModule = Join-Path $PSScriptRoot 'boot-image-seal.psm1'
Import-Module $sealModule -Force

$script:checks = 0; $script:failures = 0
function Check([bool]$Ok, [string]$What) { ++$script:checks; if (!$Ok) { ++$script:failures; Write-Output "FAIL $What" } }
function Check-Throws([scriptblock]$Block, [string]$Pattern, [string]$What) {
    $message = ''
    try { & $Block | Out-Null } catch { $message = $_.Exception.Message }
    Check ($message -match $Pattern) "$What (got: '$message')"
}
function Read-Text([string]$Relative) { return ([IO.File]::ReadAllText((Join-Path $repoRoot $Relative))) -replace "`r`n", "`n" }

# Boot files for the record and build checks.
$esp = Join-Path $outputPath 'esp'
New-Item -ItemType Directory -Path $esp -Force | Out-Null
$kernelPath = Join-Path $esp 'kernel.elf'; $ramdiskPath = Join-Path $esp 'ramdisk.img'
[IO.File]::WriteAllBytes($kernelPath, [byte[]](1..200))
[IO.File]::WriteAllBytes($ramdiskPath, [byte[]](1..100 + 1..100 + 1..100))

# 3 (started first, it is the slowest): MSBuild works in a copy, so the
# checkout's own bootloader output stays as it is.
$msbuildCopy = Join-Path $outputPath ('msbuild-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path (Join-Path $msbuildCopy 'third_party') -Force | Out-Null
Copy-Item (Join-Path $repoRoot 'Directory.Build.*') $msbuildCopy
Copy-Item $loaderRoot $msbuildCopy -Recurse -Exclude 'x64', 'guideXOS.*'
New-Item -ItemType Junction -Path (Join-Path $msbuildCopy 'third_party\mbedtls') -Target (Split-Path -Parent $crypto) | Out-Null
$buildJob = Start-Job -ArgumentList $sealModule, $msbuildCopy, $esp {
    param($Module, $Root, $Esp)
    $ErrorActionPreference = 'Stop'
    Import-Module $Module
    $empty = Build-GuidexosBootloader -RepositoryRoot $Root 6>$null
    Copy-Item $empty (Join-Path $Root 'unsealed.efi')
    Invoke-BootImageSeal -EspDirectory $Esp -RepositoryRoot $Root -RecordDirectory (Join-Path $Root 'record') 6>$null
}

# 1. Hosted test over the production sources.
$testObject = Join-Path $outputPath 'boot_image_test.o'
$shaObject = Join-Path $outputPath 'boot_sha256.o'
& $compiler -std=c++14 -O1 -Wall -Wextra -iquote $repoRoot -I $loaderRoot -c (Join-Path $repoRoot 'tests\boot_image_test.cpp') -o $testObject
if ($LASTEXITCODE -ne 0) { throw 'boot_image_test.cpp failed to compile' }
& $compiler -x c -O2 -Wall -I $loaderRoot -I "$crypto\drivers\builtin\src" -I "$crypto\core" -I "$crypto\include" -I "$crypto\drivers\builtin\include" `
    -c (Join-Path $loaderRoot 'boot_sha256.c') -o $shaObject
if ($LASTEXITCODE -ne 0) { throw 'boot_sha256.c failed to compile' }

function Invoke-BootImageTest([string]$BootImageText, [string]$ElfText, [string]$Tag) {
    $dir = Join-Path $outputPath $Tag
    New-Item -ItemType Directory -Path $dir -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $dir 'boot_image.cpp'), $BootImageText)
    [IO.File]::WriteAllText((Join-Path $dir 'elf.cpp'), $ElfText)
    $exe = Join-Path $dir 'boot_image_test.exe'
    $cc = @(& $compiler -static -std=c++14 -O1 -Wall -Wextra -I $loaderRoot (Join-Path $dir 'boot_image.cpp') (Join-Path $dir 'elf.cpp') `
        (Join-Path $loaderRoot 'boot_image_record.cpp') $testObject $shaObject -o $exe 2>&1 | ForEach-Object { "$_" })
    if ($LASTEXITCODE -ne 0) { return [pscustomobject]@{ Compiled = $false; Exit = -1; Output = $cc } }
    $out = @(& $exe 2>&1 | ForEach-Object { "$_" })
    return [pscustomobject]@{ Compiled = $true; Exit = $LASTEXITCODE; Output = $out }
}
$bootImage = Read-Text 'guideXOSBootLoader\boot_image.cpp'
$elf = Read-Text 'guideXOSBootLoader\elf.cpp'
$run = Invoke-BootImageTest $bootImage $elf 'production'
$run.Output | Select-Object -Last 25 | ForEach-Object { Write-Output $_ }
Check ($run.Compiled -and $run.Exit -eq 0) 'production boot image test'
if (!$run.Compiled -or $run.Exit -ne 0) { throw 'the production boot image code fails its test; mutations were not run' }

# 2. Record writer.
$record = ConvertTo-BootImageRecord -KernelPath $kernelPath -RamdiskPath $ramdiskPath
$hex = ([BitConverter]::ToString($record) -replace '-').ToLowerInvariant()
$expected = '47584f532d424f4f542d494d41474500' + '01000000' + '01000000' +
    'c800000000000000' + (Get-FileHash $kernelPath).Hash.ToLowerInvariant() +
    '2c01000000000000' + (Get-FileHash $ramdiskPath).Hash.ToLowerInvariant() + ('00' * 24)
Check ($hex -eq $expected) 'record layout'
$recordFile = Write-BootImageRecord -Record $record -OutputDirectory (Join-Path $outputPath 'record')
$dump = Join-Path $outputPath 'dump.cpp'
Set-Content $dump '#include <cstdio>
#include "boot_image.h"
#include "Protocol/LoadedImage.h"
#include "Protocol/SimpleFileSystem.h"
EFI_GUID gEfiLoadedImageProtocolGuid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
EFI_GUID gEfiSimpleFileSystemProtocolGuid = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
int main(int, char** v) { FILE* f = std::fopen(v[1], "wb"); std::fwrite(&guideXOS::boot_image::g_bootImageRecord, 128, 1, f); std::fclose(f);
  return (int)guideXOS::boot_image::CheckRecord(guideXOS::boot_image::g_bootImageRecord); }'
$dumpExe = Join-Path $outputPath 'dump.exe'
& $compiler -static -std=c++14 -Wall -Wextra -DGXOS_BOOT_IMAGE_RECORD -I (Join-Path $outputPath 'record') -I $loaderRoot $dump `
    (Join-Path $loaderRoot 'boot_image_record.cpp') (Join-Path $outputPath 'production\boot_image.cpp') $shaObject -o $dumpExe
if ($LASTEXITCODE -ne 0) { throw 'the generated record failed to compile' }
& $dumpExe (Join-Path $outputPath 'dump.bin')
Check ($LASTEXITCODE -eq 0) 'the bootloader accepts the generated record'
Check ((Get-FileHash (Join-Path $outputPath 'dump.bin')).Hash -eq (Get-FileHash $recordFile).Hash) 'the compiled record equals the generated record'
$emptyFile = Join-Path $outputPath 'empty.bin'; [IO.File]::WriteAllBytes($emptyFile, [byte[]]@())
$hugeFile = Join-Path $outputPath 'huge.bin'
$stream = [IO.File]::Create($hugeFile); $stream.SetLength(64MB + 1); $stream.Dispose()
Check-Throws { ConvertTo-BootImageRecord -KernelPath $emptyFile -RamdiskPath $ramdiskPath } 'kernel.elf is 0 bytes' 'empty kernel'
Check-Throws { ConvertTo-BootImageRecord -KernelPath $hugeFile -RamdiskPath $ramdiskPath } 'kernel.elf is 67108865 bytes' 'kernel above the limit'
Check-Throws { ConvertTo-BootImageRecord -KernelPath $kernelPath -RamdiskPath (Join-Path $esp 'nowhere') } 'ramdisk.img is missing' 'missing ramdisk'
$header = Read-Text 'guideXOSBootLoader\boot_image.h'
Check ($header.Contains('kMaxKernelBytes = 64ull * 1024u * 1024u;') -and $header.Contains('kMaxRamdiskBytes = 1024ull * 1024u * 1024u;')) 'size limits agree with the script'

# 3. The MSVC bootloader.
$seal = $buildJob | Receive-Job -Wait -AutoRemoveJob
$sealed = $seal.BootloaderPath
Assert-BootImageSealed -EspDirectory $esp
Check $true 'a sealed ESP passes'
Check-Throws { Assert-BootImageRecordEmbedded -BootloaderPath (Join-Path $msbuildCopy 'unsealed.efi') -Record $record } 'does not match' 'bootloader built without a record'
Check-Throws { Assert-BootImageRecordEmbedded -BootloaderPath $kernelPath -Record $record } 'No boot image record' 'file without a record'
$twice = Join-Path $outputPath 'twice.efi'
[IO.File]::WriteAllBytes($twice, [byte[]]([IO.File]::ReadAllBytes($sealed) + $record))
Check-Throws { Assert-BootImageRecordEmbedded -BootloaderPath $twice -Record $record } 'More than one' 'bootloader with two records'
foreach ($path in @($kernelPath, $ramdiskPath)) {
    $original = [IO.File]::ReadAllBytes($path); $changed = [byte[]]$original.Clone(); $changed[50] = $changed[50] -bxor 1
    [IO.File]::WriteAllBytes($path, $changed)
    Check-Throws { Assert-BootImageSealed -EspDirectory $esp } 'does not match' "changed $(Split-Path -Leaf $path)"
    [IO.File]::WriteAllBytes($path, $original)
}

# 4. Wiring.
function Test-Wiring([string]$Main) {
    $problems = @()
    $order = @(
        'boot_image::CheckRecord(bootRecord);',
        'if (bootReason != boot_image::Reason::None) RefuseBoot("boot-record"',
        'ImageHandle, SystemTable, (const CHAR16*)L"kernel.elf", bootRecord.kernel, &kernelImage);',
        'if (bootReason != boot_image::Reason::None) RefuseBoot("kernel.elf"',
        'LoadElf(SystemTable, (const UINT8*)(UINTN)kernelImage, bootRecord.kernel.bytes,',
        'if (EFI_ERROR(status)) RefuseBoot("kernel.elf"',
        'FreeVerified(SystemTable, kernelImage',
        'ImageHandle, SystemTable, (const CHAR16*)L"ramdisk.img", bootRecord.ramdisk, &ramdiskPhys);',
        'if (bootReason != boot_image::Reason::None) RefuseBoot("ramdisk.img"',
        'v1BootInfo->RamdiskBase = ramdiskPhys;',
        'EFI_STATUS statusExit = ExitBootServicesWithMemoryMapInBuffer(',
        'BootHandoffTrampoline((void*)(UINTN)entryVirt')
    $at = $Main.IndexOf('EFI_STATUS efi_main(')
    foreach ($anchor in $order) {
        $next = $Main.IndexOf($anchor, $at)
        if ($next -lt 0) { $problems += "efi_main: missing or out of order: $anchor" } else { $at = $next }
    }
    if ($Main -match 'OpenVolume|->Open\(|->Read\(|SetPosition|EFI_FILE_PROTOCOL') { $problems += 'main.cpp reads files itself' }
    $refuse = [regex]::Match($Main, '(?s)__declspec\(noreturn\) void RefuseBoot\(.*?\n\}\n').Value
    if ($refuse -notmatch '_disable\(\);\n    for \(;;\) __halt\(\);\n\}') { $problems += 'RefuseBoot does not end in a halt' }
    if (!$refuse.Contains('failed its boot check (%s).\n", file, wideName);') -or !$refuse.Contains('SerialPrint(name);')) { $problems += 'RefuseBoot does not show the reason on screen and serial' }
    if ($refuse -match '\breturn\b') { $problems += 'RefuseBoot can return' }
    return $problems
}
$main = Read-Text 'guideXOSBootLoader\main.cpp'
$wiring = @(Test-Wiring $main)
$wiring | ForEach-Object { Write-Output "  $_" }
Check ($wiring.Count -eq 0) 'efi_main wiring'
Check ($elf -notmatch 'EFI_FILE_PROTOCOL|->Read\(|SetPosition') 'LoadElf never reads the file'
$build = Read-Text 'build.ps1'
$sealAt = $build.IndexOf('Invoke-BootImageSeal'); $ramdiskAt = $build.IndexOf("`nBuild-WallpaperRuntimeImage`n")
Check ($build.IndexOf('Copy-Item $KernelBin $TargetKernel') -lt $ramdiskAt -and $ramdiskAt -gt 0 -and $ramdiskAt -lt $sealAt -and
    $sealAt -lt $build.IndexOf('$requiredBuildStages = @(')) 'build.ps1 seals after the kernel and ramdisk are staged'
Check ($build.Substring($sealAt) -notmatch 'Copy-Item|Build-WallpaperRuntimeImage') 'build.ps1 stages nothing after the seal'
Check ([regex]::Matches($build, 'BOOTX64\.EFI').Count -gt 0 -and $build -notmatch 'MSBuild\.exe') 'build.ps1 has one way to build the bootloader'
foreach ($script in @('build-uefi.ps1', 'tools\validate_baremetal_pacman.ps1', 'scripts\run-qemu-mc7-gameplay-proof.ps1',
        'scripts\smoke-system-service-bridge.ps1', 'scripts\smoke-navigator-kernel.ps1')) {
    Check ((Read-Text $script) -match 'Invoke-BootImageSeal|seal-boot-image\.ps1') "$script seals the media it changes"
}

# 5. Mutations.
if (!$NoMutations) {
    $mutations = @(
        @('boot', 'hash-ignored', '} else if (!SameBytes(digest, expected.sha256, sizeof(digest))) {', '} else if (false) {'),
        @('boot', 'hash-compare-short', '!SameBytes(digest, expected.sha256, sizeof(digest))', '!SameBytes(digest, expected.sha256, 31)'),
        @('boot', 'hash-compare-last-only', 'difference = (uint8_t)(difference | (a[i] ^ b[i]));', 'difference = (uint8_t)(a[i] ^ b[i]);'),
        @('boot', 'hash-part-of-file', 'gxos_boot_sha256(bytes, expected.bytes, digest)', 'gxos_boot_sha256(bytes, expected.bytes - 1, digest)'),
        @('boot', 'size-ignored', 'if (!FileSizeIs(file, expected.bytes)) return Reason::SizeMismatch;', ''),
        @('boot', 'size-error-ignored', 'if (EFI_ERROR(status) || size < 16u) return false;', 'if (EFI_ERROR(status) || size < 16u) return true;'),
        @('boot', 'read-error-ignored', 'if (EFI_ERROR(file->Read(file, &count, destination + done))) return false;', 'file->Read(file, &count, destination + done);'),
        @('boot', 'read-result-ignored', 'if (!ReadExactly(file, bytes, expected.bytes)) {', 'if (ReadExactly(file, bytes, expected.bytes), false) {'),
        @('boot', 'overreport-accepted', 'if (count == 0 || count > requested) return false;', 'if (count == 0) return false;'),
        @('boot', 'short-read-stops', '    while (done < bytes) {', '    for (int once = 0; once < 1; ++once) {'),
        @('boot', 'seek-ignored', 'if (EFI_ERROR(file->SetPosition(file, 0))) return false;', 'file->SetPosition(file, 0);'),
        @('boot', 'read-again-after-hash', '    *outBase = base;', '    ReadExactly(file, bytes, expected.bytes); *outBase = base;'),
        @('boot', 'refusal-returns-buffer', '        FreeVerified(systemTable, base, expected.bytes);', '        *outBase = base;'),
        @('boot', 'unsealed-accepted', 'if (record.sealed == 0) return Reason::RecordMissing;', 'if (record.sealed == 0) return Reason::None;'),
        @('boot', 'version-ignored', ' || record.version != kRecordVersion) {', ') {'),
        @('boot', 'magic-ignored', '!SameBytes(record.magic, magic, sizeof(magic)) ||', ''),
        @('boot', 'zero-hash-accepted', 'AllZero(record.kernel.sha256, 32) || AllZero(record.ramdisk.sha256, 32) ||', ''),
        @('boot', 'kernel-limit-ignored', ' || record.kernel.bytes > kMaxKernelBytes', ''),
        @('boot', 'ramdisk-limit-ignored', ' || record.ramdisk.bytes > kMaxRamdiskBytes', ''),
        @('boot', 'reserved-ignored', " ||`n        !AllZero(record.reserved, sizeof(record.reserved))) {", ') {'),
        @('boot', 'volume-error-ignored', '    if (EFI_ERROR(status) || !root) return Reason::VolumeUnavailable;', '    if (EFI_ERROR(status) || !root) return Reason::FileMissing;'),
        @('elf', 'machine-ignored', 'if (ehdr.e_machine != ELF_MACHINE_X86_64) {', 'if (false) {'),
        @('elf', 'header-size-ignored', 'if (!Image || ImageBytes < sizeof(ehdr)) {', 'if (!Image) {'),
        @('elf', 'phdr-bounds-ignored', 'if (ehdr.e_phoff > ImageBytes || phTableSize > ImageBytes - ehdr.e_phoff) {', 'if (ehdr.e_phoff > ImageBytes) {'),
        @('elf', 'phdr-offset-ignored', 'if (ehdr.e_phoff > ImageBytes || phTableSize > ImageBytes - ehdr.e_phoff) {', 'if (ehdr.e_phoff + phTableSize > ImageBytes) {'),
        @('elf', 'segment-end-ignored', "            ph->p_offset > ImageBytes ||`n            ph->p_filesz > ImageBytes - ph->p_offset) {", '            ph->p_offset > ImageBytes) {'),
        @('elf', 'segment-end-overflows', "            ph->p_offset > ImageBytes ||`n            ph->p_filesz > ImageBytes - ph->p_offset) {", '            ph->p_offset + ph->p_filesz > ImageBytes) {'),
        @('elf', 'entry-ignored', '    if (!entryValid) {', '    if (false) {'),
        @('elf', 'entry-at-end-accepted', 'ehdr.e_entry - ph->p_vaddr < ph->p_memsz) {', 'ehdr.e_entry - ph->p_vaddr <= ph->p_memsz) {'),
        @('main', 'record-not-refused', 'if (bootReason != boot_image::Reason::None) RefuseBoot("boot-record", L"the boot record", bootReason);', ''),
        @('main', 'kernel-not-refused', 'if (bootReason != boot_image::Reason::None) RefuseBoot("kernel.elf", L"kernel.elf", bootReason);', ''),
        @('main', 'elf-error-not-refused', 'if (EFI_ERROR(status)) RefuseBoot("kernel.elf"', 'if (EFI_ERROR(status)) Print(L"kernel.elf"); if (false) RefuseBoot("kernel"'),
        @('main', 'ramdisk-not-refused', 'if (bootReason != boot_image::Reason::None) RefuseBoot("ramdisk.img", L"ramdisk.img", bootReason);', ''),
        @('main', 'kernel-checked-as-ramdisk', 'L"kernel.elf", bootRecord.kernel, &kernelImage', 'L"kernel.elf", bootRecord.ramdisk, &kernelImage'),
        @('main', 'reason-not-on-screen', 'boot check (%s).\n", file, wideName);', 'boot check.\n", file);'),
        @('main', 'refusal-returns', "    _disable();`n    for (;;) __halt();`n", "    _disable();`n")
    )
    $jobs = @(foreach ($m in $mutations) {
        $text = switch ($m[0]) { 'boot' { $bootImage } 'elf' { $elf } 'main' { $main } }
        $count = [regex]::Matches($text, [regex]::Escape($m[2])).Count
        if ($count -ne 1) { throw "Mutation $($m[1]) anchor matched $count times" }
        [pscustomobject]@{ Kind = $m[0]; Name = $m[1]; Text = $text.Replace($m[2], $m[3]) }
    })
    # Independent compile-and-run jobs, four at a time.
    $function = "function Invoke-BootImageTest {${function:Invoke-BootImageTest}}"
    $results = @($jobs | Where-Object Kind -ne 'main' | ForEach-Object -ThrottleLimit 4 -Parallel {
        . ([scriptblock]::Create($using:function))
        $outputPath = $using:outputPath; $repoRoot = $using:repoRoot; $compiler = $using:compiler; $loaderRoot = $using:loaderRoot
        $testObject = $using:testObject; $shaObject = $using:shaObject
        $r = Invoke-BootImageTest $(if ($_.Kind -eq 'boot') { $_.Text } else { $using:bootImage }) $(if ($_.Kind -eq 'elf') { $_.Text } else { $using:elf }) "mut-$($_.Name)"
        $fails = @($r.Output | Where-Object { $_ -match '^FAIL' })
        # An out-of-bounds read may also end the process; that is a rejection too.
        [pscustomobject]@{ Mutation = $_.Name; Compiled = $r.Compiled; Rejected = ($r.Compiled -and $r.Exit -ne 0); Exit = $r.Exit; Detail = "$($fails | Select-Object -First 1)" }
    })
    $results += @($jobs | Where-Object Kind -eq 'main' | ForEach-Object {
        $problems = @(Test-Wiring $_.Text)
        [pscustomobject]@{ Mutation = $_.Name; Compiled = $true; Rejected = $problems.Count -gt 0; Exit = $problems.Count; Detail = "$($problems | Select-Object -First 1)" }
    })
    foreach ($r in $results) { Write-Output ("mutation {0,-28} rejected={1} exit={2} {3}" -f $r.Mutation, $r.Rejected, $r.Exit, $r.Detail) }
    $results | ConvertTo-Json | Set-Content (Join-Path $outputPath 'mutations.json')
    $rejected = @($results | Where-Object Rejected).Count
    Write-Output "mutations: $rejected/$($mutations.Count) rejected compile-errors=$(@($results | Where-Object { !$_.Compiled }).Count)"
    Check ($rejected -eq $mutations.Count) 'every mutation is rejected'
}
Write-Output "boot-image: checks=$script:checks failures=$script:failures"
if ($script:failures -ne 0) { throw 'Boot image tests failed' }
Write-Output 'boot-image: PASS'
