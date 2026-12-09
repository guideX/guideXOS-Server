#Requires -Version 7.0
# DOTNET_RECOVERY3-R2 hosted qualification of the CPU7C2 exception-entry port.
#
# Adapted from CPU Improvements CPU7C2 95065ba2 scripts/test-amd64-exception-entry.ps1.
# Kept: assembly of the production exception_entry.asm into a CPL3 harness,
# the CPU7C1/CPU7C2 runtime groups, the emitted/linked assembly checks and
# the nine CPU7C2 mutants. Added for .NET:
#   * the legacy production page_fault_stub, extracted verbatim from
#     kernel/core/interrupts.cpp and executed beside the new stub_14 path;
#   * the real kernel dispatch policy and its NativeAOT expected-PF cases;
#   * equivalence with the upstream frame headers (CPU7C2 native_elf_fault.h
#     and Main S22R29 amd64_exception_contract.h) when those checkouts exist;
#   * feature-gate checks (Makefile and NASM), source gates (no CPL3 entry,
#     no 0x80 gate), protected NativeAOT paths, and built-artifact checks;
#   * dispatch-policy mutants.
# Hosted CPL3 execution of real assembly is not processor exception delivery.
param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    [string]$ProductionObjDir,
    [string]$PortObjDir,
    [string]$ProductionKernel,
    [string]$PortKernel,
    [string]$CpuImprovementsRoot = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'guideXOSServer_CPU_IMPROVEMENTS'),
    [string]$MainRoot = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'guideXOSServer'),
    [string]$BaseRevision = '7431fe28c15b2f3e3b482bac9a907ad0a1a7d1f3',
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
$assembler = (Get-Command nasm -ErrorAction Stop).Source
$objdump = (Get-Command objdump -ErrorAction Stop).Source
$nm = (Get-Command nm -ErrorAction Stop).Source

$entrySource = Join-Path $repoRoot 'kernel\arch\amd64\exception_entry.asm'
$probeSource = Join-Path $repoRoot 'tests\amd64_exception_entry_probe.asm'
$testSource = Join-Path $repoRoot 'tests\amd64_exception_entry_test.cpp'
$interruptsSource = Join-Path $repoRoot 'kernel\core\interrupts.cpp'
$syscallSource = Join-Path $repoRoot 'kernel\arch\amd64\syscall.cpp'
$probeObject = Join-Path $outputPath 'exception_entry_probe.obj'
$legacyAsm = Join-Path $outputPath 'legacy_page_fault_stub.S'
$legacyObject = Join-Path $outputPath 'legacy_page_fault_stub.o'

# ---------------------------------------------------------------- 1. gates in the asm
$refused = & $assembler -f win64 $entrySource -o (Join-Path $outputPath 'refused.obj') 2>&1
Check ($LASTEXITCODE -ne 0 -and (($refused -join "`n") -match 'EXCEPTION_ENTRY_PORT=1')) 'exception_entry.asm refuses to assemble without GXOS_ENABLE_EXCEPTION_ENTRY_PORT'

# ---------------------------------------------------------------- 2. legacy page_fault_stub
# Extract the MinGW (Microsoft x64) variant exactly as compiled into the
# production kernel: the asm( ... ) block that follows the first
# '".global page_fault_stub\n"' line.
$srcLines = Get-Content -LiteralPath $interruptsSource
$start = -1
for ($i = 0; $i -lt $srcLines.Count; $i++) {
    if ($srcLines[$i] -match '^\s*"\.global page_fault_stub\\n"\s*$') { $start = $i; break }
}
Check ($start -gt 0 -and $srcLines[$start - 1] -match '^asm\($' -and $srcLines[$start - 2] -match 'defined\(__MINGW32__\)') 'legacy page_fault_stub (MinGW variant) located'
$legacyBody = New-Object System.Collections.Generic.List[string]
for ($i = $start; $i -lt $srcLines.Count; $i++) {
    $line = $srcLines[$i]
    if ($line -match '^\);') { break }
    if ($line -match '^\s*//') { continue }
    if ($line -match '^\s*"(.*)\\n"\s*$') { $legacyBody.Add($Matches[1]) } else { throw "unexpected line in page_fault_stub: $line" }
}
$expectedLegacy = @(
    '.global page_fault_stub', 'page_fault_stub:',
    '    push %rax', '    push %rcx', '    push %rdx', '    push %rsi', '    push %rdi',
    '    push %r8', '    push %r9', '    push %r10', '    push %r11',
    '    sub $40, %rsp', '    mov 112(%rsp), %rdx', '    mov 120(%rsp), %r8', '    mov 136(%rsp), %r9',
    '    mov $14, %ecx', '    call exception_dispatch', '    add $40, %rsp',
    '    test %rax, %rax', '    jz 1f', '    mov %rax, 80(%rsp)',
    '    pop %r11', '    pop %r10', '    pop %r9', '    pop %r8', '    pop %rdi', '    pop %rsi',
    '    pop %rdx', '    pop %rcx', '    pop %rax', '    add $8, %rsp', '    iretq',
    '1:', '    cli', '2:', '    hlt', '    jmp 2b')
Check ((($legacyBody -join "`n") -eq ($expectedLegacy -join "`n"))) 'legacy page_fault_stub text equals the RECOVERY3-R1 production stub'
$legacyText = ".text`n" + ($legacyBody -join "`n") + "`n.global gxos_test_legacy_pf_end`ngxos_test_legacy_pf_end:`n    int3`n"
[IO.File]::WriteAllText($legacyAsm, $legacyText)
& $compiler -c $legacyAsm -o $legacyObject
if ($LASTEXITCODE -ne 0) { throw "legacy page_fault_stub did not assemble" }

$syscallText = Get-Content -Raw -LiteralPath $syscallSource
Check ($syscallText -match '(?s)case 14:.*?fault_addr = read_cr2\(\);\s*#endif\s*uint64_t resume_rip = 0;\s*if \(kernel::interrupts::dispatch_expected_page_fault\(\s*fault_addr, error_code, rip, &resume_rip\)\) \{\s*return resume_rip;\s*\}\s*handle_page_fault\(error_code, fault_addr\);') 'legacy exception_dispatch case 14 has the shape the harness mirrors'
Check ($syscallText -match '(?s)void handle_page_fault\(.*?while \(1\) \{ halt\(\); \}') 'legacy handle_page_fault halts'

