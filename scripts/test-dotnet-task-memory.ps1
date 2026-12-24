#Requires -Version 7.0
# DOTNET_RECOVERY3-R3A hosted qualification of the task-memory foundation.
#
#  1. Upstream identity: the shared S22R27 frame owner, task address space and
#     regression are byte-identical to Main bc2acf5a (and CPU Improvements).
#  2. The unmodified S22R27 regression against the .NET copies.
#  3. The .NET adapter regression (layout, ownership, generations, isolation,
#     exhaustion, fault injection, teardown) against the production sources.
#  4. The real .NET frame ledger (address_space.cpp, unmodified) against the
#     kernel-image arena.
#  5. Makefile feature gates, source gates and protected paths.
#  6. Built artifacts, when supplied: production object/symbol absence, port
#     object/symbol presence, arena placement, no CR3/CR4/MSR writes, and the
#     object-by-object comparison with the R2 production build.
#  7. Mutants of the adapter and of the shared code, each of which must fail.
#
# RECOVERY3-R3A1 adds the physical-access window: address_space.cpp now
# reaches frames through a dedicated page-aligned kernel-image block instead of
# the fixed 0x07F00000 range inside the runtime VM's region table. Section 4b
# runs its hosted regression, section 6 checks the linked symbol in both
# kernels, and -ExpectedChangedObjects names the production objects that may
# differ from the R2 baseline because of it.
# Hosted execution is not hardware-enforced protection and not guest evidence.
param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    [string]$ProductionObjDir,
    [string]$PortObjDir,
    [string]$ProductionKernel,
    [string]$PortKernel,
    [string]$BaselineObjDir,
    [string]$MainRoot = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'guideXOSServer'),
    [string]$CpuImprovementsRoot = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'guideXOSServer_CPU_IMPROVEMENTS'),
    [string]$BaseRevision = 'c5f62932736ea1ea6e162f19fe356e0ad18a6b95',
    [string[]]$ExpectedChangedObjects = @(),
    [switch]$NoMutations
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$script:checks = 0
$script:failures = New-Object System.Collections.Generic.List[string]
function Check([bool]$condition, [string]$name) {
    $script:checks++
    if (-not $condition) { $script:failures.Add($name); Write-Output "FAIL: $name" }
}

$compiler = (Get-Command g++ -ErrorAction Stop).Source
$objdump = (Get-Command objdump -ErrorAction Stop).Source
$nm = (Get-Command nm -ErrorAction Stop).Source
$git = (Get-Command git -ErrorAction Stop).Source

$core = Join-Path $repoRoot 'kernel\core'
$sharedFiles = [ordered]@{
    'kernel/core/include/kernel/physical_frame_owner.h' = '3eaf8614ae2df307711e848b26b56ab804034a0f'
    'kernel/core/physical_frame_owner.cpp'              = '9e44510299677f3964938e4b600f86b6222bc833'
    'kernel/core/include/kernel/task_address_space.h'   = '9802ea298f54a5e8c09b4de6dcee0b44c66d8993'
    'kernel/core/task_address_space.cpp'                = '5e81ce2a7ce8e70212be894eb1c6675ca6664ef0'
    'tests/amd64_memory_foundation_test.cpp'            = '21e68297b52f448b01105a3a7349f0630e51dc64'
}
$commonFlags = @('-std=c++14', '-O2', '-Wall', '-Wextra', '-Werror', '-fno-exceptions', '-fno-rtti')
# Keep hosted images out of the modeled private PML4 slot (as Main does).
$linkFlags = @('-Wl,--disable-dynamicbase,--image-base,0x140000000')

# ---------------------------------------------------------------- 1. upstream identity
foreach ($path in $sharedFiles.Keys) {
    $blob = (& $git -C $repoRoot hash-object (Join-Path $repoRoot $path)).Trim()
    Check ($blob -eq $sharedFiles[$path]) "shared $path is byte-identical to Main S22R27 ($($sharedFiles[$path].Substring(0,8)))"
    if (Test-Path -LiteralPath (Join-Path $MainRoot '.git')) {
        $main = (& $git -C $MainRoot rev-parse "bc2acf5a:$path" 2>$null)
        Check ($main -eq $sharedFiles[$path]) "Main bc2acf5a $path matches the pinned blob"
        if ($path -ne 'tests/amd64_memory_foundation_test.cpp') {
            $head = (& $git -C $MainRoot rev-parse "HEAD:$path" 2>$null)
            Check ($head -eq $sharedFiles[$path]) "Main HEAD $path still equals S22R27 (no later correction)"
        }
    }
    if (Test-Path -LiteralPath (Join-Path $CpuImprovementsRoot '.git')) {
        $cpu = (& $git -C $CpuImprovementsRoot rev-parse "HEAD:$path" 2>$null)
        Check ($cpu -eq $sharedFiles[$path]) "CPU Improvements HEAD $path equals the shared blob"
    }
}

