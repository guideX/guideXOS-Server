<#
DOTNET_RECOVERY3-R1 hosted regression for the AMD64 privilege foundation.

Runs on the host only. Nothing here enters CPL3, boots QEMU or uses QAC.

  1. Compiles and runs tests/amd64_privilege_foundation_test.cpp (descriptor,
     TSS, IST, RSP0, loaded-state and fail-closed validation logic used by
     kernel/core/interrupts.cpp).
  2. Runs the unmodified shared S22R28 contract regression
     (scripts/test-amd64-protected-task-contract.ps1).
  3. Compares kernel/arch/amd64/amd64_privilege_contract.inc with the C++
     contract values.
  4. Assembles protected_task.asm: it must refuse to assemble without the
     CPL3 diagnostic define, and with it the emitted instructions must match
     the contract (selectors, IRETQ frame, exit-frame push order, cld, FS/GS
     base restore after the selector reload).
  5. Source gates: no C++ caller of gxos_amd64_enter_user, no vector 0x80
     gate, the NativeAOT expected-PF path and IRQ gates unchanged, Makefile
     gating present, NativeAOT TLS/runtime sources unchanged from the base.
  6. Optional: -ProductionObjDir / -DiagnosticObjDir / -ProductionKernel /
     -DiagnosticKernel check the built objects and kernels.
#>
param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    [string]$BaseRevision = 'cac8f3d6fb949971e460b6f767c633e07249769c',
    [string]$ProductionObjDir,
    [string]$DiagnosticObjDir,
    [string]$ProductionKernel,
    [string]$DiagnosticKernel
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$script:checks = 0
$script:failures = New-Object System.Collections.Generic.List[string]
function Check([bool]$condition, [string]$name) {
    $script:checks++
    if (-not $condition) {
        $script:failures.Add($name)
        Write-Output "FAIL $name"
    }
}

function Resolve-Tool([string]$name) {
    $cmd = Get-Command $name -ErrorAction SilentlyContinue
    if (-not $cmd) { throw "Required tool '$name' was not found on PATH" }
    return $cmd.Source
}

$gxx = Resolve-Tool 'g++'
$nasm = Resolve-Tool 'nasm'
$objdump = Resolve-Tool 'objdump'
$nm = Resolve-Tool 'nm'

# ---------------------------------------------------------------- 1. logic
$testSource = Join-Path $repoRoot 'tests\amd64_privilege_foundation_test.cpp'
$testExe = Join-Path $outputPath 'amd64_privilege_foundation_test.exe'
$compileArgs = @('-std=c++14', '-O2', '-Wall', '-Wextra', '-Werror', '-fno-exceptions', '-fno-rtti', $testSource, '-o', $testExe)
& $gxx @compileArgs
if ($LASTEXITCODE -ne 0) { throw "privilege foundation test compile failed ($LASTEXITCODE)" }
$testOutput = & $testExe
$testExit = $LASTEXITCODE
$testOutput | Set-Content -LiteralPath (Join-Path $outputPath 'foundation-test.txt') -Encoding utf8
$testOutput | ForEach-Object { Write-Output $_ }
Check ($testExit -eq 0) 'foundation logic test exit code'
$summary = $testOutput | Where-Object { $_ -match '^AMD64_PRIVILEGE_FOUNDATION checks=(\d+) failures=(\d+)$' } | Select-Object -Last 1
Check ($null -ne $summary) 'foundation logic test summary line'
$logicChecks = 0; $logicFailures = -1
if ($summary -match 'checks=(\d+) failures=(\d+)') { $logicChecks = [int]$Matches[1]; $logicFailures = [int]$Matches[2] }
Check ($logicFailures -eq 0) 'foundation logic test failures=0'

# ---------------------------------------------------------------- 2. shared contract
$contractDir = Join-Path $outputPath 'contract'
$contractOutput = & (Join-Path $repoRoot 'scripts\test-amd64-protected-task-contract.ps1') -OutputDirectory $contractDir
Check ($?) 'shared S22R28 contract regression'
$contractOutput | Set-Content -LiteralPath (Join-Path $outputPath 'contract-test.txt') -Encoding utf8

