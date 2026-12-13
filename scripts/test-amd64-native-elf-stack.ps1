param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    # Optional kernel object directory from a real AMD64 build: checks that the
    # runtime stack slot is linked and used, and whether the opt-in diagnostic
    # is present.
    [string]$KernelObjectDirectory,
    # Optional linked kernel (kernel.elf) for the slot's linked addresses.
    [string]$KernelBinary,
    # Expect the CPU7D3 RUNTIME_STACK_DIAGNOSTIC objects in KernelObjectDirectory.
    [switch]$ExpectDiagnostic,
    [switch]$NoMutations
)

# CPU7D3: guarded Native ELF runtime stack slot.
#  1. tests/amd64_native_elf_stack_test.cpp against the production
#     amd64_native_elf_stack.h over the production page editor, on a tree
#     built by the production loader builder;
#  2. known-bad copies of the slot header, each of which must fail a check;
#  3. source-order gate: the #PF guard classification precedes every
#     recovery decision in gxos_native_exception_dispatch;
#  4. optionally, emitted objects and the linked kernel of a real build.

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$compiler = Get-Command g++ -ErrorAction Stop
$slotHeader = Join-Path $repoRoot 'kernel\core\include\kernel\amd64_native_elf_stack.h'
$testSource = Join-Path $repoRoot 'tests\amd64_native_elf_stack_test.cpp'
$pagingSource = Join-Path $repoRoot 'guideXOSBootLoader\paging.cpp'

