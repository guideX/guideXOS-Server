param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    # Optional kernel object directory from a real AMD64 build: checks that
    # the guard module is linked and called, and whether the opt-in
    # diagnostic is present.
    [string]$KernelObjectDirectory,
    # Expect the CPU7D2 GUARD_PAGE_DIAGNOSTIC objects in KernelObjectDirectory.
    [switch]$ExpectDiagnostic,
    [switch]$NoMutations
)

# CPU7D2: AMD64 kernel stack guard pages.
#  1. tests/amd64_kernel_guard_pages_test.cpp against the production
#     amd64_kernel_guard_pages.h over the production page editor, on a tree
#     built by the production loader builder;
#  2. known-bad copies of the guard header, each of which must fail;
#  3. optionally, emitted objects of a real kernel build.

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$compiler = Get-Command g++ -ErrorAction Stop
$guardHeader = Join-Path $repoRoot 'kernel\core\include\kernel\amd64_kernel_guard_pages.h'
$testSource = Join-Path $repoRoot 'tests\amd64_kernel_guard_pages_test.cpp'
$pagingSource = Join-Path $repoRoot 'guideXOSBootLoader\paging.cpp'

function Invoke-Harness([string[]]$includeRoots, [string]$tag) {
    $exe = Join-Path $outputPath "amd64_kernel_guard_pages_test$tag.exe"
    $includes = @()
    foreach ($root in $includeRoots) { $includes += @('-I', $root) }
    $compilerArgs = @('-std=c++14', '-O2', '-Wall', '-Wextra', '-Werror') + $includes + @($testSource, $pagingSource, '-o', $exe)
    $cc = @(& $compiler.Source @compilerArgs 2>&1 | ForEach-Object { "$_" })
    if ($LASTEXITCODE -ne 0) { return [pscustomobject]@{ Exit = -1; Output = @('compile failed') + $cc; Compiled = $false } }
    $out = & $exe 2>&1
    return [pscustomobject]@{ Exit = $LASTEXITCODE; Output = $out; Compiled = $true }
}

# 1. Production header.
$run = Invoke-Harness @($repoRoot) ''
$run.Output | ForEach-Object { Write-Output $_ }
if (-not $run.Compiled -or $run.Exit -ne 0) { throw "Kernel guard-page test failed (exit $($run.Exit))" }
$summary = ($run.Output | Select-String 'checks=(\d+) failures=(\d+)').Matches[0]
Write-Output "production: checks=$($summary.Groups[1].Value) failures=$($summary.Groups[2].Value)"