# ---------------------------------------------------------------- 3. asm include vs C++
$dump = & $testExe --dump-contract
$cppValues = @{}
foreach ($line in $dump) { if ($line -match '^(\w+)=(\S+)$') { $cppValues[$Matches[1]] = [Convert]::ToUInt64(($Matches[2] -replace '^0x',''), $(if ($Matches[2] -like '0x*') {16} else {10})) } }
$incPath = Join-Path $repoRoot 'kernel\arch\amd64\amd64_privilege_contract.inc'
$incValues = @{}
foreach ($line in Get-Content -LiteralPath $incPath) {
    if ($line -match '^\s*%define\s+(\w+)\s+(\S+)') {
        $raw = $Matches[2]
        $incValues[$Matches[1]] = [Convert]::ToUInt64(($raw -replace '^0x',''), $(if ($raw -like '0x*') {16} else {10}))
    }
}
Check ($incValues.Count -eq $cppValues.Count -and $incValues.Count -gt 0) "contract .inc defines ($($incValues.Count)) match C++ dump ($($cppValues.Count))"
foreach ($key in $cppValues.Keys) {
    Check ($incValues.ContainsKey($key) -and $incValues[$key] -eq $cppValues[$key]) "contract .inc $key"
}

# ---------------------------------------------------------------- 4. assembly
$asm = Join-Path $repoRoot 'kernel\arch\amd64\protected_task.asm'
$incDir = (Join-Path $repoRoot 'kernel\arch\amd64') + '\'
$asmRefused = Join-Path $outputPath 'protected_task.nodefine.o'
$refuseLog = & $nasm -f win64 "-I$incDir" $asm -o $asmRefused 2>&1
$refuseExit = $LASTEXITCODE
Check ($refuseExit -ne 0 -and ($refuseLog -join "`n") -match 'CPL3-diagnostic only') 'protected_task.asm refuses to assemble outside the CPL3 diagnostic profile'
Check (-not (Test-Path -LiteralPath $asmRefused) -or (Get-Item -LiteralPath $asmRefused).Length -eq 0) 'no object emitted without the diagnostic define'

$asmObj = Join-Path $outputPath 'protected_task.o'
& $nasm -f win64 -DGXOS_ENABLE_CPL3_DIAGNOSTIC "-I$incDir" $asm -o $asmObj
Check ($LASTEXITCODE -eq 0) 'protected_task.asm assembles in the CPL3 diagnostic profile'
$dis = & $objdump -d -M intel --no-show-raw-insn $asmObj
$dis | Set-Content -LiteralPath (Join-Path $outputPath 'protected_task.disasm.txt') -Encoding utf8

function Get-Function([string[]]$lines, [string]$symbol) {
    $out = New-Object System.Collections.Generic.List[string]
    $inside = $false
    foreach ($l in $lines) {
        if ($l -match '^[0-9a-f]+ <([^>]+)>:') { $inside = ($Matches[1] -eq $symbol); continue }
        if ($inside -and $l -match '^\s+[0-9a-f]+:\s+(.+?)\s*$') { $out.Add(($Matches[1] -replace '\s+', ' ')) }
    }
    return ,$out.ToArray()
}
$enter = Get-Function $dis 'gxos_amd64_enter_user'
$exit = Get-Function $dis 'gxos_amd64_user_exit_stub'
Check ($enter.Count -gt 40) 'enter_user disassembled'
Check ($exit.Count -gt 30) 'user_exit_stub disassembled'
$enterText = $enter -join "`n"
Check ($enterText -match 'push 0x1b\npush r13\npush 0x2\npush 0x23\npush r12') 'IRETQ frame: SS 0x1B, RSP, RFLAGS 0x2, CS 0x23, RIP'
Check (([regex]::Matches($enterText, 'iretq')).Count -eq 1) 'enter_user has exactly one IRETQ'
Check ($enterText -match 'cli') 'enter_user clears IF before building the frame'
Check ($enterText -match 'mov ax,0x1b') 'enter_user loads user data selector'
Check ($enterText -match 'mov ecx,0xc0000100' -and $enterText -match 'mov ecx,0xc0000101') 'enter_user saves FS/GS bases'
foreach ($r in 'eax','ebx','ecx','edx','esi','edi','ebp','r8d','r9d','r10d','r11d','r12d','r13d','r14d','r15d') {
    Check ($enterText -match "xor $r,$r") "enter_user scrubs $r before IRETQ"
}
$expectedPushes = @('push rax','push rcx','push rdx','push rbx','push rbp','push rsi','push rdi','push r8','push r9','push r10','push r11','push r12','push r13','push r14','push r15')
Check ((($exit | Select-Object -First 15) -join '|') -eq ($expectedPushes -join '|')) 'exit stub push order defines UserExitFrame (rax first, r15 last)'
Check ($exit[15] -eq 'cld') 'exit stub clears DF immediately after the GPR saves (CPU7C1)'
$callIndex = [Array]::FindIndex($exit, [Predicate[string]]{ param($x) $x -like 'call*' })
Check ($callIndex -gt 15) 'exit stub calls the dispatcher after saving state'
$after = $exit[($callIndex + 1)..($exit.Count - 1)]
$lastGsLoad = [Array]::FindLastIndex($after, [Predicate[string]]{ param($x) $x -eq 'mov gs,eax' -or $x -eq 'mov gs,ax' })
$gsRestore = [Array]::FindLastIndex($after, [Predicate[string]]{ param($x) $x -eq 'mov ecx,0xc0000101' })
$fsRestore = [Array]::FindLastIndex($after, [Predicate[string]]{ param($x) $x -eq 'mov ecx,0xc0000100' })
$popf = [Array]::FindLastIndex($after, [Predicate[string]]{ param($x) $x -eq 'popf' -or $x -eq 'popfq' })
Check ($lastGsLoad -ge 0) 'exit stub reloads kernel selectors'
Check ($gsRestore -gt $lastGsLoad -and $fsRestore -gt $lastGsLoad) '.NET: FS/GS base MSRs restored after the selector reload (NativeAOT TLS)'
Check ($popf -gt $gsRestore) 'kernel RFLAGS restored after the base MSRs'
Check ((($after -join "`n") -match 'mov ax,0x10')) 'exit stub restores kernel data selector 0x10'
Check (-not (($exit -join "`n") -match 'iretq')) 'exit stub never IRETs back to the task'