# ---------------------------------------------------------------- 2. S22R27 regression (unmodified)
$s22r27 = Join-Path $outputPath 's22r27_memory_foundation_test.exe'
& $compiler @commonFlags (Join-Path $repoRoot 'tests\amd64_memory_foundation_test.cpp') `
    (Join-Path $core 'physical_frame_owner.cpp') (Join-Path $core 'task_address_space.cpp') @linkFlags -o $s22r27
Check ($LASTEXITCODE -eq 0) 'S22R27 regression compiles against the .NET copies'
$s22r27Out = & $s22r27
$s22r27Exit = $LASTEXITCODE
$s22r27Out | ForEach-Object { Write-Output "  [S22R27] $_" }
Check ($s22r27Exit -eq 0 -and (($s22r27Out -join "`n") -match '^PASS:' -or ($s22r27Out -join "`n") -match "`nPASS:|^PASS")) 'S22R27 regression passes unmodified'

# ---------------------------------------------------------------- 3. .NET adapter regression
function Build-Adapter([string]$sourceRoot, [string]$exe, [string[]]$extraFlags = @()) {
    $log = & $compiler @commonFlags @extraFlags '-DGXOS_DOTNET_TASK_MEMORY_HOSTED_TEST' `
        (Join-Path $sourceRoot 'tests\dotnet_task_memory_test.cpp') `
        (Join-Path $sourceRoot 'kernel\core\dotnet_task_memory.cpp') `
        (Join-Path $sourceRoot 'kernel\core\physical_frame_owner.cpp') `
        (Join-Path $sourceRoot 'kernel\core\task_address_space.cpp') @linkFlags -o $exe 2>&1 | Out-String
    if ($LASTEXITCODE -ne 0) { Write-Host $log }
    return $LASTEXITCODE
}
function Build-Ledger([string]$sourceRoot, [string]$exe, [string[]]$extraFlags = @()) {
    $k = Join-Path $sourceRoot 'kernel'
    $log = & $compiler @commonFlags @extraFlags '-idirafter' $k '-idirafter' (Join-Path $k 'core\include') '-idirafter' (Join-Path $k 'arch\amd64\include') `
        (Join-Path $sourceRoot 'tests\dotnet_task_arena_ledger_test.cpp') `
        (Join-Path $k 'core\address_space.cpp') (Join-Path $k 'core\dotnet_task_memory.cpp') `
        (Join-Path $k 'core\physical_frame_owner.cpp') (Join-Path $k 'core\task_address_space.cpp') @linkFlags -o $exe 2>&1 | Out-String
    if ($LASTEXITCODE -ne 0) { Write-Host $log }
    return $LASTEXITCODE
}
$adapterExe = Join-Path $outputPath 'dotnet_task_memory_test.exe'
Check ((Build-Adapter $repoRoot $adapterExe) -eq 0) '.NET adapter regression compiles (-Werror)'
$adapterOut = & $adapterExe
$adapterExit = $LASTEXITCODE
$adapterOut | ForEach-Object { Write-Output "  [ADAPTER] $_" }
$adapterText = $adapterOut -join "`n"
$adapterChecks = 0
if ($adapterText -match 'DOTNET_TASK_MEMORY checks=(\d+) failures=(\d+)') { $adapterChecks = [int]$Matches[1] }
Check ($adapterExit -eq 0 -and $adapterText -match 'DOTNET_TASK_MEMORY checks=\d+ failures=0') '.NET adapter regression passes'
Check ($adapterText -match 'construction-leaks=0') 'no construction-stage injection leaks'

$ledgerExe = Join-Path $outputPath 'dotnet_task_arena_ledger_test.exe'
Check ((Build-Ledger $repoRoot $ledgerExe) -eq 0) 'real-ledger regression compiles with the unmodified address_space.cpp'
$ledgerOut = & $ledgerExe
$ledgerExit = $LASTEXITCODE
$ledgerOut | ForEach-Object { Write-Output "  [LEDGER] $_" }
$ledgerText = $ledgerOut -join "`n"
$ledgerChecks = 0
if ($ledgerText -match 'DOTNET_TASK_ARENA_LEDGER checks=(\d+) failures=(\d+)') { $ledgerChecks = [int]$Matches[1] }
Check ($ledgerExit -eq 0 -and $ledgerText -match 'DOTNET_TASK_ARENA_LEDGER checks=\d+ failures=0') 'real-ledger regression passes'

# ---------------------------------------------------------------- 4b. physical-access window
function Build-Window([string]$sourceRoot, [string]$exe, [string[]]$extraFlags = @()) {
    $k = Join-Path $sourceRoot 'kernel'
    $log = & $compiler @commonFlags @extraFlags '-idirafter' $k '-idirafter' (Join-Path $k 'core\include') '-idirafter' (Join-Path $k 'arch\amd64\include') `
        (Join-Path $sourceRoot 'tests\dotnet_access_window_test.cpp') (Join-Path $k 'core\address_space.cpp') @linkFlags -o $exe 2>&1 | Out-String
    if ($LASTEXITCODE -ne 0) { Write-Host $log }
    return $LASTEXITCODE
}
$windowExe = Join-Path $outputPath 'dotnet_access_window_test.exe'
Check ((Build-Window $repoRoot $windowExe) -eq 0) 'access-window regression compiles with address_space.cpp'
$windowOut = & $windowExe
$windowExit = $LASTEXITCODE
$windowOut | ForEach-Object { Write-Output "  [WINDOW] $_" }
$windowText = $windowOut -join "`n"
$windowChecks = 0
if ($windowText -match 'DOTNET_ACCESS_WINDOW checks=(\d+) failures=(\d+)') { $windowChecks = [int]$Matches[1] }
Check ($windowExit -eq 0 -and $windowText -match 'DOTNET_ACCESS_WINDOW checks=\d+ failures=0') 'access-window regression passes'
$addressSource = Get-Content -LiteralPath (Join-Path $core 'address_space.cpp') -Raw
Check (-not ($addressSource -match '0x0?7F00000')) 'address_space.cpp has no fixed physical-access window address'
Check ($addressSource -match 'alignas\(4096\) unsigned char g_physicalAccessWindowPages\[kPhysicalAccessSlots \* kPageSize\]') 'access window is a dedicated page-aligned block'

# ---------------------------------------------------------------- 4. feature gates (Makefile)
$make = (Get-Command 'mingw32-make' -ErrorAction SilentlyContinue | Select-Object -First 1).Source
$kernelDir = Join-Path $repoRoot 'kernel'
function Invoke-MakeDry([string[]]$makeArgs) {
    $old = $env:PATH
    try {
        $env:PATH = (($env:PATH -split [IO.Path]::PathSeparator) | Where-Object { $_ -and -not (Test-Path -LiteralPath (Join-Path $_ 'sh.exe')) }) -join [IO.Path]::PathSeparator
        $o = & $make -C $kernelDir -n info @makeArgs 2>&1
        return [pscustomobject]@{ Exit = $LASTEXITCODE; Text = ($o -join "`n") }
    } finally { $env:PATH = $old }
}
if ($make) {
    $r = Invoke-MakeDry @('ARCH=amd64', 'TASK_ADDRESS_SPACE_PORT=2')
    Check ($r.Exit -ne 0 -and $r.Text -match 'TASK_ADDRESS_SPACE_PORT must be 0 or 1') 'make rejects TASK_ADDRESS_SPACE_PORT=2'
    $r = Invoke-MakeDry @('ARCH=amd64', 'TASK_ADDRESS_SPACE_PORT=1', 'CPL3_DIAGNOSTIC=1')
    Check ($r.Exit -ne 0 -and $r.Text -match 'cannot be combined with CPL3_DIAGNOSTIC=1 in RECOVERY3-R3A') 'make rejects the port with CPL3_DIAGNOSTIC=1'
    $r = Invoke-MakeDry @('ARCH=amd64', 'TASK_ADDRESS_SPACE_PORT=1', 'EXCEPTION_ENTRY_PORT=1')
    Check ($r.Exit -ne 0 -and $r.Text -match 'cannot be combined with EXCEPTION_ENTRY_PORT=1') 'make rejects the port with EXCEPTION_ENTRY_PORT=1'
    $r = Invoke-MakeDry @('ARCH=amd64', 'EXTRA_CFLAGS=-DGXOS_ENABLE_TASK_ADDRESS_SPACE_PORT')
    Check ($r.Exit -ne 0 -and $r.Text -match 'must be selected with TASK_ADDRESS_SPACE_PORT=1') 'make rejects the port define smuggled through EXTRA_CFLAGS'
    $r = Invoke-MakeDry @('ARCH=amd64', 'EXTRA_CFLAGS=-DGXOS_DOTNET_TASK_MEMORY_HOSTED_TEST')
    Check ($r.Exit -ne 0 -and $r.Text -match 'hosted regression only') 'make rejects the hosted-test hooks in a kernel'
    $r = Invoke-MakeDry @('ARCH=x86', 'TASK_ADDRESS_SPACE_PORT=1')
    Check ($r.Exit -ne 0 -and $r.Text -match 'AMD64 only') 'make rejects the port on x86'
    $r = Invoke-MakeDry @('ARCH=amd64')
    Check ($r.Exit -eq 0) 'make accepts the default profile'
    $r = Invoke-MakeDry @('ARCH=amd64', 'TASK_ADDRESS_SPACE_PORT=1')
    Check ($r.Exit -eq 0) 'make accepts TASK_ADDRESS_SPACE_PORT=1'
    $r = Invoke-MakeDry @('ARCH=amd64', 'EXCEPTION_ENTRY_PORT=1')
    Check ($r.Exit -eq 0) 'R2 EXCEPTION_ENTRY_PORT=1 alone still accepted'
} else {
    Check $false 'mingw32-make available for feature-gate checks'
}
$makefile = Get-Content -Raw -LiteralPath (Join-Path $kernelDir 'Makefile')
Check ($makefile -match 'TASK_ADDRESS_SPACE_PORT \?= 0') 'TASK_ADDRESS_SPACE_PORT defaults off'
Check ($makefile -match '(?s)ifneq \(\$\(TASK_ADDRESS_SPACE_PORT\),1\)\s*CORE_SOURCES := \$\(filter-out core/physical_frame_owner\.cpp core/task_address_space\.cpp core/dotnet_task_memory\.cpp core/dotnet_task_memory_platform\.cpp,\$\(CORE_SOURCES\)\)') 'memory-foundation sources excluded from every other profile'

# ---------------------------------------------------------------- 5. source gates
$platformSource = Get-Content -Raw -LiteralPath (Join-Path $core 'dotnet_task_memory_platform.cpp')
$adapterSource = Get-Content -Raw -LiteralPath (Join-Path $core 'dotnet_task_memory.cpp')
$adapterHeader = Get-Content -Raw -LiteralPath (Join-Path $core 'include\kernel\dotnet_task_memory.h')
$mainSource = Get-Content -Raw -LiteralPath (Join-Path $core 'main.cpp')
Check ($platformSource -match '(?s)#if !defined\(GXOS_ENABLE_TASK_ADDRESS_SPACE_PORT\)\s*#error') 'platform glue refuses to compile outside the port profile'
Check (-not ($adapterSource -match '\basm\b')) 'adapter core has no inline assembly'
foreach ($file in @('dotnet_task_memory.cpp', 'dotnet_task_memory_platform.cpp', 'physical_frame_owner.cpp', 'task_address_space.cpp')) {
    $text = Get-Content -Raw -LiteralPath (Join-Path $core $file)
    Check (-not ($text -match 'write_cr3|write_cr4|write_msr|wrmsr|%%cr3"|,\s*%%cr3|mov\s+%0,\s*%%cr|lgdt|lidt|ltr\b|iretq|sysret|swapgs')) "$file writes no CR3/CR4/MSR and has no privilege transition"
    Check (-not ($text -match 'gxos_amd64_enter_user|set_user_entry_stack|set_idt_entry|0x80u?\s*,')) "$file has no CPL3 entry, RSP0 arming or gate installation"
}
Check ($platformSource -match 'nx_already_enabled' -and -not ($platformSource -match 'write_msr')) 'EFER.NXE is checked read-only'
Check ($mainSource -match '(?s)#if defined\(GXOS_ENABLE_TASK_ADDRESS_SPACE_PORT\)\s*#include "include/kernel/dotnet_task_memory.h"\s*#endif') 'main.cpp includes the adapter only in the port profile'
Check ($mainSource -match '(?s)#if defined\(GXOS_ENABLE_TASK_ADDRESS_SPACE_PORT\)\s*//[^\n]*\n\s*//[^\n]*\n\s*\(void\)kernel::memory::dotnet_task_memory::initialize_task_memory_port\(bootinfo\);\s*#endif') 'main.cpp calls the port hook only in the port profile'
$mainDiff = & $git -C $repoRoot diff $BaseRevision -- kernel/core/main.cpp
$added = @($mainDiff | Where-Object { $_ -match '^\+[^+]' })
$allowed = @('#if defined(GXOS_ENABLE_TASK_ADDRESS_SPACE_PORT)', '#include "include/kernel/dotnet_task_memory.h"', '#endif',
             '(void)kernel::memory::dotnet_task_memory::initialize_task_memory_port(bootinfo);')
# RECOVERY3-R3A2 adds the AMD64 boot-stack depth report just before the main
# loop marker; its lines are allowed only in that #if defined(__x86_64__) form.
$bootStackLine = { param($l) $l -eq '#if defined(__x86_64__)' -or $l -eq '{' -or $l -eq '}' -or
    $l -match 'boot_stack|bs::|BOOT-STACK|usage\.|put_hex64\(usage|puts\(" (size|peak-used|headroom)=0x"\)' }
$unexpected = @($added | Where-Object { $l = $_.Substring(1).Trim(); -not ($allowed -contains $l -or $l.StartsWith('//') -or (& $bootStackLine $l)) })
Check ($added.Count -gt 0 -and $unexpected.Count -eq 0) 'main.cpp changes are confined to the gated hook'
Check (@($mainDiff | Where-Object { $_ -match '^-[^-]' }).Count -eq 0) 'main.cpp loses no line'
$cxxFiles = Get-ChildItem -LiteralPath $kernelDir -Recurse -File -Include *.cpp,*.h | Where-Object { $_.FullName -notmatch '\\build\\' }
$callers = @($cxxFiles | Select-String -Pattern 'create_task_memory\s*\(|create_task_address_space\s*\(|initialize_frame_owner\s*\(' -List |
    Where-Object { $_.Path -notmatch 'dotnet_task_memory(_platform)?\.cpp$|dotnet_task_memory\.h$|task_address_space\.(cpp|h)$|physical_frame_owner\.(cpp|h)$' })
Check ($callers.Count -eq 0) 'no kernel caller of the task-memory API outside the adapter'
Check ($adapterHeader -match '(?s)#if defined\(GXOS_DOTNET_TASK_MEMORY_HOSTED_TEST\).*test_set_slot_generation.*#endif') 'test hooks exist only under the hosted-test define'
# address_space.cpp/.h changed in R3A1 (physical-access window only); see 4b.
# amd64_privilege_foundation.h changed in R3A1 (post-load Accessed bit); the
# R1 suite (scripts/test-amd64-privilege-foundation.ps1) covers it.
$protected = @('kernel/core/nativeaot_application.cpp', 'kernel/core/include/kernel/nativeaot_application.h',
    'kernel/core/native_virtual_memory_qemu_test.cpp', 'kernel/core/interrupts.cpp', 'kernel/core/include/kernel/interrupts.h',
    'kernel/arch/amd64/syscall.cpp', 'kernel/arch/amd64/protected_task.asm', 'kernel/arch/amd64/exception_entry.asm',
    'kernel/arch/amd64/exception_dispatch.cpp', 'kernel/arch/amd64/interrupt_stacks.cpp',
    'kernel/core/include/kernel/amd64_protected_task_contract.h',
    'kernel/core/include/kernel/amd64_exception_frame.h', 'kernel/arch/amd64/linker.ld',
    'guideXOSBootLoader', 'tools/dotnet/runtime-pack', 'samples/managed')
foreach ($p in $protected) {
    $changed = & $git -C $repoRoot diff --name-only $BaseRevision -- $p
    Check ([string]::IsNullOrWhiteSpace(($changed -join ''))) "protected path unchanged since R2: $p"
}
# runtime/ left this list in RECOVERY3-R3A2: the bare-metal VM backend keeps
# commit/protect bookkeeping in PageRecord instead of 32 KiB stack arrays that
# overflowed the boot stack (scripts/test-dotnet-vm-commit-stack.ps1 covers it).
# Every other runtime/ path stays pinned below.
Push-Location $repoRoot
try {
    $runtimeChanged = @(& git --no-optional-locks diff --name-only $BaseRevision -- runtime | Where-Object { $_ })
    Check ($runtimeChanged.Count -eq 0 -or ($runtimeChanged.Count -eq 1 -and $runtimeChanged[0] -eq 'runtime/memory/guidexos_virtual_memory_region_baremetal.cpp')) 'runtime/ unchanged except the R3A2 VM backend'
}
finally { Pop-Location }
Check ($adapterSource -match 'kNoExecute' -and $adapterSource -match 'kTaskUserPml4Index') 'kernel-half check covers U/S and the private window'

# ---------------------------------------------------------------- 6. built artifacts
$memoryObjects = @('core/physical_frame_owner.o', 'core/task_address_space.o', 'core/dotnet_task_memory.o', 'core/dotnet_task_memory_platform.o')
$portSymbols = @('_ZN6kernel6memory18dotnet_task_memory27initialize_task_memory_portEPKv',
    '_ZN6kernel6memory22initialize_frame_ownerERKNS0_16FrameOwnerConfigE',
    '_ZN6kernel6memory25create_task_address_spaceEPNS0_16TaskAddressSpaceEjyRKNS0_20AddressSpacePlatformE',
    '_ZN6kernel6memory28amd64_address_space_platformEv')
if ($ProductionObjDir) {
    foreach ($o in $memoryObjects) { Check (-not (Test-Path -LiteralPath (Join-Path $ProductionObjDir $o))) "production build has no $o" }
}
if ($PortObjDir) {
    foreach ($o in $memoryObjects) { Check (Test-Path -LiteralPath (Join-Path $PortObjDir $o)) "port build has $o" }
    foreach ($o in $memoryObjects) {
        $path = Join-Path $PortObjDir $o
        if (-not (Test-Path -LiteralPath $path)) { continue }
        $dis = (& $objdump -d $path) -join "`n"
        Check (-not ($dis -match 'mov\s+%\w+,%cr[034]' -or $dis -match '\bwrmsr\b' -or $dis -match '\b(lgdt|lidt|ltr|iretq|sysretq?|swapgs)\b')) "port $o writes no control register or MSR and has no privilege transition"
    }
    $platformDis = (& $objdump -d (Join-Path $PortObjDir 'core/dotnet_task_memory_platform.o')) -join "`n"
    # CR3, CR4 and EFER are read through the existing arch::amd64 helpers.
    $platformImports = (& $nm -u -C (Join-Path $PortObjDir 'core/dotnet_task_memory_platform.o')) -join "`n"
    Check ($platformImports -match 'amd64::read_cr3\(' -and $platformImports -match 'amd64::read_cr4\(' -and $platformImports -match 'amd64::read_msr\(') 'port platform reads CR3, CR4 and EFER through the read-only helpers'
    Check (-not ($platformImports -match 'amd64::write_|load_cr3|set_cr3')) 'port platform imports no control-register or MSR writer'
    Check ($platformDis -match '\binvlpg\b' -and -not ($platformDis -match 'mov\s+%\w+,%cr|\bwrmsr\b')) 'port platform uses INVLPG and writes no control register or MSR'
}
if ($BaselineObjDir -and $ProductionObjDir) {
    $base = Get-ChildItem -LiteralPath $BaselineObjDir -Recurse -File -Filter *.o
    $diffs = New-Object System.Collections.Generic.List[string]
    $stampOnly = New-Object System.Collections.Generic.List[string]
    $expectedChanged = New-Object System.Collections.Generic.List[string]
    foreach ($f in $base) {
        $rel = [IO.Path]::GetRelativePath($BaselineObjDir, $f.FullName)
        $other = Join-Path $ProductionObjDir $rel
        if (-not (Test-Path -LiteralPath $other)) { $diffs.Add("missing:$rel"); continue }
        if ((Get-FileHash -LiteralPath $f.FullName).Hash -eq (Get-FileHash -LiteralPath $other).Hash) { continue }
        # NASM win64 objects are COFF and carry a TimeDateStamp at bytes 4-7.
        $a = [IO.File]::ReadAllBytes($f.FullName); $b = [IO.File]::ReadAllBytes($other)
        $coffStampOnly = $a.Length -eq $b.Length -and $a.Length -gt 20 -and $a[0] -eq 0x64 -and $a[1] -eq 0x86
        for ($i = 0; $coffStampOnly -and $i -lt $a.Length; $i++) {
            if (($i -lt 4 -or $i -gt 7) -and $a[$i] -ne $b[$i]) { $coffStampOnly = $false }
        }
        if ($coffStampOnly) { $stampOnly.Add($rel) }
        elseif ($ExpectedChangedObjects -contains $rel.Replace('\','/')) { $expectedChanged.Add($rel) }
        else { $diffs.Add("differs:$rel") }
    }
    $extra = @(Get-ChildItem -LiteralPath $ProductionObjDir -Recurse -File -Filter *.o | Where-Object {
        -not (Test-Path -LiteralPath (Join-Path $BaselineObjDir ([IO.Path]::GetRelativePath($ProductionObjDir, $_.FullName)))) })
    foreach ($e in $extra) { $diffs.Add("extra:" + [IO.Path]::GetRelativePath($ProductionObjDir, $e.FullName)) }
    Write-Output "PRODUCTION_OBJECTS compared=$($base.Count) differences=$($diffs.Count)"
    $diffs | ForEach-Object { Write-Output "  OBJECT $_" }
    $stampOnly | ForEach-Object { Write-Output "  OBJECT coff-timestamp-only:$_" }
    $expectedChanged | ForEach-Object { Write-Output "  OBJECT expected-change:$_" }
    foreach ($e in $ExpectedChangedObjects) {
        Check ($expectedChanged -contains $e.Replace('/', [IO.Path]::DirectorySeparatorChar)) "expected production change present: $e"
    }
    Check ($diffs.Count -eq 0) 'every other production object is byte-identical to the R2 production build (COFF TimeDateStamp excepted)'
}
function Test-WindowSymbol([string]$kernel, [string]$label) {
    # The window must be its own page-aligned 32 KiB block inside the image.
    # The PE-to-ELF link records symbol sizes as 0, so ownership is shown by
    # address order: no other symbol starts inside the block.
    $lines = @(& $nm -n $kernel | Where-Object { $_ -match '^[0-9a-fA-F]{16} [A-Za-z] ' })
    $w = @($lines | Where-Object { $_ -match 'g_physicalAccessWindowPages' })
    Check ($w.Count -eq 1) "$label kernel has one physical-access window symbol"
    if ($w.Count -ne 1) { return $null }
    $addr = [Convert]::ToUInt64(($w[0] -split '\s+')[0], 16)
    $size = [uint64]0x8000
    Check (($addr % 4096) -eq 0) "$label window is page aligned"
    $end = [Convert]::ToUInt64(((@(& $nm $kernel | Where-Object { $_ -match ' __kernel_end$' })[0]) -split '\s+')[0], 16)
    Check ($addr -ge 0x100000 -and ($addr + $size) -le $end) "$label window lies inside the kernel image"
    $inside = @($lines | Where-Object {
        $a = [Convert]::ToUInt64(($_ -split '\s+')[0], 16)
        $_ -notmatch 'g_physicalAccessWindowPages' -and $a -gt $addr -and $a -lt ($addr + $size) })
    $inside | ForEach-Object { Write-Host "  WINDOW-OVERLAP $_" }
    Check ($inside.Count -eq 0) "$label window contains no other linked symbol"
    $regions = @($lines | Where-Object { $_ -match 'virtual_memory.*g_regions' })
    if ($regions.Count -eq 1) {
        Check ([Convert]::ToUInt64(($regions[0] -split '\s+')[0], 16) -ge ($addr + $size)) "$label window lies before the runtime VM region table"
    }
    Write-Host ("{0}_WINDOW virtual=0x{1:X} bytes=0x{2:X}" -f $label.ToUpperInvariant(), $addr, $size)
    return [pscustomobject]@{ Base = $addr; Bytes = $size }
}
if ($ProductionKernel) {
    $null = Test-WindowSymbol $ProductionKernel 'production'
    $syms = (& $nm $ProductionKernel) -join "`n"
    foreach ($s in $portSymbols) { Check (-not $syms.Contains($s)) "production kernel lacks $s" }
    Check (-not $syms.Contains('s_taskArena')) 'production kernel links no task arena'
    Write-Output "PRODUCTION_KERNEL_SHA256=$((Get-FileHash -LiteralPath $ProductionKernel -Algorithm SHA256).Hash)"
}
if ($PortKernel) {
    $symLines = & $nm -S $PortKernel
    $syms = $symLines -join "`n"
    foreach ($s in $portSymbols) { Check ($syms.Contains($s)) "port kernel links $s" }
    foreach ($s in @('gxos_amd64_enter_user', 'gxos_amd64_user_exit_dispatch', 'exception_stub_14', 'gxos_amd64_exception_common')) {
        Check (-not $syms.Contains($s)) "port kernel has no $s"
    }
    $arena = @($symLines | Where-Object { $_ -match 's_taskArena' })
    $kernelEnd = @($symLines | Where-Object { $_ -match ' __kernel_end$' })
    Check ($arena.Count -eq 1) 'port kernel has one task arena symbol'
    if ($arena.Count -eq 1 -and $kernelEnd.Count -ge 1) {
        $parts = $arena[0].Trim() -split '\s+'
        $addr = [Convert]::ToUInt64($parts[0], 16)
        $end = [Convert]::ToUInt64((($kernelEnd[0].Trim() -split '\s+')[0]), 16)
        $size = if ($parts.Count -ge 4) { [Convert]::ToUInt64($parts[1], 16) } else { [uint64]0x200000 }
        Write-Output ("PORT_ARENA virtual=0x{0:X} bytes=0x{1:X} kernel-end=0x{2:X}" -f $addr, $size, $end)
        Check (($addr % 4096) -eq 0) 'port arena is page aligned'
        Check ($size -eq 0x200000) 'port arena is 2 MiB (512 frames)'
        Check ($addr -ge 0x100000 -and ($addr + $size) -le $end) 'port arena lies inside the kernel image'
        $window = Test-WindowSymbol $PortKernel 'port'
        if ($window) {
            Check (($addr + $size) -le $window.Base -or $addr -ge ($window.Base + $window.Bytes)) 'port arena avoids the physical-access window'
        }
    }
    Write-Output "PORT_KERNEL_SHA256=$((Get-FileHash -LiteralPath $PortKernel -Algorithm SHA256).Hash)"
}

# ---------------------------------------------------------------- 7. mutants
$mutantResults = New-Object System.Collections.Generic.List[string]
function Invoke-Mutant([string]$name, [string]$relative, [string]$find, [string]$replace, [string]$suite) {
    $root = Join-Path $outputPath ("mutant-" + $name)
    if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force }
    foreach ($d in @('kernel\core\include\kernel', 'kernel\arch\amd64\include\arch', 'tests', 'guideXOSBootLoader')) {
        New-Item -ItemType Directory -Path (Join-Path $root $d) -Force | Out-Null
    }
    Copy-Item -Path (Join-Path $repoRoot 'kernel\core\include\kernel\*') -Destination (Join-Path $root 'kernel\core\include\kernel') -Recurse
    Copy-Item -Path (Join-Path $repoRoot 'kernel\arch\amd64\include\arch\*') -Destination (Join-Path $root 'kernel\arch\amd64\include\arch') -Recurse
    Copy-Item -Path (Join-Path $repoRoot 'guideXOSBootLoader\guidexOSBootInfo.h') -Destination (Join-Path $root 'guideXOSBootLoader')
    foreach ($f in @('address_space.cpp', 'dotnet_task_memory.cpp', 'physical_frame_owner.cpp', 'task_address_space.cpp')) {
        Copy-Item -LiteralPath (Join-Path $core $f) -Destination (Join-Path $root "kernel\core\$f")
    }
    foreach ($f in @('dotnet_task_memory_test.cpp', 'dotnet_task_arena_ledger_test.cpp', 'dotnet_access_window_test.cpp')) {
        Copy-Item -LiteralPath (Join-Path $repoRoot "tests\$f") -Destination (Join-Path $root "tests\$f")
    }
    $target = Join-Path $root $relative
    $text = [IO.File]::ReadAllText($target)
    if (-not $text.Contains($find)) { Check $false "mutant $name applies"; return }
    [IO.File]::WriteAllText($target, $text.Replace($find, $replace))
    $exe = Join-Path $root 'mutant.exe'
    # A mutation may leave a helper or parameter unused; that must not stop it building.
    $mutantFlags = @('-Wno-error')
    $built = if ($suite -eq 'ledger') { Build-Ledger $root $exe $mutantFlags }
             elseif ($suite -eq 'window') { Build-Window $root $exe $mutantFlags }
             else { Build-Adapter $root $exe $mutantFlags }
    if ($built -ne 0) { Check $false "mutant $name builds"; return }
    $out = & $exe 2>&1
    $exit = $LASTEXITCODE
    $failed = @($out | Where-Object { $_ -match '^FAIL:' }).Count
    $detected = $exit -ne 0
    $mutantResults.Add(("{0}: exit={1} failures={2}" -f $name, $exit, $failed))
    Check $detected "mutant $name is detected"
}
if (-not $NoMutations) {
    $c = 'kernel\core\dotnet_task_memory.cpp'
    Invoke-Mutant 'layout-no-ledger-check' $c 'if (input.inGeneralAllocator(input.context, arenaPhysical + i * kArenaPageBytes)) {' 'if (false) {' 'ledger'
    Invoke-Mutant 'layout-no-access-window' $c 'if (ranges_overlap(input.arenaVirtualBase, input.arenaBytes, input.accessWindowBase,' 'if (false && ranges_overlap(input.arenaVirtualBase, input.arenaBytes, input.accessWindowBase,' 'adapter'
    Invoke-Mutant 'layout-no-linear-check' $c 'return next == expectedPhysical ? LayoutFault::None' 'return true ? LayoutFault::None' 'adapter'
    Invoke-Mutant 'layout-accepts-user-translation' $c 'if ((entry & kUser) != 0u) return LayoutFault::TranslationUserAccessible;' '' 'adapter'
    Invoke-Mutant 'mapper-identity-fallback' $c '    if (physicalAddress == layout->kernelRootPhysical) return layout->kernelRootPointer;
    return nullptr;' '    if (physicalAddress == layout->kernelRootPhysical) return layout->kernelRootPointer;
    return reinterpret_cast<void*>(static_cast<uintptr_t>(physicalAddress));' 'adapter'
    Invoke-Mutant 'identity-reused' $c '    consume_identity(); // Identities are never reused, even after a failure.' '' 'adapter'
    Invoke-Mutant 'handle-ignores-generation' $c 'if (!slot.live || slot.generation != handle.generation || slot.taskId == 0u ||' 'if (!slot.live || slot.taskId == 0u ||' 'adapter'
    Invoke-Mutant 'kernel-half-ignores-user-bit' $c '        if (entry != kernelRoot[i] ||
            ((entry & kPresent) != 0u && (entry & kUser) != 0u)) {' '        if (false) {' 'adapter'
    Invoke-Mutant 'map-failure-leaks-frame' $c '        const FrameStatus release = release_task_frame(physical, kind, slot->taskId);' '        const FrameStatus release = FrameStatus::Ok;' 'adapter'
    Invoke-Mutant 'destroy-keeps-slot-live' $c '    slot->live = false;
    slot->taskId = 0u;
    slot->space = TaskAddressSpace{};' '    slot->space = TaskAddressSpace{};' 'adapter'
    # RECOVERY3-R3B1: the per-task budget and the lifecycle fixture's
    # byte-level reclamation and ownership proofs.
    Invoke-Mutant 'r3b1-budget-ignored' $c '        return TaskMemoryStatus::BudgetExceeded; // nothing allocated' '        (void)0;' 'adapter'
    Invoke-Mutant 'r3b1-budget-not-charged' $c '    slot->ownedFrames += freeBefore - free_frames();' '    (void)freeBefore;' 'adapter'
    # (Skipping the zero or pattern comparison alone is an equivalent mutant on
    # correct code; the zero comparison is proven load-bearing by
    # r3b1-shared-release-no-scrub below.)
    $t = 'kernel\core\task_address_space.cpp'
    Invoke-Mutant 'shared-code-writable' $t '    if (leafInfo.kind == FrameKind::TaskPrivateCode) {
        executable = true;' '    if (leafInfo.kind == FrameKind::TaskPrivateCode) {
        executable = true; writable = true;' 'adapter'
    Invoke-Mutant 'shared-any-pml4-slot' $t '        pml4_index(virtualAddress) != kTaskUserPml4Index ||' '' 'adapter'
    Invoke-Mutant 'shared-no-kernel-user-check' $t '        if ((kernelRoot[i] & kPresent) != 0u && (kernelRoot[i] & kUser) != 0u) {
            return AddressSpaceStatus::KernelMappingNotSupervisor;' '        if (false) {
            return AddressSpaceStatus::KernelMappingNotSupervisor;' 'adapter'
    $f = 'kernel\core\physical_frame_owner.cpp'
    Invoke-Mutant 'shared-release-any-owner' $f '    if (record.kind != expectedKind || record.taskId != taskId) {
        return FrameStatus::OwnershipMismatch;
    }
    if (record.mapped) return FrameStatus::FrameMapped;
    void* pointer' '    if (record.mapped) return FrameStatus::FrameMapped;
    void* pointer' 'adapter'
    # Release without scrub: allocation still clears, so only the lifecycle
    # fixture's free-and-zero read of a reclaimed frame can see it.
    Invoke-Mutant 'r3b1-shared-release-no-scrub' $f '    clear_bytes(pointer, kOwnedFrameBytes);
    clear_record(record);' '    clear_record(record);' 'adapter'
    Invoke-Mutant 'shared-no-loader-data-check' $f '    if (!arena_is_loader_data(config, arenaEnd)) {' '    if (false) {' 'adapter'
    $a = 'kernel\core\address_space.cpp'
    Invoke-Mutant 'window-fixed-address' $a '    return reinterpret_cast<uintptr_t>(g_physicalAccessWindowPages) +' '    return static_cast<uintptr_t>(0x07F00000u) +' 'window'
    $mutantResults | ForEach-Object { Write-Output "  MUTANT $_" }
}

Write-Output "S22R27_SHARED_REGRESSION=$(if ($s22r27Exit -eq 0) { 'PASS' } else { 'FAIL' })"
Write-Output "ADAPTER_CHECKS=$adapterChecks LEDGER_CHECKS=$ledgerChecks WINDOW_CHECKS=$windowChecks"
Write-Output "SCRIPT_CHECKS=$($script:checks) SCRIPT_FAILURES=$($script:failures.Count)"
$total = $script:checks + $adapterChecks + $ledgerChecks + $windowChecks
if ($script:failures.Count -ne 0) {
    Write-Output "DOTNET_TASK_MEMORY_HOSTED=FAIL total_checks=$total"
    exit 1
}
Write-Output "DOTNET_TASK_MEMORY_HOSTED=PASS total_checks=$total"
