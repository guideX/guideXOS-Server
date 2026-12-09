#
# DOTNET_RECOVERY3-R3A2 hosted qualification: bare-metal VM commit/protect
# without per-call kMaxRegionPages stack arrays.
#
# Before R3A2, runtime/memory/guidexos_virtual_memory_region_baremetal.cpp kept
# per-page scratch arrays of kMaxRegionPages bytes on the stack: 64 KiB in
# commit() and 32 KiB in protect() in the NativeAOT production profile. They
# ran on the 16 KiB kernel boot stack and overwrote the BSS linked below it
# (found by the R3A1 guest boots). R3A2 keeps those marks in PageRecord.
#
# Checks:
#   1. The backend compiles in both profiles with -Wframe-larger-than=1024
#      -Werror, and the pre-R3A2 revision fails that bound (regression proof).
#   2. tests/dotnet_vm_commit_rollback_test.cpp, against the real backend in
#      the production profile: success, overlap and every rollback path.
#   3. Mutants of the new bookkeeping are killed.
#   4. Optional: -StackUsageObjDir names a kernel object directory built with
#      EXTRA_CFLAGS=-fstack-usage. Backend frames must be <= 1024 bytes; frames
#      over -FrameBudget are listed; the boot stack must be >= 3x the largest.
#   5. Boot stack: boot.asm and arch/boot_stack.h agree, the stack is painted
#      before first use, and tests/amd64_boot_stack_test.cpp passes.
#
# Hosted only: nothing here is hardware-enforced protection.
#
param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    [string]$StackUsageObjDir,
    [int]$FrameBudget = 4096,
    [string]$BeforeRevision = '3debccec',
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
$git = (Get-Command git -ErrorAction Stop).Source
$backend = 'runtime/memory/guidexos_virtual_memory_region_baremetal.cpp'
$testSource = 'tests/dotnet_vm_commit_rollback_test.cpp'
$baseFlags = @('-std=c++14', '-O2', '-fno-exceptions', '-fno-rtti', "-I$repoRoot",
    "-I$(Join-Path $repoRoot 'runtime\memory')", '-idirafter', (Join-Path $repoRoot 'kernel\core\include'))
$bareFlags = @('-DGXOS_BARE_METAL', '-DGXOS_TRUE_VIRTUAL_MEMORY')
$productionFlag = '-DGXOS_NATIVEAOT_PRODUCTION_APPLICATION'
$frameFlags = @('-Wall', '-Wextra', '-Werror', '-Wframe-larger-than=1024')

function Compile-Backend([string]$source, [string[]]$extra, [string]$object) {
    $log = "$object.log"
    & $compiler @baseFlags @bareFlags @extra -c $source -o $object *> $log
    return $LASTEXITCODE
}

# ---------------------------------------------------------------- 1. frame bound
$backendPath = Join-Path $repoRoot $backend
$prodObject = Join-Path $outputPath 'backend-production.o'
Check ((Compile-Backend $backendPath (@($productionFlag) + $frameFlags) $prodObject) -eq 0) `
    'backend (NativeAOT production profile) compiles with -Wframe-larger-than=1024 -Werror'
Check ((Compile-Backend $backendPath $frameFlags (Join-Path $outputPath 'backend-default.o')) -eq 0) `
    'backend (default profile) compiles with -Wframe-larger-than=1024 -Werror'

$beforeSource = Join-Path (Join-Path $repoRoot 'runtime\memory') '__r3a2_before_tmp.cpp'
try {
    $before = & $git -C $repoRoot show "${BeforeRevision}:$backend"
    [IO.File]::WriteAllText($beforeSource, ($before -join "`r`n") + "`r`n")
    $beforeObject = Join-Path $outputPath 'backend-before.o'
    $beforeExit = Compile-Backend $beforeSource (@($productionFlag) + $frameFlags) $beforeObject
    $beforeLog = Get-Content -Raw "$beforeObject.log"
    Check ($beforeExit -ne 0) "pre-R3A2 backend ($BeforeRevision) fails the 1024-byte frame bound"
    Check ($beforeLog -match 'commit\(.*frame size of (6[0-9]{4}) bytes' -or $beforeLog -match 'frame size of 65600 bytes') `
        'pre-R3A2 commit() frame is the 64 KiB scratch pair'
    foreach ($m in [regex]::Matches($beforeLog, 'frame size of ([0-9]+) bytes')) {
        Write-Output "BEFORE_FRAME bytes=$($m.Groups[1].Value)"
    }
}
finally {
    if (Test-Path -LiteralPath $beforeSource) { Remove-Item -LiteralPath $beforeSource -Force }
}

$text = [IO.File]::ReadAllText($backendPath)
Check (-not ($text -match '\[kMaxRegionPages\]\s*=\s*\{\}')) 'no kMaxRegionPages-sized local array remains in the backend'
Check ($text -match 'static_assert\(sizeof\(PageRecord\) == 3 \* sizeof\(std::uint64_t\)') `
    'PageRecord size is pinned (g_regions does not grow)'

# ---------------------------------------------------------------- 2. behavior
$testObject = Join-Path $outputPath 'rollback-test.o'
& $compiler -std=c++14 -O2 -Wall -Wextra -Werror "-I$repoRoot" -idirafter (Join-Path $repoRoot 'kernel\core\include') `
    -c (Join-Path $repoRoot $testSource) -o $testObject *> "$testObject.log"
Check ($LASTEXITCODE -eq 0) 'rollback test compiles'
$testExe = Join-Path $outputPath 'dotnet_vm_commit_rollback_test.exe'
& $compiler $testObject $prodObject -o $testExe *> "$testExe.log"
Check ($LASTEXITCODE -eq 0) 'rollback test links against the production-profile backend'
$testChecks = 0
if (Test-Path -LiteralPath $testExe) {
    $out = & $testExe
    $out | Set-Content -LiteralPath (Join-Path $outputPath 'rollback-test.txt')
    $summary = $out | Select-String 'DOTNET_VM_COMMIT_ROLLBACK checks=(\d+) failures=(\d+)' | Select-Object -Last 1
    Check ($LASTEXITCODE -eq 0 -and $null -ne $summary -and $summary.Matches[0].Groups[2].Value -eq '0') `
        'rollback test passes'
    if ($summary) { $testChecks = [int]$summary.Matches[0].Groups[1].Value }
    Write-Output ($summary.Line)
}