$syms = & $nm $asmObj
Check (($syms -join "`n") -match ' B gxos_amd64_user_entry_stack_top' -or ($syms -join "`n") -match ' b gxos_amd64_user_entry_stack_top') 'transition stack symbol in BSS'

# ---------------------------------------------------------------- 5. source gates
$kernelRoot = Join-Path $repoRoot 'kernel'
$cxxFiles = Get-ChildItem -LiteralPath $kernelRoot -Recurse -File -Include *.cpp,*.h,*.hpp,*.c
$enterCallers = $cxxFiles | Select-String -Pattern 'gxos_amd64_enter_user\s*\(' -List
Check ($enterCallers.Count -eq 0) "no C++ declaration or call of gxos_amd64_enter_user ($(@($enterCallers | ForEach-Object { $_.Path }) -join ', '))"
$runDiag = $cxxFiles | Select-String -Pattern 'run_cpl3_diagnostic\s*\(' -List
Check ($runDiag.Count -eq 0) 'Main run_cpl3_diagnostic lifecycle not ported in R1'

$interrupts = Get-Content -Raw -LiteralPath (Join-Path $kernelRoot 'core\interrupts.cpp')
Check (-not ($interrupts -match 'set_idt_entry\(\s*0x80')) 'no vector 0x80 gate installed'
Check (-not ($interrupts -match '0xEE')) 'no DPL3 gate type in interrupts.cpp'
Check ($interrupts -match 'set_idt_entry\(14, reinterpret_cast<uint64_t>\(page_fault_stub\), 0x8E\);') 'page-fault gate (NativeAOT expected-PF path) unchanged'
Check ($interrupts -match 'dispatch_expected_page_fault') 'expected-PF dispatch retained'
Check ($interrupts -match 'set_idt_entry\(kIRQBase \+ i,\s*reinterpret_cast<uint64_t>\(s_stubs\[i\]\),\s*0x8E\);') 'IRQ gates unchanged (IST0)'
Check ($interrupts -match 'privilege_foundation_fail_stop') 'fail-stop on invalid foundation'
Check ($interrupts -match '"ltr %0"' -and $interrupts -match '"str %0"' -and $interrupts -match '"sgdt %0"') 'TSS installed and read back'

$makefile = Get-Content -Raw -LiteralPath (Join-Path $kernelRoot 'Makefile')
Check ($makefile -match 'CPL3_DIAGNOSTIC \?= 0') 'CPL3 diagnostic defaults off'
Check ($makefile -match 'filter-out arch/amd64/protected_task\.asm') 'protected_task.asm excluded from default profile'
Check ($makefile -match 'must be selected with CPL3_DIAGNOSTIC=1') 'define cannot be smuggled through EXTRA_CFLAGS'

