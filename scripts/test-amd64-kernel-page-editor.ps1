param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    # Optional kernel object directory from a real AMD64 build. Checks the
    # page-editor objects (diagnostic lanes) or their absence (stock), and the
    # link-level reachability of the dormant amd64 syscall.cpp PIC path.
    [string]$KernelObjectDirectory,
    # Expect the CPU7D1 diagnostic object in KernelObjectDirectory.
    [switch]$ExpectDiagnostic,
    # Skip the mutation runs.
    [switch]$NoMutations
)

# CPU7D1: transactional AMD64 kernel page editor.
#  1. tests/amd64_kernel_page_editor_test.cpp against the production
#     amd64_kernel_page_editor.h and amd64_boot_page_tables.h, on a tree
#     built by the production loader builder (guideXOSBootLoader/paging.cpp);
#  2. known-bad copies of those headers, each of which must fail;
#  3. optionally, emitted objects of a real kernel build.

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$compiler = Get-Command g++ -ErrorAction Stop
$editorHeader = Join-Path $repoRoot 'kernel\core\include\kernel\amd64_kernel_page_editor.h'
$tablesHeader = Join-Path $repoRoot 'kernel\core\include\kernel\amd64_boot_page_tables.h'
$testSource = Join-Path $repoRoot 'tests\amd64_kernel_page_editor_test.cpp'
$pagingSource = Join-Path $repoRoot 'guideXOSBootLoader\paging.cpp'

function Invoke-Harness([string[]]$includeRoots, [string]$tag) {
    $exe = Join-Path $outputPath "amd64_kernel_page_editor_test$tag.exe"
    $includes = @()
    foreach ($root in $includeRoots) { $includes += @('-I', $root) }
    $compilerArgs = @('-std=c++14', '-O2', '-Wall', '-Wextra', '-Werror') + $includes + @($testSource, $pagingSource, '-o', $exe)
    $cc = @(& $compiler.Source @compilerArgs 2>&1 | ForEach-Object { "$_" })
    if ($LASTEXITCODE -ne 0) { return [pscustomobject]@{ Exit = -1; Output = @('compile failed') + $cc; Compiled = $false } }
    $out = & $exe 2>&1
    return [pscustomobject]@{ Exit = $LASTEXITCODE; Output = $out; Compiled = $true }
}

# 1. Production headers.
$run = Invoke-Harness @($repoRoot) ''
$run.Output | ForEach-Object { Write-Output $_ }
if (-not $run.Compiled -or $run.Exit -ne 0) { throw "Kernel page editor test failed (exit $($run.Exit))" }
$summary = ($run.Output | Select-String 'checks=(\d+) failures=(\d+)').Matches[0]
Write-Output "production: checks=$($summary.Groups[1].Value) failures=$($summary.Groups[2].Value)"