# ---------------------------------------------------------------- 3. mutants
if (-not $NoMutations) {
    $mutants = [ordered]@{
        'no-pending-clear-in-commit' = @(
            @("    clearPendingMarks(*state, firstPage, pageCount);`r`n    std::size_t newCount = 0;", "    std::size_t newCount = 0;"),
            @("    }`r`n    clearPendingMarks(*state, firstPage, pageCount);`r`n    region.committedSize", "    }`r`n    region.committedSize"))
        'commit-protection-rollback-skipped' = @(
            ,@("                if (state->pages[rollbackPage].pendingProtection) {", "                if (false) {"))
        'new-page-not-marked' = @(
            ,@("        state->pages[pageIndex].pendingNew = true;", "        (void)0;"))
        'protect-marks-not-applied' = @(
            ,@("        if (state->pages[firstPage + index].pendingProtection) {`r`n            state->pages[firstPage + index].protection = protection;",
              "        if (false) {`r`n            state->pages[firstPage + index].protection = protection;"))
    }
    $mutantSource = Join-Path (Join-Path $repoRoot 'runtime\memory') '__r3a2_mutant_tmp.cpp'
    try {
        foreach ($name in $mutants.Keys) {
            $mutated = $text
            $applied = $true
            foreach ($pair in $mutants[$name]) {
                $index = $mutated.IndexOf($pair[0])
                if ($index -lt 0) { $applied = $false; break }
                $mutated = $mutated.Substring(0, $index) + $pair[1] + $mutated.Substring($index + $pair[0].Length)
            }
            Check $applied "mutant $name applies"
            if (-not $applied) { continue }
            [IO.File]::WriteAllText($mutantSource, $mutated)
            $object = Join-Path $outputPath "mutant-$name.o"
            $built = (Compile-Backend $mutantSource @($productionFlag) $object) -eq 0
            $killed = -not $built
            if ($built) {
                $exe = Join-Path $outputPath "mutant-$name.exe"
                & $compiler $testObject $object -o $exe *> "$exe.log"
                if ($LASTEXITCODE -ne 0) { $killed = $true } else { & $exe *> "$exe.txt"; $killed = $LASTEXITCODE -ne 0 }
            }
            Write-Output "  MUTANT ${name}: killed=$killed"
            Check $killed "mutant $name is killed"
        }
    }
    finally {
        if (Test-Path -LiteralPath $mutantSource) { Remove-Item -LiteralPath $mutantSource -Force }
    }
}

# ---------------------------------------------------------------- 4. kernel stack audit
if ($StackUsageObjDir) {
    $records = New-Object System.Collections.Generic.List[object]
    foreach ($file in Get-ChildItem -LiteralPath $StackUsageObjDir -Recurse -File -Filter *.su) {
        foreach ($line in [IO.File]::ReadAllLines($file.FullName)) {
            $parts = $line -split "`t"
            if ($parts.Count -lt 3) { continue }
            $records.Add([pscustomobject]@{ Function = $parts[0]; Bytes = [int]$parts[1]; Kind = $parts[2];
                File = [IO.Path]::GetRelativePath($StackUsageObjDir, $file.FullName) })
        }
    }
    Check ($records.Count -gt 1000) "stack-usage records found in $StackUsageObjDir"
    $vmRecords = @($records | Where-Object { $_.File -like '*guidexos_virtual_memory_region_baremetal*' })
    Check ($vmRecords.Count -gt 0) 'kernel build includes the backend stack usage'
    Check (@($vmRecords | Where-Object { $_.Bytes -gt 1024 }).Count -eq 0) 'every backend frame in the kernel build is at most 1024 bytes'
    $over = @($records | Where-Object { $_.Bytes -gt $FrameBudget } | Sort-Object Bytes -Descending)
    $over | ForEach-Object { Write-Output ("  FRAME-OVER-BUDGET {0} bytes {1} ({2})" -f $_.Bytes, $_.Function, $_.File) }
    # Informational: pre-existing large frames are listed, not gated. The gate
    # is that the boot stack is several times the largest frame (section 5).
    $dynamic = @($records | Where-Object { $_.Kind -notmatch '^static' })
    $dynamic | ForEach-Object { Write-Output ("  FRAME-DYNAMIC {0} {1} bytes {2} ({3})" -f $_.Kind, $_.Bytes, $_.Function, $_.File) }
    $records | Sort-Object Bytes -Descending | Select-Object -First 10 | ForEach-Object {
        Write-Output ("  FRAME-TOP {0} bytes {1} ({2})" -f $_.Bytes, $_.Function, $_.File)
    }
    Write-Output "STACK_AUDIT records=$($records.Count) budget=$FrameBudget over=$($over.Count) dynamic=$($dynamic.Count)"
}

