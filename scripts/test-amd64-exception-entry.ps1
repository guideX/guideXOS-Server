param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    # Optional kernel object directory (kernel/obj) from a real AMD64 build.
    # When given, the IRQ stubs in the compiled interrupts object are checked too.
    [string]$KernelObjectDirectory,
    # Skip the mutation runs (they rebuild the harness several times).
    [switch]$NoMutations
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$compiler = Get-Command g++ -ErrorAction Stop
$assembler = Get-Command nasm -ErrorAction Stop
$objdump = Get-Command objdump -ErrorAction Stop

$entrySource = Join-Path $repoRoot 'kernel\arch\amd64\exception_entry.asm'
$taskSource = Join-Path $repoRoot 'kernel\arch\amd64\protected_task.asm'
$probeSource = Join-Path $repoRoot 'tests\amd64_exception_entry_probe.asm'
$testSource = Join-Path $repoRoot 'tests\amd64_exception_entry_test.cpp'
$taskObject = Join-Path $outputPath 'protected_task.obj'
$probeObject = Join-Path $outputPath 'exception_entry_probe.obj'

function Invoke-Harness([string]$entryAsm, [string]$tag) {
    $entryObject = Join-Path $outputPath "exception_entry$tag.obj"
    $exe = Join-Path $outputPath "amd64_exception_entry_test$tag.exe"
    & $assembler.Source -f win64 $entryAsm -o $entryObject
    if ($LASTEXITCODE -ne 0) { throw "NASM exception_entry$tag failed with exit code $LASTEXITCODE" }
    $compilerArgs = @(
        '-std=c++14', '-O2', '-Wall', '-Wextra', '-DGXOS_BARE_METAL',
        '-mno-red-zone', '-fno-exceptions', '-fno-rtti',
        '-I', $repoRoot,
        $testSource, $entryObject, $probeObject,
        '-o', $exe
    )
    & $compiler.Source @compilerArgs
    if ($LASTEXITCODE -ne 0) { throw "g++$tag failed with exit code $LASTEXITCODE" }
    $out = & $exe 2>&1
    return [pscustomobject]@{ Exit = $LASTEXITCODE; Output = $out; Exe = $exe; Object = $entryObject }
}

# The production object is assembled with the kernel's own NASM format.
& $assembler.Source -f win64 $taskSource -o $taskObject
if ($LASTEXITCODE -ne 0) { throw "NASM protected_task failed with exit code $LASTEXITCODE" }
& $assembler.Source -f win64 $probeSource -o $probeObject
if ($LASTEXITCODE -ne 0) { throw "NASM probe failed with exit code $LASTEXITCODE" }

$run = Invoke-Harness $entrySource ''
$run.Output | ForEach-Object { Write-Output $_ }
if ($run.Exit -ne 0) { throw "AMD64 exception entry test failed with exit code $($run.Exit)" }
$entryObject = $run.Object
$testExecutable = $run.Exe

# ---------------------------------------------------------------------------
# Emitted-assembly checks on the production object (instruction shape) and
# on the linked harness executable (relocations resolved to symbol names).
# ---------------------------------------------------------------------------
$entryDump = & $objdump.Source -dr -M intel --no-show-raw-insn $entryObject
$entryDump | Set-Content -LiteralPath (Join-Path $outputPath 'exception_entry.disassembly.txt') -Encoding ascii
$linkedDump = & $objdump.Source -d -M intel --no-show-raw-insn $testExecutable
$linkedDump | Set-Content -LiteralPath (Join-Path $outputPath 'exception_entry.linked.disassembly.txt') -Encoding ascii