function Invoke-Harness([string[]]$includeRoots, [string]$tag) {
    $exe = Join-Path $outputPath "amd64_native_elf_stack_test$tag.exe"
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
if (-not $run.Compiled -or $run.Exit -ne 0) { throw "Native ELF runtime stack test failed (exit $($run.Exit))" }
$summary = ($run.Output | Select-String 'checks=(\d+) failures=(\d+)').Matches[0]
Write-Output "production: checks=$($summary.Groups[1].Value) failures=$($summary.Groups[2].Value)"

# 2. Mutations of the slot header (one find/replace each; the anchor must match once).
if (-not $NoMutations) {
    $original = ([IO.File]::ReadAllText($slotHeader)) -replace "`r`n", "`n"
    $nl = "`n"
    $mutations = [ordered]@{
        'usable-capacity-halved' = @('constexpr uint64_t kUsableBytes = 128u * 1024u;', 'constexpr uint64_t kUsableBytes = 64u * 1024u;')
        'no-shadow-space' = @('constexpr uint64_t kShadowSpaceBytes = 32u;', 'constexpr uint64_t kShadowSpaceBytes = 0u;')
        'entry-rsp-unaligned' = @('return (stackTop & ~(kStackAlignment - 1u)) - kShadowSpaceBytes;', 'return stackTop - 8u - kShadowSpaceBytes;')
        'alignment-not-checked' = @("        return PlanStatus::Misaligned;$nl", "        (void)0;$nl")
        'overflow-not-checked' = @("    if (in.guardBase > ~0ull - kSlotBytes || in.stackBase > ~0ull - kUsableBytes ||$nl        in.stackTop < in.stackBase) {", "    if (false) {")
        'adjacency-not-checked' = @("    if (in.guardBase + kGuardBytes != in.stackBase) return PlanStatus::NotAdjacent;$nl", '')
        'capacity-not-checked' = @("    if (in.stackTop - in.stackBase != kUsableBytes) return PlanStatus::WrongCapacity;$nl", '')
        'slot-may-be-data' = @('if (in.guardBase < in.bssStart || in.stackTop > in.imageEnd)', 'if (in.stackTop > in.imageEnd)')
        'slot-may-cross-image-end' = @('if (in.guardBase < in.bssStart || in.stackTop > in.imageEnd)', 'if (in.guardBase < in.bssStart)')
        'shared-allocation-not-checked' = @("            return PlanStatus::SharedAllocation;$nl", "            (void)0;$nl")
        'inverted-foreign-accepted' = @("        if (r.end < r.base) return PlanStatus::InvalidImage;$nl", '')
        'guard-frame-unrelocated' = @('out.guardPhysical = in.kernelPhysical + (in.guardBase - in.imageBase);', 'out.guardPhysical = in.kernelPhysical + in.guardBase;')
        'region-allows-writable-edit' = @('        page_editor::kAllowClearPresent};', '        page_editor::kAllowClearPresent | page_editor::kAllowClearWritable};')
        'region-three-pages' = @('in.guardBase, kGuardPages, out.guardPhysical', 'in.guardBase, kGuardPages - 1u, out.guardPhysical')
        'holes-miss-last-page' = @("    for (uint32_t p = 0; p < kGuardPages; ++p) {$nl        out.holes[p]", "    for (uint32_t p = 0; p + 1u < kGuardPages; ++p) {$nl        out.holes[p]")
        'in-slot-excludes-guard' = @('return plan.valid && address >= plan.guardBase && address < plan.stackTop;', 'return plan.valid && address >= plan.stackBase && address < plan.stackTop;')
        'classify-includes-stack' = @('address - slot.plan.guardBase < kGuardBytes;', 'address - slot.plan.guardBase <= kGuardBytes;')
        'classify-when-not-held' = @("    return (slot.state == SlotState::GuardActive || slot.state == SlotState::InUse) &&$nl           slot.plan.valid && address >= slot.plan.guardBase", '    return slot.plan.valid && address >= slot.plan.guardBase')
        'acquire-not-exclusive' = @("    if (slot.state != SlotState::Reserved) return Result::Busy;$nl", '')
        'policy-not-bound' = @('if (owner == 0u || !policy_bound(slot, policy)) return Result::InvalidArgument;', 'if (owner == 0u) return Result::InvalidArgument;')
        'acquire-root-not-checked' = @("            ++slot.rejections;$nl            return Result::WrongAddressSpace;", "            (void)0;")
        'precheck-usable-skipped' = @("        !detail::usable_intact(slot, policy, p)) {$nl        ++slot.rejections;$nl        return Result::VerifyFailed;", "        false) {$nl        ++slot.rejections;$nl        return Result::VerifyFailed;")
        'usable-frame-not-checked' = @('            (e & page_editor::kFrameMask) != slot.plan.stackPhysical + i * page_editor::kPageBytes) {', '            false) {')
        'no-rollback-on-reject' = @("        if (detail::restore_holes(slot, h, policy, p) != Result::Ok) return Result::Unsafe;$nl", '')
        'unsafe-apply-continues' = @("        if (s == page_editor::Status::Unsafe) {$nl            slot.state = SlotState::Unsafe;$nl            return Result::Unsafe;$nl        }$nl", '')
        'restore-result-ignored' = @("        if (s != page_editor::Status::Restored) {$nl            slot.lastEditorStatus = s;", "        if (false) {$nl            slot.lastEditorStatus = s;")
        'post-install-verify-skipped' = @("    if (!detail::holes_intact(slot, policy, p) || !detail::usable_intact(slot, policy, p) ||$nl        !detail::neighbours_unchanged(slot, policy, p)) {$nl        ++slot.rejections;", "    if (false) {$nl        ++slot.rejections;")
        'neighbour-check-ignores-entry' = @('    return (below & ~kAccessedDirty) == (slot.neighbourBelow & ~kAccessedDirty) &&', '    return true || (below & ~kAccessedDirty) == (slot.neighbourBelow & ~kAccessedDirty) ||')
        'generation-not-advanced' = @("    ++slot.generation;$nl", '')
        'lease-generation-ignored' = @('return lease.generation != 0u && lease.generation == slot.generation && lease.owner == slot.owner &&', 'return lease.generation != 0u && lease.owner == slot.owner &&')
        'lease-owner-ignored' = @('lease.generation == slot.generation && lease.owner == slot.owner &&', 'lease.generation == slot.generation &&')
        'enter-before-active' = @("    if (slot.state != SlotState::GuardActive || lease.state != LeaseState::GuardActive) {$nl        return Result::NotActive;$nl    }$nl", '')
        'double-release-allowed' = @("    if (lease.state == LeaseState::Released) return Result::DoubleRelease;$nl    if (lease.state == LeaseState::None", "    if (lease.state == LeaseState::None")
        'release-on-slot-stack' = @("    if (in_slot(slot.plan, p.readStackPointer(p.context))) return Result::StackPointerInSlot;$nl", '')
        'release-live-continuation' = @('    if (recoveryRsp != 0u && in_slot(slot.plan, recoveryRsp)) return Result::LiveContinuation;', '    if (false && recoveryRsp != 0u && in_slot(slot.plan, recoveryRsp)) return Result::LiveContinuation;')
        'release-root-not-checked' = @("            return Result::WrongAddressSpace;$nl        }$nl    }$nl    if (!detail::holes_intact(slot, policy, p)) {", "            (void)0;$nl        }$nl    }$nl    if (!detail::holes_intact(slot, policy, p)) {")
        'release-keeps-owner' = @("    slot.owner = 0u;$nl", '')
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
        # The mutated header includes the unmutated editor and guard plan beside it.
        foreach ($h in @('amd64_kernel_page_editor.h', 'amd64_boot_page_tables.h', 'amd64_kernel_guard_pages.h')) {
            $src = [IO.File]::ReadAllText((Join-Path $repoRoot "kernel\core\include\kernel\$h"))
            $absPaging = ((Join-Path $repoRoot 'guideXOSBootLoader\amd64_boot_paging.h') -replace '\\', '/')
            [IO.File]::WriteAllText((Join-Path $mutDir $h),
                $src.Replace('#include "../../../../guideXOSBootLoader/amd64_boot_paging.h"', "#include `"$absPaging`""))
        }
        [IO.File]::WriteAllText((Join-Path $mutDir 'amd64_native_elf_stack.h'), $text)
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

# 3. Source order in the production dispatcher: no recovery before guard classification.
$dispatchSource = [IO.File]::ReadAllText((Join-Path $repoRoot 'kernel\core\native_elf_baremetal.cpp'))
$dispatchStart = $dispatchSource.IndexOf('extern "C" uint64_t gxos_native_exception_dispatch(')
$dispatchEnd = $dispatchSource.IndexOf('static void initialize_host_table(', $dispatchStart)
if ($dispatchStart -lt 0 -or $dispatchEnd -lt 0) { throw 'dispatcher not found' }
$dispatch = $dispatchSource.Substring($dispatchStart, $dispatchEnd - $dispatchStart)
$guardAt = $dispatch.IndexOf('memory::guard_pages::report_if_guard_hit("page-fault"')
$recoverAt = $dispatch.IndexOf('return kExceptionDispositionRecover;')
$irqAt = $dispatch.IndexOf('if (gxos_amd64_irq_depth != 0)')
$recoverCount = ([regex]::Matches($dispatch, 'return kExceptionDispositionRecover;')).Count
$order = "dispatch guard-classify-at=$guardAt irq-gate-at=$irqAt recover-at=$recoverAt recover-returns=$recoverCount"
Write-Output $order
$order | Set-Content (Join-Path $outputPath 'dispatch-order.txt')
if ($guardAt -lt 0 -or $recoverAt -lt 0 -or $guardAt -gt $recoverAt -or $irqAt -gt $recoverAt -or $recoverCount -ne 1) {
    throw 'a recovery path precedes the guard classification or the IRQ gate'
}
$launch = $dispatchSource.Substring($dispatchSource.IndexOf('static bool run_package(Package* package) {'))
$launch = $launch.Substring(0, $launch.IndexOf('bool launch(const char* appName) {'))
if ($launch -match 'new uint8_t\[kRuntimeStackBytes\]' -or $launch -match 'delete\[\] runtime\.stack') {
    throw 'run_package still allocates or frees the runtime stack on the heap'
}

# 4. Emitted objects and the linked kernel.
if ($KernelObjectDirectory) {
    $nm = (Get-Command nm -ErrorAction Stop).Source
    $obj = [System.IO.Path]::GetFullPath($KernelObjectDirectory)
    $diagAsm = Join-Path $obj 'arch\runtime_stack_diagnostic.o'
    $undefElf = @(& $nm -u (Join-Path $obj 'core\native_elf_baremetal.o') | ForEach-Object { "$_".Trim() })
    $undefIs = @(& $nm -u (Join-Path $obj 'arch\interrupt_stacks.o') | ForEach-Object { "$_".Trim() })
    $acquire = @($undefElf | Where-Object { $_ -match 'guard_pages21runtime_stack_acquire' }).Count
    $enter = @($undefElf | Where-Object { $_ -match 'guard_pages19runtime_stack_enter' }).Count
    $release = @($undefElf | Where-Object { $_ -match 'guard_pages21runtime_stack_release' }).Count
    $owns = @($undefIs | Where-Object { $_ -match 'guard_pages18runtime_stack_owns' }).Count
    $callDis = & objdump -d --no-show-raw-insn (Join-Path $obj 'arch\native_elf_call.o')
    $shadow = @($callDis | Where-Object { $_ -match 'sub\s+\$0x20,%rsp' }).Count
    $pushf = @($callDis | Where-Object { $_ -match '\spushf' }).Count
    $popf = @($callDis | Where-Object { $_ -match '\spopf' }).Count
    $slotSyms = @(& $nm (Join-Path $obj 'arch\native_elf_call.o') | Where-Object { $_ -match 'gxos_native_runtime_stack_(guard|bottom|top)$' })
    $diagCalls = @(& $nm -u (Join-Path $obj 'core\main.o') | Where-Object { "$_" -match 'run_runtime_stack_diagnostic' }).Count
    $diagPresent = Test-Path $diagAsm
    $lines = @(
        "objects=$obj",
        "native_elf_baremetal.o acquire=$acquire enter=$enter release=$release interrupt_stacks.o owns=$owns",
        "native_elf_call.o home-space(sub 0x20)=$shadow pushfq=$pushf popfq=$popf slot-symbols=$($slotSyms.Count)",
        "diagnostic-object=$(if ($diagPresent) { 'present' } else { 'absent' }) main-calls-diagnostic=$diagCalls"
    )
    if ($KernelBinary) {
        $syms = @{}
        foreach ($l in @(& $nm (Resolve-Path $KernelBinary).Path)) {
            if ("$l" -match '^([0-9a-fA-F]+)\s+\S\s+(gxos_native_runtime_stack_(guard|bottom|top)|__bss_start|g_kernelHeap\S*)$') {
                $syms[$Matches[2]] = [Convert]::ToUInt64($Matches[1], 16)
            }
        }
        $g = $syms['gxos_native_runtime_stack_guard']; $b = $syms['gxos_native_runtime_stack_bottom']; $t = $syms['gxos_native_runtime_stack_top']
        $lines += "linked guard=0x{0:X} bottom=0x{1:X} top=0x{2:X} bss-start=0x{3:X} guard-bytes=0x{4:X} usable-bytes=0x{5:X} aligned={6}" -f `
            $g, $b, $t, $syms['__bss_start'], ($b - $g), ($t - $b), (($g % 4096) -eq 0 -and ($b % 4096) -eq 0 -and ($t % 4096) -eq 0)
        if (($b - $g) -ne 16384 -or ($t - $b) -ne 131072 -or ($g % 4096) -ne 0 -or $g -lt $syms['__bss_start']) {
            throw 'linked runtime stack slot has the wrong shape'
        }
    }
    $lines | ForEach-Object { Write-Output $_ }
    $lines | Set-Content (Join-Path $outputPath 'objects.txt')
    if ($acquire -ne 1 -or $enter -ne 1 -or $release -ne 1 -or $owns -ne 1) { throw 'runtime stack slot not wired into every call site' }
    if ($shadow -ne 2) { throw 'trampoline does not reserve home space before both calls' }
    if ($pushf -ne 1 -or $popf -ne 1) { throw 'trampoline does not save and restore the caller RFLAGS on the fault path' }
    if ($slotSyms.Count -ne 3) { throw 'runtime stack slot symbols missing' }
    if ($ExpectDiagnostic) {
        if (-not $diagPresent -or $diagCalls -ne 1) { throw 'diagnostic expected but not linked/called' }
    } elseif ($diagPresent -or $diagCalls -ne 0) {
        throw 'stock build contains the runtime stack diagnostic'
    }
}