# ---------------------------------------------------------------- 3. harness
& $assembler -f win64 $probeSource -o $probeObject
if ($LASTEXITCODE -ne 0) { throw "NASM probe failed with exit code $LASTEXITCODE" }

function Invoke-Harness([string]$entryAsm, [string]$tag, [string]$includeFirst) {
    $entryObject = Join-Path $outputPath "exception_entry$tag.obj"
    $exe = Join-Path $outputPath "amd64_exception_entry_test$tag.exe"
    & $assembler -f win64 -DGXOS_ENABLE_EXCEPTION_ENTRY_PORT $entryAsm -o $entryObject
    if ($LASTEXITCODE -ne 0) { throw "NASM exception_entry$tag failed with exit code $LASTEXITCODE" }
    $includes = @()
    if ($includeFirst) { $includes += @('-I', $includeFirst) }
    $includes += @('-I', $repoRoot)
    $compilerArgs = @(
        '-std=c++14', '-O2', '-Wall', '-Wextra', '-Werror', '-DGXOS_BARE_METAL',
        '-mno-red-zone', '-fno-exceptions', '-fno-rtti') + $includes + @(
        $testSource, $entryObject, $probeObject, $legacyObject,
        '-o', $exe)
    & $compiler @compilerArgs
    if ($LASTEXITCODE -ne 0) { throw "g++$tag failed with exit code $LASTEXITCODE" }
    $out = & $exe 2>&1
    return [pscustomobject]@{ Exit = $LASTEXITCODE; Output = $out; Exe = $exe; Object = $entryObject }
}

$run = Invoke-Harness $entrySource '' $null
$run.Output | ForEach-Object { Write-Output $_ }
$summary = ($run.Output | Where-Object { $_ -match '^checks=' } | Select-Object -Last 1)
$harnessChecks = 0; $harnessFailures = -1
if ($summary -match '^checks=(\d+) failures=(\d+)') { $harnessChecks = [int]$Matches[1]; $harnessFailures = [int]$Matches[2] }
Check ($run.Exit -eq 0 -and $harnessFailures -eq 0) "hosted harness passes (exit=$($run.Exit) $summary)"
$entryObject = $run.Object
$testExecutable = $run.Exe

# ---------------------------------------------------------------- 4. emitted assembly
$entryDump = & $objdump -dr -M intel --no-show-raw-insn $entryObject
$entryDump | Set-Content -LiteralPath (Join-Path $outputPath 'exception_entry.disassembly.txt') -Encoding ascii
$linkedDump = & $objdump -d -M intel --no-show-raw-insn $testExecutable
$linkedDump | Set-Content -LiteralPath (Join-Path $outputPath 'exception_entry.linked.disassembly.txt') -Encoding ascii

function Get-SymbolBody([string[]]$dump, [string]$symbol) {
    $body = New-Object System.Collections.Generic.List[string]
    $inside = $false
    foreach ($line in $dump) {
        if ($line -match '^[0-9a-f]+ <(.+)>:$') {
            $inside = ($Matches[1] -eq $symbol -or $Matches[1].StartsWith("$symbol."))
            continue
        }
        if ($inside -and $line -match '^\s+[0-9a-f]+:\s+(.+)$') {
            $insn = ($Matches[1] -replace '\s+', ' ').Trim()
            if ($insn -match '^(IMAGE_REL_AMD64_\S+|R_X86_64_\S+) (.+)$') {
                if ($body.Count -gt 0) { $body[$body.Count - 1] = $body[$body.Count - 1] + ' <reloc ' + $Matches[2] + '>' }
                continue
            }
            if ($insn -ne 'nop' -and $insn -notmatch '^(cs )?nop[wl]? ' -and $insn -notmatch '^xchg ax,ax') {
                $body.Add($insn)
            }
        }
    }
    return ,$body
}
function Find-Index($body, [string]$pattern, [int]$start = 0) {
    for ($i = $start; $i -lt $body.Count; $i++) { if ($body[$i] -match $pattern) { return $i } }
    return -1
}
function Test-Order($body, [string[]]$patterns) {
    $at = 0
    foreach ($p in $patterns) {
        $i = Find-Index $body $p $at
        if ($i -lt 0) { return $false }
        $at = $i + 1
    }
    return $true
}

$hardwareErrorVectors = @(8, 10, 11, 12, 13, 14, 17, 21, 29, 30)
$emergencyVectors = @(2, 8, 18)
for ($v = 0; $v -lt 32; $v++) {
    $body = Get-SymbolBody $entryDump "exception_stub_$v"
    $hex = '0x{0:x}' -f $v
    $expected = if ($hardwareErrorVectors -contains $v) { @("push $hex", 'jmp') } else { @('push 0x0', "push $hex", 'jmp') }
    $shapeOk = $body.Count -eq $expected.Count
    for ($i = 0; $shapeOk -and $i -lt $expected.Count; $i++) { $shapeOk = $body[$i].StartsWith($expected[$i]) }
    Check $shapeOk "exception_stub_${v} shape ($($body -join ' | '))"
    $target = if ($emergencyVectors -contains $v) { 'gxos_amd64_emergency_common' } else { 'gxos_amd64_exception_common' }
    Check ($body.Count -gt 0 -and $body[$body.Count - 1] -match "<$target>") "exception_stub_${v} jumps to $target"
}

$pushOrder = @('r15', 'r14', 'r13', 'r12', 'r11', 'r10', 'r9', 'r8', 'rdi', 'rsi', 'rbp', 'rbx', 'rdx', 'rcx', 'rax')
$popOrder = @('rax', 'rcx', 'rdx', 'rbx', 'rbp', 'rsi', 'rdi', 'r8', 'r9', 'r10', 'r11', 'r12', 'r13', 'r14', 'r15')
function Test-SaveCldFrame($body) {
    for ($i = 0; $i -lt 15; $i++) { if ($body[$i] -ne "push $($pushOrder[$i])") { return $false } }
    return $body[15] -eq 'cld' -and $body[16] -eq 'mov r12,rsp'
}
function Test-ResumeTail($body, [int]$iretIndex) {
    if ($iretIndex -lt 16 -or $body[$iretIndex - 1] -ne 'add rsp,0x10') { return $false }
    for ($i = 0; $i -lt 15; $i++) { if ($body[$iretIndex - 16 + $i] -ne "pop $($popOrder[$i])") { return $false } }
    return $true
}