# ---------------------------------------------------------------- 5. boot stack
$bootAsm = [IO.File]::ReadAllText((Join-Path $repoRoot 'kernel\arch\amd64\boot.asm'))
$bootHeader = [IO.File]::ReadAllText((Join-Path $repoRoot 'kernel\arch\amd64\include\arch\boot_stack.h'))
$asmBytes = [regex]::Match($bootAsm, '%define BOOT_STACK_BYTES (\d+)').Groups[1].Value
$asmPaint = [regex]::Match($bootAsm, '%define BOOT_STACK_PAINT (0x[0-9A-Fa-f]+)').Groups[1].Value
$hdrBytes = [regex]::Match($bootHeader, 'kBootStackBytes = (\d+)u').Groups[1].Value
$hdrPaint = [regex]::Match($bootHeader, 'kBootStackPaint = (0x[0-9A-Fa-f]+)ull').Groups[1].Value
Check ($asmBytes -ne '' -and $asmBytes -eq $hdrBytes) "boot.asm and boot_stack.h agree on the size ($asmBytes)"
Check ($asmPaint -ne '' -and $asmPaint -eq $hdrPaint) "boot.asm and boot_stack.h agree on the paint ($asmPaint)"
Check ($bootAsm -match 'resb BOOT_STACK_BYTES') 'boot stack storage uses BOOT_STACK_BYTES'
$paintAt = $bootAsm.IndexOf('rep stosq'); $rspAt = $bootAsm.IndexOf('mov rsp, boot_stack_top'); $callAt = $bootAsm.IndexOf('call kernel_main')
Check ($paintAt -gt 0 -and $paintAt -lt $rspAt -and $rspAt -lt $callAt) 'boot.asm paints the stack before loading RSP and calling kernel_main'
Check ($bootAsm -match 'mov r12, rcx' -and $bootAsm -match 'mov rcx, r12' -and $bootAsm -match 'mov rdx, r13') `
    'boot.asm preserves kernel_main arguments (RCX, RDX) across the paint'
$auditMax = 0
if ($StackUsageObjDir -and $records) { $auditMax = ($records | Measure-Object Bytes -Maximum).Maximum }
if ($auditMax -gt 0) {
    Check ([int64]$hdrBytes -ge 3 * $auditMax) "boot stack ($hdrBytes) is at least 3x the largest audited frame ($auditMax)"
}
$bootExe = Join-Path $outputPath 'amd64_boot_stack_test.exe'
& $compiler -std=c++14 -O2 -Wall -Wextra -Werror -idirafter (Join-Path $repoRoot 'kernel\arch\amd64\include') `
    (Join-Path $repoRoot 'tests\amd64_boot_stack_test.cpp') -o $bootExe *> "$bootExe.log"
Check ($LASTEXITCODE -eq 0) 'boot-stack test compiles'
$bootChecks = 0
if (Test-Path -LiteralPath $bootExe) {
    $bootOut = & $bootExe
    $bootSummary = $bootOut | Select-String 'AMD64_BOOT_STACK checks=(\d+) failures=(\d+)' | Select-Object -Last 1
    Check ($LASTEXITCODE -eq 0 -and $null -ne $bootSummary -and $bootSummary.Matches[0].Groups[2].Value -eq '0') 'boot-stack test passes'
    if ($bootSummary) { $bootChecks = [int]$bootSummary.Matches[0].Groups[1].Value; Write-Output $bootSummary.Line }
}
$testChecks += $bootChecks

Write-Output "TEST_CHECKS=$testChecks"
Write-Output "SCRIPT_CHECKS=$($script:checks) SCRIPT_FAILURES=$($script:failures.Count)"
$total = $script:checks + $testChecks
if ($script:failures.Count -eq 0) {
    Write-Output "DOTNET_VM_COMMIT_STACK_HOSTED=PASS total_checks=$total"
    exit 0
}
Write-Output "DOTNET_VM_COMMIT_STACK_HOSTED=FAIL total_checks=$total"
exit 1