# 2. Mutations. Each entry: header ('editor' or 'tables') and find/replace pairs.
if (-not $NoMutations) {
    $originals = @{
        editor = ([IO.File]::ReadAllText($editorHeader)) -replace "`r`n", "`n"
        tables = ([IO.File]::ReadAllText($tablesHeader)) -replace "`r`n", "`n"
    }
    $nl = "`n"
    $mutations = [ordered]@{
        'no-invlpg-after-apply' = @('editor', @("view.leaf, applied);$nl    ++tx.writes;$nl    p.invalidatePage(p.context, va);$nl    ++tx.invalidations;$nl", "view.leaf, applied);$nl    ++tx.writes;$nl"))
        'invlpg-before-write' = @('editor', @("    p.writeEntry(p.context, view.leaf, applied);$nl    ++tx.writes;$nl    p.invalidatePage(p.context, va);$nl", "    p.invalidatePage(p.context, va);$nl    p.writeEntry(p.context, view.leaf, applied);$nl    ++tx.writes;$nl"))
        'no-invlpg-after-rollback' = @('editor', @("view.leaf, original);$nl    ++tx.writes;$nl    p.invalidatePage(p.context, va);$nl", "view.leaf, original);$nl    ++tx.writes;$nl"))
        'no-invlpg-after-restore' = @('editor', @("view.leaf, tx.originalEntry);$nl    ++tx.writes;$nl    p.invalidatePage(p.context, tx.virtualAddress);$nl", "view.leaf, tx.originalEntry);$nl    ++tx.writes;$nl"))
        'apply-readback-unverified' = @('editor', @('if (detail::entries_equal_except(readback, applied, mayChange)) {', 'if (true || detail::entries_equal_except(readback, applied, mayChange)) {'))
        'rollback-claimed-unverified' = @('editor', @('if (detail::entries_equal_except(rolledBack, original, kAccessed | kDirty)) {', 'if (true || detail::entries_equal_except(rolledBack, original, kAccessed | kDirty)) {'))
        'restore-claimed-unverified' = @('editor', @('if (detail::entries_equal_except(readback, tx.originalEntry, kAccessed | kDirty)) {', 'if (true || detail::entries_equal_except(readback, tx.originalEntry, kAccessed | kDirty)) {'))
        'large-page-not-rejected' = @('editor', @("        if ((entry & kLargeOrPat) != 0u) {$nl            return level == 0u ? Status::AncestorPolicy : Status::LargePage;$nl        }$nl", ''))
        'ancestor-user-allowed' = @('editor', @("if ((entry & kUser) != 0u || (entry & kWritable) == 0u ||", "if ((entry & kWritable) == 0u ||"))
        'frame-not-checked' = @('editor', @("    if ((original & kFrameMask) != expectedFrame) return Status::FrameMismatch;$nl", ''))
        'intervening-overwritten' = @('editor', @('    if (!detail::entries_equal_except(view.entry, tx.appliedEntry, mayChange)) {', '    if (false && !detail::entries_equal_except(view.entry, tx.appliedEntry, mayChange)) {'))
        'active-root-not-checked' = @('editor', @("    if ((p.readCr3(p.context) & kFrameMask) != policy.kernelRoot) return Status::RootMismatch;$nl", "    (void)policy;$nl"))
        'canonical-not-checked' = @('editor', @("    if (!detail::canonical(va)) return Status::NonCanonical;$nl$nl    // Positive", "$nl    // Positive"))
        'region-bound-ignored' = @('editor', @('if (va < r.virtualBase || ((va - r.virtualBase) >> 12) >= r.pageCount) continue;', 'if (va < r.virtualBase) continue;'))
        'current-stack-allowed' = @('editor', @("    if (detail::page_in_stack(va, p.readStackPointer(p.context))) return Status::Protected;$nl", ''))
        'apply-outside-critical-section' = @('editor', @("    detail::CriticalSection cs(p);$nl    const Status mode = detail::check_paging_mode(policy, p);$nl    if (mode != Status::Committed) return mode;$nl    if (op == Operation::ClearWritable", "    const Status mode = detail::check_paging_mode(policy, p);$nl    if (mode != Status::Committed) return mode;$nl    if (op == Operation::ClearWritable"))
        'hole-without-marker' = @('editor', @('applied = (applied & ~kPresent) | kHoleMarker;', 'applied = applied & ~kPresent;'))
        'user-bit-added' = @('editor', @('applied &= ~kWritable;', 'applied = (applied & ~kWritable) | kUser;'), @("        return Status::InvalidArgument;$nl    }$nl$nl    tx = Transaction{};", "        (void)0;$nl    }$nl$nl    tx = Transaction{};"))
        'restore-writes-neighbour' = @('editor', @('p.writeEntry(p.context, view.leaf, tx.originalEntry);', 'p.writeEntry(p.context, view.leaf + 1, tx.originalEntry);'))
        'protected-range-ignored' = @('editor', @("        if (regionProtected) return Status::Protected;$nl", "        (void)regionProtected;$nl"))
        'pcid-allowed' = @('editor', @('(cr4 & kCr4La57) != 0u || (cr4 & kCr4Pcide) != 0u)', '(cr4 & kCr4La57) != 0u)'))
        'table-identity-collision-allowed' = @('editor', @('(physical < policy.imageVirtualEnd && physical + kPageBytes > policy.imageVirtualBase)) {', 'false) {'))
        'write-protect-not-required' = @('editor', @("    if (op == Operation::ClearWritable && (p.readCr0(p.context) & kCr0WriteProtect) == 0u) {$nl        return Status::WriteProtectDisabled;$nl    }$nl", ''))
        'scope-exit-no-restore' = @('editor', @('        if (tx_.state == TxState::Applied) {', '        if (false) {'))
        'restore-ignores-walk' = @('editor', @("        if (view.tables[level] != tx.tables[level]) return Status::InterveningModification;$nl", ''))
        'restore-accepts-dirty' = @('editor', @('    const uint64_t mayChange = tx.operation == Operation::ClearWritable ? kAccessed : 0u;', '    const uint64_t mayChange = tx.operation == Operation::ClearWritable ? (kAccessed | kDirty) : 0u;'))
        'busy-not-checked' = @('editor', @("    if (tx.state == TxState::Applied) return Status::Busy;$nl", ''))
        'unsafe-not-latched' = @('editor', @("    tx.state = TxState::Unsafe;$nl    tx.lastStatus = Status::Unsafe;$nl    return Status::Unsafe;$nl}$nl$nl// Restores", "    tx.state = TxState::Idle;$nl    tx.lastStatus = Status::Unsafe;$nl    return Status::Unsafe;$nl}$nl$nl// Restores"))
        'hole-re-edited' = @('editor', @("    if ((original & kPresent) == 0u) {$nl        return (original & kHoleMarker) != 0u ? Status::AlreadyEdited : Status::LeafNotPresent;$nl    }$nl", ''))
        'user-leaf-accepted' = @('editor', @('if ((original & (kUser | kLargeOrPat |', 'if ((original & (kLargeOrPat |'))
        'global-leaf-accepted' = @('editor', @("kLargeOrPat | kGlobal | kWriteThrough | kCacheDisable |$nl                     kSoftwareLow", "kLargeOrPat | kWriteThrough | kCacheDisable |$nl                     kSoftwareLow"))
        'audit-accepts-unlisted-hole' = @('tables', @("            if (!permitted) { result.status = LeafRangeStatus::UnexpectedHole; return result; }$nl", "            (void)permitted;$nl"))
        'audit-frame-not-checked' = @('tables', @("            if ((leaf & kAddressMask) != expected) {$nl                result.status = LeafRangeStatus::FrameMismatch;", "            if (false) {$nl                result.status = LeafRangeStatus::FrameMismatch;"))
        'audit-hole-marker-ignored' = @('tables', @('if ((leaf & kAuthorizedHoleMarker) == 0 || (leaf & kAddressMask) != expected) {', 'if ((leaf & kAddressMask) != expected) {'))
    }
    $absPaging = ((Join-Path $repoRoot 'guideXOSBootLoader\amd64_boot_paging.h') -replace '\\', '/')
    $mutationResults = @()
    foreach ($name in $mutations.Keys) {
        $spec = $mutations[$name]
        $target = $spec[0]
        $texts = @{ editor = $originals.editor; tables = $originals.tables }
        for ($i = 1; $i -lt $spec.Count; ++$i) {
            $find = $spec[$i][0]; $replace = $spec[$i][1]
            $count = ([regex]::Matches($texts[$target], [regex]::Escape($find))).Count
            if ($count -ne 1) { throw "Mutation $name anchor $i matched $count times" }
            $texts[$target] = $texts[$target].Replace($find, $replace)
        }
        $mutRoot = Join-Path $outputPath "mut-$name"
        $mutDir = Join-Path $mutRoot 'kernel\core\include\kernel'
        New-Item -ItemType Directory -Path $mutDir -Force | Out-Null
        [IO.File]::WriteAllText((Join-Path $mutDir 'amd64_kernel_page_editor.h'), $texts.editor)
        [IO.File]::WriteAllText((Join-Path $mutDir 'amd64_boot_page_tables.h'),
            $texts.tables.Replace('#include "../../../../guideXOSBootLoader/amd64_boot_paging.h"', "#include `"$absPaging`""))
        $m = Invoke-Harness @($mutRoot, $repoRoot) "-$name"
        $failLines = @($m.Output | Where-Object { "$_" -match '^FAIL' }).Count
        $rejected = (-not $m.Compiled) -or ($m.Exit -ne 0)
        $how = if (-not $m.Compiled) { 'compile-error' } elseif ($failLines -gt 0) { "fail-lines=$failLines" } else { "exit=$($m.Exit)" }
        $mutationResults += [pscustomobject]@{ Mutation = $name; Rejected = $rejected; Detail = $how }
        Write-Output ("mutation {0,-34} rejected={1} {2}" -f $name, $rejected, $how)
    }
    $survivors = @($mutationResults | Where-Object { -not $_.Rejected })
    Write-Output "mutations: $($mutationResults.Count - $survivors.Count)/$($mutationResults.Count) rejected"
    if ($survivors.Count -ne 0) { throw "Surviving mutations: $(($survivors | ForEach-Object Mutation) -join ', ')" }
}

# 3. Emitted objects of a real kernel build.
if ($KernelObjectDirectory) {
    $objdump = Get-Command objdump -ErrorAction Stop
    $nm = Get-Command nm -ErrorAction Stop
    $coreDir = Join-Path $KernelObjectDirectory 'core'
    $archDir = Join-Path $KernelObjectDirectory 'arch'
    $diagObject = Join-Path $coreDir 'amd64_kernel_page_editor_diagnostic.o'
    $mainObject = Join-Path $coreDir 'main.o'
    $mainRefs = @(& $nm.Source -u $mainObject | Where-Object { $_ -match 'run_page_editor_diagnostic' })
    if ($ExpectDiagnostic) {
        if (-not (Test-Path $diagObject)) { throw 'Diagnostic lane lacks amd64_kernel_page_editor_diagnostic.o' }
        if ($mainRefs.Count -ne 1) { throw 'Diagnostic lane main.o does not call run_page_editor_diagnostic' }
        $dis = @(& $objdump.Source -d --no-show-raw-insn $diagObject | ForEach-Object { "$_" })
        $diagUndef = @(& $nm.Source -u $diagObject | ForEach-Object { "$_" })
        if (@($diagUndef | Where-Object { $_ -match 'invalidate_tlb_entry' }).Count -ne 1) {
            throw 'Diagnostic object does not call invalidate_tlb_entry'
        }
        # INVLPG itself is in arch.o: kernel::arch::amd64::invalidate_tlb_entry.
        $archDis = @(& $objdump.Source -d --no-show-raw-insn -C (Join-Path $archDir 'arch.o') | ForEach-Object { "$_" })
        $inFunction = $false
        $invlpg = 0
        foreach ($line in $archDis) {
            if ($line -match '^[0-9a-f]+ <(.+)>:$') { $inFunction = $Matches[1] -match 'invalidate_tlb_entry'; continue }
            if ($inFunction -and $line -match '\binvlpg\b') { ++$invlpg }
        }
        $cli = @($dis | Where-Object { $_ -match '\bcli\b' }).Count
        $crWrites = @($dis | Where-Object { $_ -match 'mov\s+%\w+,%cr[0-9]' }).Count
        $msrWrites = @($dis | Where-Object { $_ -match '\bwrmsr\b' }).Count
        $mmio = @($dis | Where-Object { $_ -match '0xfee00' }).Count
        Write-Output "diagnostic object: invlpg=$invlpg cli=$cli cr-writes=$crWrites wrmsr=$msrWrites lapic-constant=$mmio"
        if ($invlpg -lt 1 -or $cli -lt 1) { throw 'Diagnostic object lacks INVLPG or CLI' }
        if ($crWrites -ne 0 -or $msrWrites -ne 0 -or $mmio -ne 0) { throw 'Diagnostic object writes CR/MSR or names the LAPIC page' }
    } else {
        if (Test-Path $diagObject) { throw 'Stock lane contains the page-editor diagnostic object' }
        if ($mainRefs.Count -ne 0) { throw 'Stock lane main.o references run_page_editor_diagnostic' }
        Write-Output 'stock objects: page-editor diagnostic absent, no call site'
    }

    # Dormant amd64 syscall.cpp PIC path: no object other than syscall.o may
    # reference its entry points. The CPU7C3 scan pins its four PIC writes.
    $dormant = @('_ZN6kernel4arch5amd647syscall4initEv', '_ZN6kernel4arch5amd647syscall15init_interruptsEv',
                 '_ZN6kernel4arch5amd647syscall7ack_irqEj', '_ZN6kernel4arch5amd647syscall16handle_interruptEj')
    $callers = @()
    foreach ($obj in @(Get-ChildItem -Recurse -Filter *.o -Path $KernelObjectDirectory)) {
        if ($obj.Name -eq 'syscall.o') { continue }
        $undef = @(& $nm.Source -u $obj.FullName 2>$null | ForEach-Object { "$_" })
        foreach ($sym in $dormant) { if ($undef -match [regex]::Escape($sym)) { $callers += "$($obj.Name):$sym" } }
    }
    Write-Output "dormant syscall.cpp PIC path: external references=$($callers.Count)"
    if ($callers.Count -ne 0) { throw "Dormant syscall PIC entry points are referenced: $($callers -join ', ')" }
}