$common = Get-SymbolBody $linkedDump 'gxos_amd64_exception_common'
Check (Test-SaveCldFrame $common) 'common entry: 15 GPR pushes in frame order, then CLD, then mov r12,rsp'
$claim = Find-Index $common '^mov QWORD PTR \[rip\+0x[0-9a-f]+\],0x1 .*<gxos_amd64_exception_depth>'
$firstSwitch = Find-Index $common '^lea rsp,'
Check ($claim -ge 0 -and $firstSwitch -ge 0 -and $claim -lt $firstSwitch) 'common entry: depth claimed before the stack switch'
Check (Test-Order $common @(
    '^cmp QWORD PTR \[rip\+0x[0-9a-f]+\],0x0 .*<gxos_amd64_fatal_latch>', '^jne .*<gxos_amd64_exception_nested>',
    '^cmp QWORD PTR \[rip\+0x[0-9a-f]+\],0x0 .*<gxos_amd64_exception_depth>', '^jne .*<gxos_amd64_exception_nested>',
    '^lea rax,.*<gxos_exception_stack>$', '^cmp r12,rax', '^jbe ',
    '^lea rax,.*<gxos_exception_stack_end>', '^cmp r12,rax', '^jbe .*<gxos_amd64_exception_nested>',
    '<gxos_amd64_exception_depth>', '^mov QWORD PTR .*,r12 .*<gxos_amd64_exception_active_frame>',
    '^lea rsp,.*<gxos_exception_stack_end>', '^and rsp,0xfffffffffffffff0', '^sub rsp,0x20', '^mov rcx,r12',
    '^call .*<gxos_amd64_exception_dispatch>', '^mov rbx,rax', '^call .*<gxos_amd64_exception_stack_intact>',
    '^test al,al', '^je .*<gxos_amd64_exception_fail_stop>')) 'common entry: guard, claim, aligned call with shadow space, canary check'
$preClaimClean = $true
for ($i = 0; $i -lt [Math]::Max($claim, 0); $i++) {
    if ($common[$i] -match '^(mov|and|sub|lea) rsp' -or $common[$i] -match '^call ') { $preClaimClean = $false }
}
Check $preClaimClean 'common entry: no RSP change and no CALL before the depth claim'
Check (@($common | Where-Object { $_ -match '^call ' }).Count -eq 2) 'common entry: exactly two CALLs'
Check (@($common | Where-Object { $_ -eq 'iretq' }).Count -eq 1) 'common entry: exactly one IRETQ'
$iretIndex = $common.IndexOf('iretq')
Check (Test-ResumeTail $common $iretIndex) 'common entry: resume pops 15 GPRs and drops exactly 16 bytes before IRETQ'
Check ($iretIndex -ge 19 -and $common[$iretIndex - 19] -eq 'mov rsp,r12' -and
    $common[$iretIndex - 18] -match '^mov QWORD PTR .*,0x0 .*<gxos_amd64_exception_active_frame>' -and
    $common[$iretIndex - 17] -match '^mov QWORD PTR .*,0x0 .*<gxos_amd64_exception_depth>') 'common entry: resume leaves the exception stack, then releases active frame and depth'
$recoverJump = $common.IndexOf('jmp rdx')
Check ($recoverJump -ge 3 -and $common[$recoverJump - 3] -eq 'mov rsp,rcx' -and $common[$recoverJump - 1] -match '<gxos_amd64_exception_depth>') 'common entry: recovery switches stack before releasing depth'
$commonText = $common -join "`n"
Check ($commonText -match 'cmp rbx,0x1' -and $commonText -match 'test rcx,rcx' -and $commonText -match 'test rdx,rdx' -and
    $commonText -match '<gxos_amd64_exception_recovery_rsp>' -and $commonText -match '<gxos_amd64_exception_recovery_rip>') 'common entry: recovery disposition and continuation checks present'
Check (-not ($commonText -match 'swapgs|wrmsr|rdmsr|mov (fs|gs),|mov \w+,(fs|gs)\b')) 'common entry never touches FS/GS (selectors, bases, SWAPGS)'

$nested = Get-SymbolBody $linkedDump 'gxos_amd64_exception_nested'
Check (Test-Order $nested @('^mov rbx,QWORD PTR \[r12\+0x78\]', '^lea rcx,\[rbx\+0x1\]', '^xor eax,eax',
    '^lock cmpxchg QWORD PTR .*,rcx .*<gxos_amd64_fatal_latch>', '^jne .*<gxos_amd64_secondary_fatal>',
    '^lea rsp,.*<gxos_amd64_nested_fatal_stack_end>', '^and rsp,0xfffffffffffffff0', '^sub rsp,0x20', '^mov rcx,r12',
    '^mov rdx,QWORD PTR .*<gxos_amd64_exception_active_frame>', '^call .*<gxos_amd64_nested_exception_fatal>',
    '^jmp .*<gxos_amd64_exception_fail_stop>')) 'nested entry: lock cmpxchg latch, nested-fatal stack, one report'
Check (@($nested | Where-Object { $_ -match 'iretq|^ret' }).Count -eq 0) 'nested entry never returns'
Check ((Find-Index $nested '^(push|mov QWORD PTR \[r12)') -lt 0) 'nested entry never writes the interrupted stack'

$fail = Get-SymbolBody $linkedDump 'gxos_amd64_exception_fail_stop'
Check ($fail.Count -eq 3 -and $fail[0] -eq 'cli' -and $fail[1] -eq 'hlt' -and $fail[2] -match '^jmp .*<gxos_amd64_exception_fail_stop.halt>') 'fail-stop is cli; hlt; jmp hlt'
$secondary = Get-SymbolBody $linkedDump 'gxos_amd64_secondary_fatal'
Check ($secondary.Count -eq 2 -and (Test-Order $secondary @('<gxos_amd64_secondary_fatal_vector>', '^lock inc QWORD PTR .*<gxos_amd64_secondary_fatal_count>'))) 'secondary fatal records and falls through to the fail-stop'