# 2. Mutations of the guard header (one find/replace each; the anchor must match once).
if (-not $NoMutations) {
    $original = ([IO.File]::ReadAllText($guardHeader)) -replace "`r`n", "`n"
    $nl = "`n"
    $mutations = [ordered]@{
        'adjacency-not-checked' = @("        if (!adjacent) return PlanStatus::NotAdjacent;$nl", "        (void)adjacent;$nl")
        'trailing-treated-as-below' = @('const bool adjacent = i == kInterruptTrailingGuard ? base == s.top', 'const bool adjacent = false ? base == s.top')
        'guard-may-be-data' = @('if (base < in.bssStart || base >= in.imageEnd', 'if (base >= in.imageEnd')
        'guard-may-cross-image-end' = @(' || kGuardBytes > in.imageEnd - base) {', ') {')
        'guard-overlap-not-checked' = @("                return PlanStatus::Overlap;$nl", "                (void)0;$nl")
        'stack-overlap-not-checked' = @("                return PlanStatus::OverlapsStack;$nl", "                (void)0;$nl")
        'alignment-not-checked' = @("            return PlanStatus::Misaligned;$nl", "            (void)0;$nl")
        'region-frame-unrelocated' = @('in.kernelPhysical + (base - in.imageBase), guard_class(i),', 'in.kernelPhysical + base, guard_class(i),')
        'region-allows-writable-edit' = @('            page_editor::kAllowClearPresent};', '            page_editor::kAllowClearPresent | page_editor::kAllowClearWritable};')
        'region-one-page' = @('base, kGuardPages, in.kernelPhysical', 'base, 1u, in.kernelPhysical')
        'holes-miss-last-page' = @('for (uint32_t p = 0; p < kGuardPages; ++p) {', 'for (uint32_t p = 0; p + 1u < kGuardPages; ++p) {')
        'guard-one-page' = @('constexpr uint64_t kGuardPages = 4;', 'constexpr uint64_t kGuardPages = 1;')
        'step-limit-equals-guard' = @('constexpr uint64_t kMaxStackStepBytes = kGuardBytes - 1024u;', 'constexpr uint64_t kMaxStackStepBytes = kGuardBytes;')
        'classify-includes-next-byte' = @('address - plan.guardBase[i] < kGuardBytes) return i;', 'address - plan.guardBase[i] <= kGuardBytes) return i;')
        'classify-invalid-plan' = @("    if (!plan.valid) return kGuardCount;$nl    for", "    for")
        'plan-valid-on-failure' = @("    out = Plan{};$nl", "    out = Plan{};$nl    out.valid = true;$nl")
        'no-rollback-on-reject' = @("        for (uint32_t k = h; k-- > 0;) {", "        for (uint32_t k = 0; k-- > 0;) {")
        'rollback-result-ignored' = @("            if (page_editor::restore(txs[k], policy, p) != Status::Restored) {", "            if (false && page_editor::restore(txs[k], policy, p) != Status::Restored) {")
        'unsafe-apply-continues' = @("        if (s == Status::Unsafe) return r;$nl", '')
        'live-transactions-not-refused' = @("        if (txs[h].state != page_editor::TxState::Idle) return r;$nl", '')
        'policy-regions-not-bound' = @('if (!plan.valid || policy.regions != plan.regions || policy.regionCount != kGuardCount) return r;', 'if (!plan.valid) return r;')
        'verify-ignores-entry' = @('            view.entry != tx.appliedEntry || view.leafIndex != tx.leafIndex) {', '            view.leafIndex != tx.leafIndex) {')
        'verify-ignores-state' = @('if (tx.state != page_editor::TxState::Applied || tx.virtualAddress != plan.holes[h] ||', 'if (tx.virtualAddress != plan.holes[h] ||')
        'verify-ignores-tables' = @("            if (view.tables[level] != tx.tables[level]) return h;$nl", '')
        'separator-class-wrong' = @('return (id >= kExceptionGuard && id <= kInterruptTrailingGuard)', 'return (id >= kExceptionGuard && id < kInterruptTrailingGuard)')
    }
    $mutationResults = @()
    foreach ($name in $mutations.Keys) {
        $text = $original
        $find = $mutations[$name][0]; $replace = $mutations[$name][1]
        $count = ([regex]::Matches($text, [regex]::Escape($find))).Count
        if ($count -ne 1) { throw "Mutation $name anchor matched $count times" }
        $text = $text.Replace($find, $replace)
        $mutRoot = Join-Path $outputPath "mut-$name"
        $mutDir = Join-Path $mutRoot 'kernel\core\include\kernel'
        New-Item -ItemType Directory -Path $mutDir -Force | Out-Null
        # The mutated header includes the unmutated editor beside it.
        foreach ($h in @('amd64_kernel_page_editor.h', 'amd64_boot_page_tables.h')) {
            $src = [IO.File]::ReadAllText((Join-Path $repoRoot "kernel\core\include\kernel\$h"))
            $absPaging = ((Join-Path $repoRoot 'guideXOSBootLoader\amd64_boot_paging.h') -replace '\\', '/')
            [IO.File]::WriteAllText((Join-Path $mutDir $h),
                $src.Replace('#include "../../../../guideXOSBootLoader/amd64_boot_paging.h"', "#include `"$absPaging`""))
        }
        [IO.File]::WriteAllText((Join-Path $mutDir 'amd64_kernel_guard_pages.h'), $text)
        $m = Invoke-Harness @($mutRoot, $repoRoot) "-$name"
        $failLines = @($m.Output | Where-Object { "$_" -match '^FAIL' }).Count
        $rejected = (-not $m.Compiled) -or ($m.Exit -ne 0)
        $how = if (-not $m.Compiled) { 'compile-error' } elseif ($failLines -gt 0) { "fail-lines=$failLines" } else { "exit=$($m.Exit)" }
        $mutationResults += [pscustomobject]@{ Mutation = $name; Rejected = $rejected; Detail = $how }
        Write-Output ("mutation {0,-32} rejected={1} {2}" -f $name, $rejected, $how)
    }
    $survivors = @($mutationResults | Where-Object { -not $_.Rejected })
    $compileOnly = @($mutationResults | Where-Object { $_.Detail -eq 'compile-error' })
    Write-Output "mutations: $($mutationResults.Count - $survivors.Count)/$($mutationResults.Count) rejected compile-errors=$($compileOnly.Count)"
    if ($survivors.Count -ne 0) { throw "Surviving mutations: $(($survivors | ForEach-Object Mutation) -join ', ')" }
    if ($compileOnly.Count -ne 0) { throw "Mutations rejected only by compile error: $(($compileOnly | ForEach-Object Mutation) -join ', ')" }
    $mutationResults | ConvertTo-Json | Set-Content (Join-Path $outputPath 'mutations.json')
}

# 3. Emitted objects.
if ($KernelObjectDirectory) {
    $nm = (Get-Command nm -ErrorAction Stop).Source
    $obj = [System.IO.Path]::GetFullPath($KernelObjectDirectory)
    $guardObj = Join-Path $obj 'core\amd64_kernel_guard_pages.o'
    $diagObj = Join-Path $obj 'core\amd64_guard_page_diagnostic.o'
    $diagAsm = Join-Path $obj 'arch\guard_page_diagnostic.o'
    if (-not (Test-Path $guardObj)) { throw "guard module not built: $guardObj" }
    $undef = @{}
    foreach ($o in @('core\interrupts.o', 'core\main.o', 'core\native_elf_baremetal.o', 'arch\interrupt_stacks.o')) {
        $undef[$o] = @(& $nm -u (Join-Path $obj $o) | ForEach-Object { "$_".Trim() })
    }
    $install = @($undef['core\interrupts.o'] | Where-Object { $_ -match 'guard_pages15install_at_boot' }).Count
    $setImage = @($undef['core\main.o'] | Where-Object { $_ -match 'guard_pages14set_boot_image' }).Count
    $pfHook = @($undef['core\native_elf_baremetal.o'] | Where-Object { $_ -match 'guard_pages19report_if_guard_hit' }).Count
    $dfHook = @($undef['arch\interrupt_stacks.o'] | Where-Object { $_ -match 'guard_pages19report_if_guard_hit' }).Count
    $diagPresent = (Test-Path $diagObj) -and (Test-Path $diagAsm)
    $diagAbsent = -not (Test-Path $diagObj) -and -not (Test-Path $diagAsm)
    $mainCallsDiag = @($undef['core\main.o'] | Where-Object { $_ -match 'run_guard_page_diagnostic' }).Count
    $dis = & objdump -d --no-show-raw-insn $guardObj
    $crWrites = @($dis | Where-Object { $_ -match 'mov\s+%r\w+,%cr\d' }).Count
    $wrmsr = @($dis | Where-Object { $_ -match '\swrmsr' }).Count
    $invlpg = @(& objdump -d --no-show-raw-insn (Join-Path $obj 'arch\arch.o') | Where-Object { $_ -match '\sinvlpg' }).Count
    $guardCallsInvalidate = @(& $nm -u $guardObj | Where-Object { "$_" -match 'invalidate_tlb_entry' }).Count
    $lines = @(
        "objects=$obj",
        "install-call(interrupts.o)=$install set-image-call(main.o)=$setImage pf-hook(native_elf_baremetal.o)=$pfHook df-hook(interrupt_stacks.o)=$dfHook",
        "guard-object cr-writes=$crWrites wrmsr=$wrmsr calls-invalidate_tlb_entry=$guardCallsInvalidate arch.o-invlpg=$invlpg",
        "diagnostic-objects=$(if ($diagPresent) { 'present' } elseif ($diagAbsent) { 'absent' } else { 'PARTIAL' }) main-calls-diagnostic=$mainCallsDiag"
    )
    $lines | ForEach-Object { Write-Output $_ }
    $lines | Set-Content (Join-Path $outputPath 'objects.txt')
    if ($install -ne 1 -or $setImage -ne 1 -or $pfHook -ne 1 -or $dfHook -ne 1) { throw 'guard module not wired into every call site' }
    if ($crWrites -ne 0 -or $wrmsr -ne 0) { throw 'guard module writes a CR or an MSR' }
    if ($guardCallsInvalidate -ne 1 -or $invlpg -lt 1) { throw 'guard module does not reach INVLPG through invalidate_tlb_entry' }
    if ($ExpectDiagnostic) {
        if (-not $diagPresent -or $mainCallsDiag -ne 1) { throw 'diagnostic expected but not linked/called' }
    } elseif (-not $diagAbsent -or $mainCallsDiag -ne 0) {
        throw 'stock build contains the guard-page diagnostic'
    }
}