# NativeAOT TLS / runtime / expected-PF users must be untouched by R1.
Push-Location $repoRoot
try {
    $protected = @(
        'kernel/core/nativeaot_application.cpp',
        'kernel/core/include/kernel/nativeaot_application.h',
        'tools/dotnet/runtime-pack',
        'samples/managed'
    )
    $null = & git --no-optional-locks cat-file -e "$BaseRevision^{commit}" 2>$null
    Check ($LASTEXITCODE -eq 0) "base revision $BaseRevision present"
    foreach ($p in $protected) {
        if (-not (Test-Path -LiteralPath (Join-Path $repoRoot $p))) { continue }
        & git --no-optional-locks diff --quiet $BaseRevision -- $p
        Check ($LASTEXITCODE -eq 0) "unchanged since base: $p"
    }
    # runtime/ left this list in RECOVERY3-R3A2: the bare-metal VM backend keeps
    # commit/protect bookkeeping in PageRecord instead of 32 KiB stack arrays that
    # overflowed the boot stack (scripts/test-dotnet-vm-commit-stack.ps1 covers it).
    # Every other runtime/ path stays pinned below.
    $runtimeChanged = @(& git --no-optional-locks diff --name-only $BaseRevision -- runtime | Where-Object { $_ })
    Check ($runtimeChanged.Count -eq 0 -or ($runtimeChanged.Count -eq 1 -and $runtimeChanged[0] -eq 'runtime/memory/guidexos_virtual_memory_region_baremetal.cpp')) 'runtime/ unchanged except the R3A2 VM backend'
    $gsWriter = Select-String -LiteralPath (Join-Path $repoRoot 'kernel\core\nativeaot_application.cpp') -Pattern 'kGsBaseMsr = 0xC0000101u'
    Check ($null -ne $gsWriter) 'NativeAOT GS-base TLS bridge still present'
}
finally { Pop-Location }

# ---------------------------------------------------------------- 6. built artifacts
function Test-ObjDir([string]$dir, [bool]$diagnostic) {
    $label = if ($diagnostic) { 'diagnostic' } else { 'production' }
    $intObj = Join-Path $dir 'core\interrupts.o'
    Check (Test-Path -LiteralPath $intObj) "$label interrupts.o exists"
    if (Test-Path -LiteralPath $intObj) {
        $d = (& $objdump -d -M intel --no-show-raw-insn $intObj) -join "`n"
        Check ($d -match '\bltr\b') "$label interrupts.o executes LTR"
        Check ($d -match '\bsgdt\b') "$label interrupts.o reads back GDTR"
        Check ($d -match '\blgdt\b') "$label interrupts.o loads the GDT"
    }
    $ptObj = Join-Path $dir 'arch\protected_task.o'
    Check ((Test-Path -LiteralPath $ptObj) -eq $diagnostic) "$label protected_task.o presence=$diagnostic"
}
function Test-Kernel([string]$path, [bool]$diagnostic) {
    $label = if ($diagnostic) { 'diagnostic' } else { 'production' }
    Check (Test-Path -LiteralPath $path) "$label kernel exists"
    if (-not (Test-Path -LiteralPath $path)) { return }
    $s = (& $nm $path) -join "`n"
    Check (($s -match 'gxos_exception_stack')) "$label kernel has gxos_exception_stack"
    Check (($s -match 'gxos_amd64_enter_user') -eq $diagnostic) "$label kernel enter_user linked=$diagnostic"
    Check (($s -match 'gxos_amd64_user_exit_dispatch') -eq $diagnostic) "$label kernel exit dispatcher linked=$diagnostic"
    Write-Output "$($label.ToUpperInvariant())_KERNEL_SHA256=$((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash)"
}
if ($ProductionObjDir) { Test-ObjDir $ProductionObjDir $false }
if ($DiagnosticObjDir) { Test-ObjDir $DiagnosticObjDir $true }
if ($ProductionKernel) { Test-Kernel $ProductionKernel $false }
if ($DiagnosticKernel) { Test-Kernel $DiagnosticKernel $true }

$total = $script:checks + $logicChecks
Write-Output "SCRIPT_CHECKS=$($script:checks) SCRIPT_FAILURES=$($script:failures.Count)"
Write-Output "LOGIC_CHECKS=$logicChecks LOGIC_FAILURES=$logicFailures"
Write-Output "TEST_EXE_SHA256=$((Get-FileHash -LiteralPath $testExe -Algorithm SHA256).Hash.ToLowerInvariant())"
if ($script:failures.Count -gt 0 -or $logicFailures -ne 0) {
    Write-Output 'AMD64_PRIVILEGE_FOUNDATION_HOSTED=FAIL'
    exit 1
}
Write-Output "AMD64_PRIVILEGE_FOUNDATION_HOSTED=PASS total_checks=$total"