$emergency = Get-SymbolBody $linkedDump 'gxos_amd64_emergency_common'
Check (Test-SaveCldFrame $emergency) 'emergency entry: GPR saves, CLD, mov r12,rsp'
Check (Test-Order $emergency @('^mov rbx,QWORD PTR \[r12\+0x78\]', '^cmp QWORD PTR .*,0x0 .*<gxos_amd64_fatal_latch>', '^je ',
    '^cmp rbx,0x2', '^je .*nmi_during_fatal', '^lea rcx,\[rbx\+0x1\]', '^xor eax,eax',
    '^lock cmpxchg QWORD PTR .*,rcx .*<gxos_amd64_fatal_latch>', '^jne .*<gxos_amd64_secondary_fatal>',
    '^and rsp,0xfffffffffffffff0', '^sub rsp,0x20', '^mov rcx,r12', '^call .*<gxos_amd64_emergency_fatal>',
    '^jmp .*<gxos_amd64_emergency_halt>', '^lock inc QWORD PTR .*<gxos_amd64_nmi_during_fatal_count>', '^mov rsp,r12')) 'emergency entry order'
Check ((Find-Index $emergency '^(lea|mov) rsp,(?!r12)') -lt 0) 'emergency entry never leaves its IST stack'
Check (@($emergency | Where-Object { $_ -match '^call ' }).Count -eq 1) 'emergency entry: exactly one CALL'
Check (@($emergency | Where-Object { $_ -eq 'iretq' }).Count -eq 1) 'emergency entry: one IRETQ (counted NMI during fatal)'
Check (Test-ResumeTail $emergency ($emergency.IndexOf('iretq'))) 'emergency NMI-during-fatal return restores GPRs and drops 16 bytes'
$halt = Get-SymbolBody $linkedDump 'gxos_amd64_emergency_halt'
Check ($halt.Count -eq 3 -and $halt[0] -eq 'cli' -and $halt[1] -eq 'hlt') 'emergency halt is cli; hlt; jmp'

$symbols = & $nm $testExecutable
$stackNames = @('gxos_exception_stack', 'gxos_amd64_nested_fatal_stack', 'gxos_amd64_irq_stack', 'gxos_amd64_nmi_stack', 'gxos_amd64_double_fault_stack', 'gxos_amd64_machine_check_stack')
$stackSizes = @(16384, 8192, 16384, 8192, 8192, 8192)
$symbolLines = @()
for ($i = 0; $i -lt $stackNames.Count; $i++) {
    $b = $symbols | Where-Object { $_ -match "\s$($stackNames[$i])$" } | Select-Object -First 1
    $e = $symbols | Where-Object { $_ -match "\s$($stackNames[$i])_end$" } | Select-Object -First 1
    $ok = $b -and $e
    if ($ok) {
        $bv = [Convert]::ToUInt64(($b -split '\s+')[0], 16)
        $ev = [Convert]::ToUInt64(($e -split '\s+')[0], 16)
        $symbolLines += ('{0} offset=0x{1:x} bytes={2}' -f $stackNames[$i], $bv, ($ev - $bv))
        $ok = ($ev - $bv) -eq $stackSizes[$i] -and ($bv % 4096) -eq 0
    }
    Check $ok "linked $($stackNames[$i]) present, page aligned, $($stackSizes[$i]) bytes"
}
$symbolLines | Set-Content -LiteralPath (Join-Path $outputPath 'interrupt-stack-symbols.txt') -Encoding ascii