function Get-SymbolBody([string[]]$dump, [string]$symbol) {
    $body = New-Object System.Collections.Generic.List[string]
    $inside = $false
    foreach ($line in $dump) {
        if ($line -match '^[0-9a-f]+ <(.+)>:$') {
            # NASM emits local labels as "<symbol>.<label>"; they stay in the body.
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
function Assert-Order($body, [string[]]$patterns, [string]$what) {
    $at = 0
    foreach ($p in $patterns) {
        $i = Find-Index $body $p $at
        if ($i -lt 0) { throw "${what}: '$p' not found in order (after index $at)" }
        $at = $i + 1
    }
}

$hardwareErrorVectors = @(8, 10, 11, 12, 13, 14, 17, 21, 29, 30)
$emergencyVectors = @(2, 8, 18)
for ($v = 0; $v -lt 32; $v++) {
    $body = Get-SymbolBody $entryDump "exception_stub_$v"
    $hex = '0x{0:x}' -f $v
    if ($hardwareErrorVectors -contains $v) {
        $expected = @("push $hex", 'jmp')
    } else {
        $expected = @('push 0x0', "push $hex", 'jmp')
    }
    if ($body.Count -ne $expected.Count) { throw "exception_stub_${v}: expected $($expected.Count) instructions, found $($body.Count): $($body -join ' | ')" }
    for ($i = 0; $i -lt $expected.Count; $i++) {
        if (-not $body[$i].StartsWith($expected[$i])) { throw "exception_stub_${v}: instruction $i '$($body[$i])' does not start with '$($expected[$i])'" }
    }
    $target = if ($emergencyVectors -contains $v) { 'gxos_amd64_emergency_common' } else { 'gxos_amd64_exception_common' }
    if ($body[$body.Count - 1] -notmatch "<$target>") { throw "exception_stub_${v} does not jump to $target ($($body[$body.Count - 1]))" }
}

$pushOrder = @('r15', 'r14', 'r13', 'r12', 'r11', 'r10', 'r9', 'r8', 'rdi', 'rsi', 'rbp', 'rbx', 'rdx', 'rcx', 'rax')
$popOrder = @('rax', 'rcx', 'rdx', 'rbx', 'rbp', 'rsi', 'rdi', 'r8', 'r9', 'r10', 'r11', 'r12', 'r13', 'r14', 'r15')
function Assert-SaveCldFrame($body, [string]$what) {
    for ($i = 0; $i -lt 15; $i++) {
        if ($body[$i] -ne "push $($pushOrder[$i])") { throw "$what push $i is '$($body[$i])', expected push $($pushOrder[$i])" }
    }
    if ($body[15] -ne 'cld') { throw "${what}: CLD must immediately follow the GPR saves (found '$($body[15])')" }
    if ($body[16] -ne 'mov r12,rsp') { throw "${what}: frame pointer must be saved in R12 right after CLD (found '$($body[16])')" }
}
function Assert-ResumeTail($body, [int]$iretIndex, [string]$what) {
    if ($body[$iretIndex - 1] -ne 'add rsp,0x10') { throw "${what}: must drop exactly 16 bytes (vector + error) before IRETQ" }
    for ($i = 0; $i -lt 15; $i++) {
        $insn = $body[$iretIndex - 16 + $i]
        if ($insn -ne "pop $($popOrder[$i])") { throw "${what}: resume pop $i is '$insn', expected pop $($popOrder[$i])" }
    }
}

# Ordinary common entry (linked view, symbol names resolved).
$common = Get-SymbolBody $linkedDump 'gxos_amd64_exception_common'
Assert-SaveCldFrame $common 'common entry'
# Ownership guard, all before the first stack switch or state write.
$claim = Find-Index $common '^mov QWORD PTR \[rip\+0x[0-9a-f]+\],0x1 .*<gxos_amd64_exception_depth>'
$firstSwitch = Find-Index $common '^lea rsp,'
if ($claim -lt 0 -or $firstSwitch -lt 0 -or $claim -gt $firstSwitch) { throw 'common entry: depth must be claimed before the stack switch' }
Assert-Order $common @(
    '^cmp QWORD PTR \[rip\+0x[0-9a-f]+\],0x0 .*<gxos_amd64_fatal_latch>', '^jne .*<gxos_amd64_exception_nested>',
    '^cmp QWORD PTR \[rip\+0x[0-9a-f]+\],0x0 .*<gxos_amd64_exception_depth>', '^jne .*<gxos_amd64_exception_nested>',
    '^lea rax,.*<gxos_exception_stack>$', '^cmp r12,rax', '^jbe ',
    '^lea rax,.*<gxos_exception_stack_end>', '^cmp r12,rax', '^jbe .*<gxos_amd64_exception_nested>',
    '<gxos_amd64_exception_depth>', '^mov QWORD PTR .*,r12 .*<gxos_amd64_exception_active_frame>',
    '^lea rsp,.*<gxos_exception_stack_end>', '^and rsp,0xfffffffffffffff0', '^sub rsp,0x20', '^mov rcx,r12',
    '^call .*<gxos_native_exception_dispatch>', '^mov rbx,rax', '^call .*<gxos_amd64_exception_stack_intact>',
    '^test al,al', '^je .*<gxos_amd64_exception_fail_stop>') 'common entry'
for ($i = 0; $i -lt $claim; $i++) {
    if ($common[$i] -match '^(mov|and|sub|lea) rsp' -or $common[$i] -match '^call ') { throw "common entry: '$($common[$i])' before the depth claim" }
}
$calls = @($common | Where-Object { $_ -match '^call ' })
if ($calls.Count -ne 2) { throw "common entry: expected exactly two CALLs, found $($calls.Count)" }
$iret = @($common | Where-Object { $_ -eq 'iretq' })
if ($iret.Count -ne 1) { throw 'common entry: expected exactly one IRETQ' }
$iretIndex = $common.IndexOf('iretq')
Assert-ResumeTail $common $iretIndex 'common entry'
if ($common[$iretIndex - 19] -ne 'mov rsp,r12' -or
    $common[$iretIndex - 18] -notmatch '^mov QWORD PTR .*,0x0 .*<gxos_amd64_exception_active_frame>' -or
    $common[$iretIndex - 17] -notmatch '^mov QWORD PTR .*,0x0 .*<gxos_amd64_exception_depth>') {
    throw 'common entry: resume must leave the exception stack (mov rsp,r12) and then release active frame and depth'
}
$recoverJump = $common.IndexOf('jmp rdx')
if ($recoverJump -lt 3 -or $common[$recoverJump - 3] -ne 'mov rsp,rcx' -or
    $common[$recoverJump - 1] -notmatch '<gxos_amd64_exception_depth>') {
    throw 'common entry: recovery must switch to the recorded stack before releasing depth and jumping'
}
$commonText = $common -join "`n"
if ($commonText -notmatch 'cmp rbx,0x1' -or $commonText -notmatch 'test rcx,rcx' -or $commonText -notmatch 'test rdx,rdx') { throw 'common entry: recovery disposition or continuation checks missing' }

# Rejected nested entry: claims the latch with LOCK CMPXCHG, reports on the
# nested-fatal stack, never IRETQs.
$nested = Get-SymbolBody $linkedDump 'gxos_amd64_exception_nested'
Assert-Order $nested @('^mov rbx,QWORD PTR \[r12\+0x78\]', '^lea rcx,\[rbx\+0x1\]', '^xor eax,eax',
    '^lock cmpxchg QWORD PTR .*,rcx .*<gxos_amd64_fatal_latch>', '^jne .*<gxos_amd64_secondary_fatal>',
    '^lea rsp,.*<gxos_amd64_nested_fatal_stack_end>', '^and rsp,0xfffffffffffffff0', '^sub rsp,0x20', '^mov rcx,r12',
    '^mov rdx,QWORD PTR .*<gxos_amd64_exception_active_frame>', '^call .*<gxos_amd64_nested_exception_fatal>',
    '^jmp .*<gxos_amd64_exception_fail_stop>') 'nested entry'
if (($nested | Where-Object { $_ -match 'iretq|^ret' }).Count -ne 0) { throw 'nested entry must not return' }
if ((Find-Index $nested '^(push|mov QWORD PTR \[r12)') -ge 0) { throw 'nested entry must not write to the interrupted stack' }

$fail = Get-SymbolBody $linkedDump 'gxos_amd64_exception_fail_stop'
if ($fail.Count -ne 3 -or $fail[0] -ne 'cli' -or $fail[1] -ne 'hlt' -or $fail[2] -notmatch '^jmp .*<gxos_amd64_exception_fail_stop.halt>') { throw "fail-stop must be cli; hlt; jmp hlt ($($fail -join ' | '))" }
$secondary = Get-SymbolBody $linkedDump 'gxos_amd64_secondary_fatal'
Assert-Order $secondary @('<gxos_amd64_secondary_fatal_vector>', '^lock inc QWORD PTR .*<gxos_amd64_secondary_fatal_count>') 'secondary fatal'
# It falls through into gxos_amd64_exception_fail_stop (no jump, no report).
if ($secondary.Count -ne 2) { throw 'secondary fatal must record and fall through to the fail-stop' }

# Emergency entry: stays on the IST stack, claims the latch, one report CALL,
# halts; the only IRETQ is the counted NMI-during-fatal return.
$emergency = Get-SymbolBody $linkedDump 'gxos_amd64_emergency_common'
Assert-SaveCldFrame $emergency 'emergency entry'
Assert-Order $emergency @('^mov rbx,QWORD PTR \[r12\+0x78\]', '^cmp QWORD PTR .*,0x0 .*<gxos_amd64_fatal_latch>', '^je ',
    '^cmp rbx,0x2', '^je .*nmi_during_fatal', '^lea rcx,\[rbx\+0x1\]', '^xor eax,eax',
    '^lock cmpxchg QWORD PTR .*,rcx .*<gxos_amd64_fatal_latch>', '^jne .*<gxos_amd64_secondary_fatal>',
    '^and rsp,0xfffffffffffffff0', '^sub rsp,0x20', '^mov rcx,r12', '^call .*<gxos_amd64_emergency_fatal>',
    '^jmp .*<gxos_amd64_emergency_halt>', '^lock inc QWORD PTR .*<gxos_amd64_nmi_during_fatal_count>', '^mov rsp,r12') 'emergency entry'
if ((Find-Index $emergency '^(lea|mov) rsp,(?!r12)') -ge 0) { throw 'emergency entry must not leave its IST stack' }
if (($emergency | Where-Object { $_ -match '^call ' }).Count -ne 1) { throw 'emergency entry: expected exactly one CALL' }
if (($emergency | Where-Object { $_ -eq 'iretq' }).Count -ne 1) { throw 'emergency entry: expected exactly one IRETQ (NMI during fatal)' }
Assert-ResumeTail $emergency ($emergency.IndexOf('iretq')) 'emergency NMI-during-fatal return'
$halt = Get-SymbolBody $linkedDump 'gxos_amd64_emergency_halt'
if ($halt.Count -ne 3 -or $halt[0] -ne 'cli' -or $halt[1] -ne 'hlt') { throw 'emergency halt must be cli; hlt; jmp' }

# Linked stack symbols: page-aligned and in contract order.
$symbols = & $objdump.Source -t $testExecutable
$stackNames = @('gxos_exception_stack', 'gxos_amd64_nested_fatal_stack', 'gxos_amd64_irq_stack', 'gxos_amd64_nmi_stack', 'gxos_amd64_double_fault_stack', 'gxos_amd64_machine_check_stack')
$stackSizes = @(16384, 8192, 16384, 8192, 8192, 8192)
$symbolLines = @()
for ($i = 0; $i -lt $stackNames.Count; $i++) {
    $b = $symbols | Where-Object { $_ -match "\s$($stackNames[$i])$" } | Select-Object -First 1
    $e = $symbols | Where-Object { $_ -match "\s$($stackNames[$i])_end$" } | Select-Object -First 1
    if (-not $b -or -not $e) { throw "linked symbol for $($stackNames[$i]) missing" }
    $bv = [Convert]::ToUInt64(($b -split '\s+')[-2], 16)
    $ev = [Convert]::ToUInt64(($e -split '\s+')[-2], 16)
    $symbolLines += ('{0} offset=0x{1:x} bytes={2}' -f $stackNames[$i], $bv, ($ev - $bv))
    if ($ev - $bv -ne $stackSizes[$i]) { throw "$($stackNames[$i]) linked size $($ev - $bv)" }
}
$symbolLines | Set-Content -LiteralPath (Join-Path $outputPath 'interrupt-stack-symbols.txt') -Encoding ascii

# CPL3 exit stub: CLD after the 15 GPR saves and before the dispatcher call.
$taskDump = & $objdump.Source -dr -M intel --no-show-raw-insn $taskObject
$taskDump | Set-Content -LiteralPath (Join-Path $outputPath 'protected_task.disassembly.txt') -Encoding ascii
$exit = Get-SymbolBody $taskDump 'gxos_amd64_user_exit_stub'
$exitPushes = @('rax', 'rcx', 'rdx', 'rbx', 'rbp', 'rsi', 'rdi', 'r8', 'r9', 'r10', 'r11', 'r12', 'r13', 'r14', 'r15')
for ($i = 0; $i -lt 15; $i++) {
    if ($exit[$i] -ne "push $($exitPushes[$i])") { throw "user exit push $i is '$($exit[$i])'" }
}
if ($exit[15] -ne 'cld') { throw "user exit: CLD must follow the GPR saves (found '$($exit[15])')" }
$exitCall = [Array]::FindIndex($exit.ToArray(), [Predicate[string]]{ param($x) $x -match '^call ' })
if ($exitCall -lt 16 -or $exit[$exitCall] -notmatch 'gxos_amd64_user_exit_dispatch') { throw 'user exit: dispatcher call not found after CLD' }

$irqStatus = 'not-checked (no -KernelObjectDirectory)'
if ($KernelObjectDirectory) {
    $interruptsObject = Get-ChildItem -LiteralPath $KernelObjectDirectory -Recurse -Filter 'interrupts.o' | Select-Object -First 1
    if (-not $interruptsObject) { throw "interrupts.o not found under $KernelObjectDirectory" }
    $irqDump = & $objdump.Source -dr -M intel --no-show-raw-insn $interruptsObject.FullName
    $irqDump | Set-Content -LiteralPath (Join-Path $outputPath 'interrupts.disassembly.txt') -Encoding ascii
    for ($n = 0; $n -lt 16; $n++) {
        $irq = Get-SymbolBody $irqDump "irq_stub_$n"
        $call = [Array]::FindIndex($irq.ToArray(), [Predicate[string]]{ param($x) $x -match '^call ' })
        if ($call -lt 2) { throw "irq_stub_${n}: call not found" }
        if ($irq[$call - 2] -ne 'cld' -or $irq[$call - 1] -ne ('mov ecx,0x{0:x}' -f $n)) { throw "irq_stub_${n}: expected 'cld; mov ecx,$n' before the call, found '$($irq[$call - 2])' '$($irq[$call - 1])'" }
        if ($irq[$irq.Count - 1] -ne 'iretq') { throw "irq_stub_${n}: does not end with IRETQ" }
    }
    $exceptionInline = $irqDump | Where-Object { $_ -match '<exception_stub_\d+>:' }
    if ($exceptionInline) { throw 'interrupts.o still defines inline exception stubs' }
    $kernelEntry = Get-ChildItem -LiteralPath $KernelObjectDirectory -Recurse -Filter 'exception_entry.o' | Select-Object -First 1
    if ($kernelEntry) {
        $a = (& $objdump.Source -dr -M intel --no-show-raw-insn $kernelEntry.FullName | Select-Object -Skip 3) -join "`n"
        $b = ($entryDump | Select-Object -Skip 3) -join "`n"
        if ($a -ne $b) { throw 'kernel exception_entry.o differs from the hosted production object' }
    }
    $irqStatus = "checked $($interruptsObject.FullName)"
}

# ---------------------------------------------------------------------------
# Mutation runs: each known-bad variant of the production entry must fail.
# ---------------------------------------------------------------------------
$mutationStatus = 'skipped'
if (-not $NoMutations) {
    $source = [IO.File]::ReadAllText($entrySource)
    $mutations = [ordered]@{
        'no-nesting-guard' = @{ Find = '(?m)^\s+cmp qword \[gxos_amd64_exception_depth\], 0\r?\n\s+jne gxos_amd64_exception_nested\r?\n'; Replace = '' }
        'no-latch-guard' = @{ Find = '(?m)^\s+cmp qword \[gxos_amd64_fatal_latch\], 0\r?\n\s+jne gxos_amd64_exception_nested\r?\n'; Replace = '' }
        'shared-irq-exception-stack' = @{ Find = 'INTERRUPT_STACK gxos_amd64_irq_stack, 16384, gxos_amd64_irq_stack_end'; Replace = "global gxos_amd64_irq_stack`nglobal gxos_amd64_irq_stack_end`ngxos_amd64_irq_stack equ gxos_exception_stack`ngxos_amd64_irq_stack_end equ gxos_exception_stack_end" }
        'emergency-resumes' = @{ Find = '(?m)^\s+call gxos_amd64_emergency_fatal\r?\n\s+jmp gxos_amd64_emergency_halt'; Replace = "    call gxos_amd64_emergency_fatal`n    jmp .nmi_during_fatal" }
        'latch-overwrite' = @{ Find = '(?m)^\s+xor eax, eax\r?\n\s+lock cmpxchg \[gxos_amd64_fatal_latch\], rcx[^\r\n]*\r?\n\s+jnz gxos_amd64_secondary_fatal\r?\n\s+lea rsp, \[gxos_amd64_nested_fatal_stack_end\]'; Replace = "    xchg [gxos_amd64_fatal_latch], rcx`n    test rcx, rcx`n    jnz gxos_amd64_secondary_fatal`n    lea rsp, [gxos_amd64_nested_fatal_stack_end]" }
        'no-canary-check' = @{ Find = '(?m)^\s+test al, al\r?\n\s+jz gxos_amd64_exception_fail_stop\r?\n'; Replace = '' }
        'old-mf-ac-classification' = @{ Find = 'EXCEPTION_STUB_NO_ERROR 16(\s+); #MF'; Replace = 'EXCEPTION_STUB_HW_ERROR 16$1; #MF' }
        'no-cld' = @{ Find = '(?m)^    cld                             ; Microsoft x64: DF=0 on every call\r?\n'; Replace = '' }
        'resume-drops-8' = @{ Find = '(?m)^    add rsp, 16                     ; vector \+'; Replace = '    add rsp, 8 ; vector +' }
    }
    $results = @()
    foreach ($name in $mutations.Keys) {
        $m = $mutations[$name]
        $mutated = [regex]::Replace($source, $m.Find, $m.Replace)
        if ($mutated -eq $source) { throw "mutation $name did not apply" }
        $path = Join-Path $outputPath "exception_entry.mutant-$name.asm"
        [IO.File]::WriteAllText($path, $mutated)
        $r = $null
        try { $r = Invoke-Harness $path "-mutant-$name" } catch { $r = [pscustomobject]@{ Exit = -1; Output = @("build: $($_.Exception.Message)") } }
        $summary = ($r.Output | Where-Object { $_ -match '^checks=' } | Select-Object -Last 1)
        if (-not $summary) { $summary = "exit=$($r.Exit) (crashed or did not build)" }
        $results += "$name : exit=$($r.Exit) $summary"
        if ($r.Exit -eq 0) { throw "mutation $name was NOT detected" }
    }
    $results | Set-Content -LiteralPath (Join-Path $outputPath 'mutations.txt') -Encoding ascii
    $results | ForEach-Object { Write-Output "MUTANT-DETECTED $_" }
    $mutationStatus = "$($results.Count) detected"
}

Write-Output 'PASS: 32-vector error-code classification, normalized frame, GPR preservation, DF clear in dispatcher and restored by IRETQ, ABI alignment/shadow space, exact stack cleanup, recovery continuation, malformed-frame rejection'
Write-Output 'PASS: CPU7C2 stack layout and IST contract, exception during IRQ dispatch, nested-entry rejection and fatal path, NMI/#DF/#MC emergency entries, NMI during fatal, secondary fatal, canary fail-stop'
Write-Output 'PASS: emitted assembly of exception_entry.obj (object and linked), the CPL3 exit stub and the linked stack symbols'
Write-Output "IRQ_STUBS=$irqStatus"
Write-Output "MUTATIONS=$mutationStatus"
Write-Output 'LIMIT: hosted CPL3 execution of the production stub object; IST switches are simulated by the harness; not hardware exception delivery'
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $testExecutable -Algorithm SHA256).Hash.ToLowerInvariant())"
Write-Output "ENTRY_OBJECT_SHA256=$((Get-FileHash -LiteralPath $entryObject -Algorithm SHA256).Hash.ToLowerInvariant())"