# ---------------------------------------------------------------- 5. upstream contract equivalence
$upstreamStatus = @()
$cpuHeader = Join-Path $CpuImprovementsRoot 'kernel\core\include\kernel\native_elf_fault.h'
$cpuStacks = Join-Path $CpuImprovementsRoot 'kernel\arch\amd64\include\arch\interrupt_stacks.h'
$mainHeader = Join-Path $MainRoot 'kernel\core\include\kernel\amd64_exception_contract.h'
if (Test-Path -LiteralPath $cpuStacks) {
    $a = (Get-FileHash -LiteralPath $cpuStacks -Algorithm SHA256).Hash
    $b = (Get-FileHash -LiteralPath (Join-Path $repoRoot 'kernel\arch\amd64\include\arch\interrupt_stacks.h') -Algorithm SHA256).Hash
    Check ($a -eq $b) 'arch/interrupt_stacks.h byte-identical to CPU Improvements'
    $upstreamStatus += "interrupt_stacks.h identical=$($a -eq $b)"
}
if ((Test-Path -LiteralPath $cpuHeader) -and (Test-Path -LiteralPath $mainHeader)) {
    # Two programs: Main's header brings its own amd64_protected_task_contract.h,
    # which cannot share a translation unit with the .NET copy.
    $cpuEquiv = @"
#include <stdio.h>
#include <stddef.h>
#include "$($cpuHeader.Replace('\','/'))"
#include "$((Join-Path $repoRoot 'kernel\core\include\kernel\amd64_exception_frame.h').Replace('\','/'))"
namespace n = kernel::amd64_exception_entry;
namespace c = kernel::native_elf;
#define SAME(f) static_assert(offsetof(n::ExceptionFrame, f) == offsetof(c::NativeExceptionFrame, f), #f);
SAME(rax) SAME(r15) SAME(vector) SAME(errorCode) SAME(rip) SAME(cs) SAME(rflags) SAME(rsp) SAME(ss)
static_assert(sizeof(n::ExceptionFrame) == sizeof(c::NativeExceptionFrame), "size");
static_assert(n::kExceptionHardwareErrorCodeMask == c::kExceptionHardwareErrorCodeMask, "mask");
static_assert(n::kExceptionDispositionResume == c::kExceptionDispositionResume && n::kExceptionDispositionRecover == c::kExceptionDispositionRecover, "dispositions");
int main() {
    int failures = 0, checks = 0;
    for (unsigned v = 0; v < 64; ++v) {
        ++checks; if (n::exception_vector_has_hardware_error_code(v) != c::exception_vector_has_hardware_error_code(v)) ++failures;
    }
    const unsigned long long css[] = {0x08, 0x10, 0x1B, 0x23, 0x2B, 0x33, 0};
    const unsigned long long sss[] = {0x10, 0, 0x1B, 0x23};
    const unsigned long long errs[] = {0, 1, 2, 0x18, 0x100000000ull};
    const unsigned long long flags[] = {0x2, 0x46, 0x44, 0x20046, 0x400046ull, 0x10202};
    const unsigned long long addrs[] = {0x245000, 0x0000800000000000ull, 0xFFFF800000000000ull, 0x00007FFFFFFFF000ull};
    for (unsigned v = 0; v < 34; ++v) for (auto cs : css) for (auto ss : sss) for (auto e : errs) for (auto fl : flags) for (auto a : addrs) {
        n::ExceptionFrame f{}; c::NativeExceptionFrame g{};
        f.vector = g.vector = v; f.errorCode = g.errorCode = e; f.cs = g.cs = cs; f.ss = g.ss = ss;
        f.rflags = g.rflags = fl; f.rip = g.rip = a; f.rsp = g.rsp = a ^ 0x8;
        ++checks;
        if (static_cast<unsigned>(n::classify_exception_frame(f)) != static_cast<unsigned>(c::classify_exception_frame(g))) ++failures;
    }
    printf("CPU7C2_EQUIVALENCE checks=%d failures=%d\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
"@
    # Main: the same literal layout and table the .NET header static_asserts.
    $mainEquiv = @"
#include <stdio.h>
#include <stddef.h>
#include "$($mainHeader.Replace('\','/'))"
namespace m = kernel::amd64_exception;
static_assert(offsetof(m::NormalizedFrame, rax) == 0 && offsetof(m::NormalizedFrame, r15) == 112 &&
              offsetof(m::NormalizedFrame, vector) == 120 && offsetof(m::NormalizedFrame, errorCode) == 128 &&
              offsetof(m::NormalizedFrame, rip) == 136 && offsetof(m::NormalizedFrame, cs) == 144 &&
              offsetof(m::NormalizedFrame, rflags) == 152 && offsetof(m::NormalizedFrame, userRsp) == 160 &&
              offsetof(m::NormalizedFrame, userSs) == 168 && sizeof(m::NormalizedFrame) == 176, "Main layout");
int main() {
    const unsigned mask = (1u << 8) | (1u << 10) | (1u << 11) | (1u << 12) | (1u << 13) |
                          (1u << 14) | (1u << 17) | (1u << 21) | (1u << 29) | (1u << 30);
    int failures = 0, checks = 0;
    for (unsigned v = 0; v < 32; ++v) { ++checks; if (m::exception_has_error_code(v) != (((mask >> v) & 1u) != 0)) ++failures; }
    printf("MAIN_EQUIVALENCE checks=%d failures=%d\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
"@
    foreach ($pair in @(@('cpu7c2', $cpuEquiv), @('main', $mainEquiv))) {
        $src = Join-Path $outputPath "upstream_equivalence_$($pair[0]).cpp"
        $exe = Join-Path $outputPath "upstream_equivalence_$($pair[0]).exe"
        [IO.File]::WriteAllText($src, $pair[1])
        & $compiler -std=c++14 -O2 -Wall -Wextra -Werror $src -o $exe 2>&1 | ForEach-Object { Write-Output $_ }
        $built = $LASTEXITCODE -eq 0
        $o = if ($built) { & $exe } else { 'did not build' }
        $okRun = $built -and $LASTEXITCODE -eq 0
        Write-Output $o
        Check $okRun "frame contract equivalent to upstream $($pair[0]) ($o)"
        $upstreamStatus += "$($pair[0]): $o"
    }
} else {
    $upstreamStatus += 'frame-equivalence: skipped (upstream checkouts not found)'
}

# ---------------------------------------------------------------- 6. feature gates (Makefile)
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
    $r = Invoke-MakeDry @('ARCH=amd64', 'EXCEPTION_ENTRY_PORT=2')
    Check ($r.Exit -ne 0 -and $r.Text -match 'EXCEPTION_ENTRY_PORT must be 0 or 1') 'make rejects EXCEPTION_ENTRY_PORT=2'
    $r = Invoke-MakeDry @('ARCH=amd64', 'EXCEPTION_ENTRY_PORT=1', 'CPL3_DIAGNOSTIC=1')
    Check ($r.Exit -ne 0 -and $r.Text -match 'cannot be combined with CPL3_DIAGNOSTIC') 'make rejects EXCEPTION_ENTRY_PORT=1 with CPL3_DIAGNOSTIC=1'
    $r = Invoke-MakeDry @('ARCH=amd64', 'EXTRA_CFLAGS=-DGXOS_ENABLE_EXCEPTION_ENTRY_PORT')
    Check ($r.Exit -ne 0 -and $r.Text -match 'must be selected with EXCEPTION_ENTRY_PORT=1') 'make rejects the define smuggled through EXTRA_CFLAGS'
    $r = Invoke-MakeDry @('ARCH=x86', 'EXCEPTION_ENTRY_PORT=1')
    Check ($r.Exit -ne 0 -and $r.Text -match 'AMD64 only') 'make rejects EXCEPTION_ENTRY_PORT=1 on x86'
    $r = Invoke-MakeDry @('ARCH=amd64')
    Check ($r.Exit -eq 0) 'make accepts the default profile'
    $r = Invoke-MakeDry @('ARCH=amd64', 'EXCEPTION_ENTRY_PORT=1')
    Check ($r.Exit -eq 0) 'make accepts EXCEPTION_ENTRY_PORT=1'
} else {
    Check $false 'mingw32-make available for feature-gate checks'
}
$makefile = Get-Content -Raw -LiteralPath (Join-Path $kernelDir 'Makefile')
Check ($makefile -match 'EXCEPTION_ENTRY_PORT \?= 0') 'EXCEPTION_ENTRY_PORT defaults off'
Check ($makefile -match '(?s)ifneq \(\$\(EXCEPTION_ENTRY_PORT\),1\)\s*ASM_SOURCES := \$\(filter-out arch/amd64/exception_entry\.asm,\$\(ASM_SOURCES\)\)\s*ARCH_SOURCES := \$\(filter-out arch/amd64/exception_dispatch\.cpp arch/amd64/interrupt_stacks\.cpp,\$\(ARCH_SOURCES\)\)') 'port sources excluded from the default profile'
Check ($makefile -match 'CFLAGS \+= -DGXOS_ENABLE_EXCEPTION_ENTRY_PORT' -and $makefile -match 'ASFLAGS \+= -DGXOS_ENABLE_EXCEPTION_ENTRY_PORT') 'one switch sets the define for both C++ and NASM'

# ---------------------------------------------------------------- 7. source gates
$cxxFiles = Get-ChildItem -LiteralPath $kernelDir -Recurse -File -Include *.cpp,*.h,*.hpp,*.c
Check (@($cxxFiles | Select-String -Pattern 'gxos_amd64_enter_user\s*\(' -List).Count -eq 0) 'no C++ declaration or call of gxos_amd64_enter_user'
Check (@($cxxFiles | Select-String -Pattern 'run_cpl3_diagnostic\s*\(' -List).Count -eq 0) 'run_cpl3_diagnostic not ported'
$interrupts = Get-Content -Raw -LiteralPath $interruptsSource
Check (-not ($interrupts -match 'set_idt_entry(_ist)?\(\s*0x80')) 'no vector 0x80 gate in any profile'
Check (-not ($interrupts -match '0xEE')) 'no DPL3 gate type in interrupts.cpp'
Check ($interrupts -match 'otherGatesAbsent = otherGatesAbsent && s_idt\[v\]\.type_attr == 0u') 'port profile verifies that no gate beyond 0-47 (incl. 0x80) is present'
Check ($interrupts -match '#error "EXCEPTION_ENTRY_PORT=1 cannot be combined with CPL3_DIAGNOSTIC=1') 'C++ also refuses the CPL3 combination'
Check ($interrupts -match 'set_idt_entry\(14, reinterpret_cast<uint64_t>\(page_fault_stub\), 0x8E\);') 'production vector 14 still page_fault_stub'
Check ($interrupts -match 'set_idt_entry\(kIRQBase \+ i,\s*reinterpret_cast<uint64_t>\(s_stubs\[i\]\),\s*0x8E\);') 'production IRQ gates still IST0'
Check ($interrupts -match 'exception_port_verify_idt\(\);\s*#endif\s*arch::enable_interrupts\(\);') 'port gates and TSS verified before STI'
$dispatchCpp = Get-Content -Raw -LiteralPath (Join-Path $kernelDir 'arch\amd64\exception_dispatch.cpp')
Check ($dispatchCpp -match 'env\.hook = &kernel::interrupts::dispatch_expected_page_fault;') 'port dispatcher consults the existing expected-PF hook'
Check ($dispatchCpp -match 'decide_exception\(frame, env\)') 'port dispatcher uses the shared policy'
Check (-not ($dispatchCpp -match 'kExceptionDispositionRecover')) 'port dispatcher never returns the recovery disposition'
$policyHeader = Get-Content -Raw -LiteralPath (Join-Path $kernelDir 'core\include\kernel\amd64_exception_dispatch_policy.h')
Check (@([regex]::Matches($policyHeader, 'frame->rip = ')).Count -eq 1) 'policy writes the frame in exactly one place (RIP on accepted resume)'
Push-Location $repoRoot
try {
    $null = & git --no-optional-locks cat-file -e "$BaseRevision^{commit}" 2>$null
    Check ($LASTEXITCODE -eq 0) "base revision $BaseRevision present"
    # amd64_privilege_foundation.h left this list in RECOVERY3-R3A1: its post-load
    # GDT check now accepts the Accessed bit the segment reloads set (guest finding).
    foreach ($p in @('kernel/core/nativeaot_application.cpp', 'kernel/core/include/kernel/nativeaot_application.h',
                     'kernel/core/native_virtual_memory_qemu_test.cpp', 'kernel/core/include/kernel/interrupts.h',
                     'kernel/arch/amd64/syscall.cpp', 'kernel/arch/amd64/protected_task.asm',
                     'kernel/core/include/kernel/amd64_protected_task_contract.h',
                     'tools/dotnet/runtime-pack', 'samples/managed')) {
        if (-not (Test-Path -LiteralPath (Join-Path $repoRoot $p))) { continue }
        & git --no-optional-locks diff --quiet $BaseRevision -- $p
        Check ($LASTEXITCODE -eq 0) "unchanged since R1: $p"
    }
    # runtime/ left this list in RECOVERY3-R3A2: the bare-metal VM backend keeps
    # commit/protect bookkeeping in PageRecord instead of 32 KiB stack arrays that
    # overflowed the boot stack (scripts/test-dotnet-vm-commit-stack.ps1 covers it).
    # Every other runtime/ path stays pinned below.
    $runtimeChanged = @(& git --no-optional-locks diff --name-only $BaseRevision -- runtime | Where-Object { $_ })
    Check ($runtimeChanged.Count -eq 0 -or ($runtimeChanged.Count -eq 1 -and $runtimeChanged[0] -eq 'runtime/memory/guidexos_virtual_memory_region_baremetal.cpp')) 'runtime/ unchanged except the R3A2 VM backend'
}
finally { Pop-Location }
Check ($null -ne (Select-String -LiteralPath (Join-Path $kernelDir 'core\nativeaot_application.cpp') -Pattern 'kGsBaseMsr = 0xC0000101u')) 'NativeAOT GS-base TLS bridge still present'

# ---------------------------------------------------------------- 8. built artifacts
function Get-IrqStub($dump, [int]$n) { return Get-SymbolBody $dump "irq_stub_$n" }
if ($ProductionObjDir) {
    $o = Join-Path $ProductionObjDir 'core\interrupts.o'
    Check (Test-Path -LiteralPath $o) 'production interrupts.o exists'
    if (Test-Path -LiteralPath $o) {
        $d = & $objdump -dr -M intel --no-show-raw-insn $o
        $ok = $true
        for ($n = 0; $n -lt 16; $n++) {
            $s = Get-IrqStub $d $n
            $ok = $ok -and ($s -contains 'sub rsp,0x28') -and -not ($s -contains 'cld') -and $s[$s.Count - 1] -eq 'iretq'
        }
        Check $ok 'production IRQ stubs unchanged (sub rsp,0x28, no cld)'
        Check ((Get-SymbolBody $d 'page_fault_stub').Count -gt 0) 'production interrupts.o defines page_fault_stub'
    }
    foreach ($f in @('arch\exception_entry.o', 'arch\exception_dispatch.o', 'arch\interrupt_stacks.o')) {
        Check (-not (Test-Path -LiteralPath (Join-Path $ProductionObjDir $f))) "production build has no $f"
    }
}
if ($PortObjDir) {
    $o = Join-Path $PortObjDir 'core\interrupts.o'
    Check (Test-Path -LiteralPath $o) 'port interrupts.o exists'
    if (Test-Path -LiteralPath $o) {
        $d = & $objdump -dr -M intel --no-show-raw-insn $o
        $ok = $true
        for ($n = 0; $n -lt 16; $n++) {
            $s = Get-IrqStub $d $n
            $call = [Array]::FindIndex($s.ToArray(), [Predicate[string]]{ param($x) $x -match '^call ' })
            $ok = $ok -and $call -ge 3 -and $s[$call - 3] -eq 'sub rsp,0x20' -and $s[$call - 2] -eq 'cld' -and
                $s[$call - 1] -eq ('mov ecx,0x{0:x}' -f $n) -and $s[$s.Count - 1] -eq 'iretq'
        }
        Check $ok 'port IRQ stubs: sub rsp,0x20; cld; mov ecx,N; call; ...; iretq'
        Check ((Get-SymbolBody $d 'page_fault_stub').Count -eq 0) 'port interrupts.o has no page_fault_stub'
        Check (-not (($d -join "`n") -match '<exception_stub_\d+>:')) 'port interrupts.o defines no inline exception stubs'
    }
    $k = Join-Path $PortObjDir 'arch\exception_entry.o'
    Check (Test-Path -LiteralPath $k) 'port exception_entry.o exists'
    if (Test-Path -LiteralPath $k) {
        $a = (& $objdump -dr -M intel --no-show-raw-insn $k | Select-Object -Skip 3) -join "`n"
        $b = ($entryDump | Select-Object -Skip 3) -join "`n"
        Check ($a -eq $b) 'kernel exception_entry.o disassembles identically to the hosted production object'
    }
}
function Test-KernelSymbols([string]$path, [bool]$port) {
    $label = if ($port) { 'port' } else { 'production' }
    Check (Test-Path -LiteralPath $path) "$label kernel exists"
    if (-not (Test-Path -LiteralPath $path)) { return }
    $s = (& $nm $path) -join "`n"
    $stubs = 0
    for ($v = 0; $v -lt 32; $v++) { if ($s -match "\sexception_stub_$v\r?(\n|$)") { $stubs++ } }
    Check ($stubs -eq $(if ($port) { 32 } else { 0 })) "$label kernel exception stubs linked=$stubs"
    foreach ($sym in @('gxos_amd64_exception_common', 'gxos_amd64_emergency_common', 'gxos_amd64_exception_dispatch',
                       'gxos_amd64_exception_stack_intact', 'gxos_amd64_nested_exception_fatal', 'gxos_amd64_emergency_fatal',
                       'gxos_amd64_irq_stack', 'gxos_amd64_nmi_stack', 'gxos_amd64_double_fault_stack',
                       'gxos_amd64_machine_check_stack', 'gxos_amd64_irq_depth', 'gxos_amd64_exception_recovery_rip')) {
        Check (($s -match "\s$sym\r?(\n|$)") -eq $port) "$label kernel $sym linked=$port"
    }
    Check (($s -match '\spage_fault_stub\r?(\n|$)') -eq (-not $port)) "$label kernel page_fault_stub linked=$(-not $port)"
    Check ($s -match '\sgxos_exception_stack\r?(\n|$)') "$label kernel has gxos_exception_stack"
    Check (-not ($s -match 'gxos_amd64_enter_user|gxos_amd64_user_exit_stub|gxos_amd64_user_exit_dispatch')) "$label kernel links no CPL3 entry/exit"
    Write-Output "$($label.ToUpperInvariant())_KERNEL_SHA256=$((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash)"
}
if ($ProductionKernel) { Test-KernelSymbols $ProductionKernel $false }
if ($PortKernel) { Test-KernelSymbols $PortKernel $true }

# ---------------------------------------------------------------- 9. mutations
$mutationStatus = 'skipped'
$mutationLines = @()
if (-not $NoMutations) {
    $source = [IO.File]::ReadAllText($entrySource)
    $asmMutations = [ordered]@{
        'no-nesting-guard' = @{ Find = '(?m)^\s+cmp qword \[gxos_amd64_exception_depth\], 0\r?\n\s+jne gxos_amd64_exception_nested\r?\n'; Replace = '' }
        'no-latch-guard' = @{ Find = '(?m)^\s+cmp qword \[gxos_amd64_fatal_latch\], 0\r?\n\s+jne gxos_amd64_exception_nested\r?\n'; Replace = '' }
        'shared-irq-exception-stack' = @{ Find = 'INTERRUPT_STACK gxos_amd64_irq_stack, 16384, gxos_amd64_irq_stack_end'; Replace = "global gxos_amd64_irq_stack`nglobal gxos_amd64_irq_stack_end`ngxos_amd64_irq_stack equ gxos_exception_stack`ngxos_amd64_irq_stack_end equ gxos_exception_stack_end" }
        'emergency-resumes' = @{ Find = '(?m)^\s+call gxos_amd64_emergency_fatal\r?\n\s+jmp gxos_amd64_emergency_halt'; Replace = "    call gxos_amd64_emergency_fatal`n    jmp .nmi_during_fatal" }
        'latch-overwrite' = @{ Find = '(?m)^\s+xor eax, eax\r?\n\s+lock cmpxchg \[gxos_amd64_fatal_latch\], rcx[^\r\n]*\r?\n\s+jnz gxos_amd64_secondary_fatal\r?\n\s+lea rsp, \[gxos_amd64_nested_fatal_stack_end\]'; Replace = "    xchg [gxos_amd64_fatal_latch], rcx`n    test rcx, rcx`n    jnz gxos_amd64_secondary_fatal`n    lea rsp, [gxos_amd64_nested_fatal_stack_end]" }
        'no-canary-check' = @{ Find = '(?m)^\s+test al, al\r?\n\s+jz gxos_amd64_exception_fail_stop\r?\n'; Replace = '' }
        'old-mf-ac-classification' = @{ Find = 'EXCEPTION_STUB_NO_ERROR 16(\s+); #MF'; Replace = 'EXCEPTION_STUB_HW_ERROR 16$1; #MF' }
        'no-cld' = @{ Find = '(?m)^    cld                             ; Microsoft x64: DF=0 on every call\r?\n'; Replace = '' }
        'resume-drops-8' = @{ Find = '(?m)^    add rsp, 16                     ; vector \+'; Replace = '    add rsp, 8 ; vector +' }
        'pf-without-error-word' = @{ Find = 'EXCEPTION_STUB_HW_ERROR 14 '; Replace = 'EXCEPTION_STUB_NO_ERROR 14 ' }
    }
    foreach ($name in $asmMutations.Keys) {
        $m = $asmMutations[$name]
        $mutated = [regex]::Replace($source, $m.Find, $m.Replace)
        if ($mutated -eq $source) { throw "mutation $name did not apply" }
        $path = Join-Path $outputPath "exception_entry.mutant-$name.asm"
        [IO.File]::WriteAllText($path, $mutated)
        $r = $null
        try { $r = Invoke-Harness $path "-mutant-$name" $null } catch { $r = [pscustomobject]@{ Exit = -1; Output = @("build: $($_.Exception.Message)") } }
        $s = ($r.Output | Where-Object { $_ -match '^checks=' } | Select-Object -Last 1)
        if (-not $s) { $s = "exit=$($r.Exit) (crashed or did not build)" }
        $mutationLines += "asm:$name : exit=$($r.Exit) $s"
        # -1 means the mutant did not build: that proves nothing, so it fails.
        Check ($r.Exit -ne 0 -and $r.Exit -ne -1) "mutation asm:$name built and was detected at run time"
    }

    # Dispatch-policy mutants: a mutated copy of the policy header shadows the
    # real one (quoted includes resolve the -I directories in order).
    $policyPath = Join-Path $repoRoot 'kernel\core\include\kernel\amd64_exception_dispatch_policy.h'
    $policySource = [IO.File]::ReadAllText($policyPath)
    $policyMutations = [ordered]@{
        'no-resume-text-check' = @{ Find = 'resume < env\.kernelTextBase \|\|\s*resume >= env\.kernelTextEnd'; Replace = 'false' }
        'resume-may-equal-fault-rip' = @{ Find = 'if \(resume == frame->rip\) \{'; Replace = 'if (false) {' }
        'ignore-hook-decline' = @{ Find = 'if \(!accepted\) return fail'; Replace = 'if (!accepted && false) return fail' }
        'no-frame-classification' = @{ Find = 'if \(status != ExceptionFrameStatus::Valid\) \{'; Replace = 'if (false) {' }
        'no-irq-context-check' = @{ Find = 'if \(env\.irqDepth != 0\) \{'; Replace = 'if (false) {' }
        'no-user-origin-check' = @{ Find = 'if \(frame->cs != kExceptionKernelCs\) \{'; Replace = 'if (false) {' }
        'no-cr2-check' = @{ Find = 'if \(!exception_address_canonical\(env\.cr2\)\) \{'; Replace = 'if (false) {' }
        'resume-any-vector' = @{ Find = 'if \(frame->vector != kPageFaultVector\) \{\s*return fail\(DispatchOutcome::UnhandledVector, status, 0, 0\);\s*\}'; Replace = 'if (frame->vector != kPageFaultVector) { return DispatchDecision{ kExceptionDispositionResume, DispatchOutcome::UnhandledVector, status, 0, 0 }; }' }
    }
    foreach ($name in $policyMutations.Keys) {
        $m = $policyMutations[$name]
        $mutated = [regex]::Replace($policySource, $m.Find, $m.Replace)
        if ($mutated -eq $policySource) { throw "policy mutation $name did not apply" }
        $root = Join-Path $outputPath "policy-mutant-$name"
        $dir = Join-Path $root 'kernel\core\include\kernel'
        New-Item -ItemType Directory -Path $dir -Force | Out-Null
        foreach ($h in @('amd64_exception_frame.h', 'amd64_protected_task_contract.h')) {
            Copy-Item -LiteralPath (Join-Path $repoRoot "kernel\core\include\kernel\$h") -Destination (Join-Path $dir $h) -Force
        }
        [IO.File]::WriteAllText((Join-Path $dir 'amd64_exception_dispatch_policy.h'), $mutated)
        $r = $null
        try { $r = Invoke-Harness $entrySource "-policy-$name" $root } catch { $r = [pscustomobject]@{ Exit = -1; Output = @("build: $($_.Exception.Message)") } }
        $s = ($r.Output | Where-Object { $_ -match '^checks=' } | Select-Object -Last 1)
        if (-not $s) { $s = "exit=$($r.Exit) (crashed or did not build)" }
        $mutationLines += "policy:$name : exit=$($r.Exit) $s"
        Check ($r.Exit -ne 0 -and $r.Exit -ne -1) "mutation policy:$name built and was detected at run time"
    }
    $mutationLines | Set-Content -LiteralPath (Join-Path $outputPath 'mutations.txt') -Encoding ascii
    $mutationLines | ForEach-Object { Write-Output "MUTANT $_" }
    $mutationStatus = "$($mutationLines.Count) run"
}

# ---------------------------------------------------------------- summary
$upstreamStatus | ForEach-Object { Write-Output "UPSTREAM $_" }
Write-Output "HARNESS_CHECKS=$harnessChecks HARNESS_FAILURES=$harnessFailures"
Write-Output "SCRIPT_CHECKS=$($script:checks) SCRIPT_FAILURES=$($script:failures.Count)"
Write-Output "MUTATIONS=$mutationStatus"
Write-Output 'LIMIT: hosted CPL3 execution of the production stub object; IST switches are simulated by the harness; not hardware exception delivery'
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $testExecutable -Algorithm SHA256).Hash.ToLowerInvariant())"
Write-Output "ENTRY_OBJECT_SHA256=$((Get-FileHash -LiteralPath $entryObject -Algorithm SHA256).Hash.ToLowerInvariant())"
if ($script:failures.Count -gt 0 -or $harnessFailures -ne 0) {
    Write-Output 'AMD64_EXCEPTION_ENTRY_HOSTED=FAIL'
    exit 1
}
Write-Output "AMD64_EXCEPTION_ENTRY_HOSTED=PASS total_checks=$($script:checks + $harnessChecks)"
