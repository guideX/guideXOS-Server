param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    # Optional kernel object directory from a real AMD64 build. When given, the
    # PIC port-I/O call sites in interrupts.o are disassembled and checked.
    [string]$KernelObjectDirectory,
    # Skip the mutation runs.
    [switch]$NoMutations
)

# CPU7C3: legacy 8259A PIC classification and acknowledgment.
#  1. tests/pic8259_ack_test.cpp against the production pic8259.h;
#  2. known-bad copies of pic8259.h, each of which must fail;
#  3. a source scan: one PIC EOI owner, no handler-side EOIs;
#  4. optionally, the emitted PIC I/O in a real kernel interrupts.o.

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$compiler = Get-Command g++ -ErrorAction Stop
$headerPath = Join-Path $repoRoot 'kernel\core\include\kernel\pic8259.h'
$testSource = Join-Path $repoRoot 'tests\pic8259_ack_test.cpp'

function Invoke-Harness([string]$includeRoot, [string]$tag) {
    $exe = Join-Path $outputPath "pic8259_ack_test$tag.exe"
    $compilerArgs = @('-std=c++14', '-O2', '-Wall', '-Wextra', '-Werror', '-I', $includeRoot, $testSource, '-o', $exe)
    $cc = @(& $compiler.Source @compilerArgs 2>&1 | ForEach-Object { "$_" })
    if ($LASTEXITCODE -ne 0) { return [pscustomobject]@{ Exit = -1; Output = @('compile failed') + $cc; Compiled = $false } }
    $out = & $exe 2>&1
    return [pscustomobject]@{ Exit = $LASTEXITCODE; Output = $out; Compiled = $true }
}

# 1. Production header.
$run = Invoke-Harness $repoRoot ''
$run.Output | ForEach-Object { Write-Output $_ }
if (-not $run.Compiled -or $run.Exit -ne 0) { throw "PIC acknowledgment test failed (exit $($run.Exit))" }
$summary = ($run.Output | Select-String 'checks=(\d+) failures=(\d+)').Matches[0]
Write-Output "production: checks=$($summary.Groups[1].Value) failures=$($summary.Groups[2].Value)"

# 2. Mutations of the production header. Each must be rejected.
if (-not $NoMutations) {
    $original = ([IO.File]::ReadAllText($headerPath)) -replace "`r`n", "`n"
    $mutations = [ordered]@{
        'non-specific-eoi' = @('static_cast<uint8_t>(kOcw2SpecificEoi | (line & 0x07u))', 'static_cast<uint8_t>(0x20u + 0u * line)')
        'no-irq7-isr-check' = @('if ((isr & (1u << kSpuriousLine)) == 0u) return IrqClass::SpuriousMaster;', '(void)isr;')
        'irr-instead-of-isr' = @('constexpr uint8_t kOcw3ReadIsr     = 0x0B;', 'constexpr uint8_t kOcw3ReadIsr     = 0x0A;')
        'irq15-reads-master-isr' = @('const uint8_t isr = read_isr(io, kSlaveCommand);', 'const uint8_t isr = read_isr(io, kMasterCommand);')
        'no-ocw3-restore' = @("    io.out8(command_port, kOcw3ReadIrr);`n", '')
        'spurious15-no-master-eoi' = @("    case IrqClass::SpuriousSlave:`n        io.out8(kMasterCommand, specific_eoi(kCascadeLine));`n        ++c.master_eoi;`n", "    case IrqClass::SpuriousSlave:`n")
        'spurious15-slave-eoi-too' = @("    case IrqClass::SpuriousSlave:`n        io.out8(kMasterCommand, specific_eoi(kCascadeLine));", "    case IrqClass::SpuriousSlave:`n        io.out8(kSlaveCommand, specific_eoi(7));`n        io.out8(kMasterCommand, specific_eoi(kCascadeLine));")
        'master-eoi-before-slave' = @("            io.out8(kSlaveCommand, specific_eoi(static_cast<uint8_t>(irq - 8u)));`n            ++c.slave_eoi;`n            io.out8(kMasterCommand, specific_eoi(kCascadeLine));", "            io.out8(kMasterCommand, specific_eoi(kCascadeLine));`n            io.out8(kSlaveCommand, specific_eoi(static_cast<uint8_t>(irq - 8u)));`n            ++c.slave_eoi;")
        'slave-irq-no-master-eoi' = @("            ++c.slave_eoi;`n            io.out8(kMasterCommand, specific_eoi(kCascadeLine));`n", "            ++c.slave_eoi;`n")
        'slave-irq-wrong-master-level' = @("            ++c.slave_eoi;`n            io.out8(kMasterCommand, specific_eoi(kCascadeLine));", "            ++c.slave_eoi;`n            io.out8(kMasterCommand, specific_eoi(static_cast<uint8_t>(irq - 8u)));")
        'duplicate-master-eoi' = @("            io.out8(kMasterCommand, specific_eoi(static_cast<uint8_t>(irq)));`n", "            io.out8(kMasterCommand, specific_eoi(static_cast<uint8_t>(irq)));`n            io.out8(kMasterCommand, specific_eoi(static_cast<uint8_t>(irq)));`n")
        'duplicate-slave-eoi' = @("            io.out8(kSlaveCommand, specific_eoi(static_cast<uint8_t>(irq - 8u)));`n", "            io.out8(kSlaveCommand, specific_eoi(static_cast<uint8_t>(irq - 8u)));`n            io.out8(kSlaveCommand, specific_eoi(static_cast<uint8_t>(irq - 8u)));`n")
        'invalid-irq-eoi' = @("    case IrqClass::SpuriousMaster:`n    case IrqClass::Invalid:`n        break;", "    case IrqClass::Invalid:`n        io.out8(kMasterCommand, specific_eoi(0));`n        break;`n    case IrqClass::SpuriousMaster:`n        break;")
        'spurious-runs-handler' = @('case IrqClass::SpuriousMaster: ++c.spurious_master; break;', 'case IrqClass::SpuriousMaster: ++c.spurious_master; if (handlers[irq]) handlers[irq](); break;')
        'handler-before-classify' = @("    const IrqClass cls = classify(p, irq, c);`n", "    if (irq < kIrqCount && handlers[irq]) handlers[irq]();`n    const IrqClass cls = classify(p, irq, c);`n")
        'eoi-before-handler' = @("    const IrqClass cls = classify(p, irq, c);`n    switch (cls) {`n    case IrqClass::Genuine: {", "    const IrqClass cls = classify(p, irq, c);`n    acknowledge(p, irq, cls, c);`n    switch (cls) {`n    case IrqClass::Genuine: {")
        'eoi-after-release' = @("    acknowledge(p, irq, cls, c);`n    p.leave(irq, cls);", "    p.leave(irq, cls);`n    acknowledge(p, irq, cls, c);")
        'unhandled-irq-no-eoi' = @("        else ++c.unhandled;", "        else { ++c.unhandled; p.leave(irq, cls); return cls; }")
        'no-slave-eoi-count' = @("            ++c.slave_eoi;`n", '')
    }
    $mutationResults = @()
    foreach ($name in $mutations.Keys) {
        $find = $mutations[$name][0]; $replace = $mutations[$name][1]
        $count = ([regex]::Matches($original, [regex]::Escape($find))).Count
        if ($count -ne 1) { throw "Mutation $name anchor matched $count times" }
        $mutRoot = Join-Path $outputPath "mut-$name"
        $mutDir = Join-Path $mutRoot 'kernel\core\include\kernel'
        New-Item -ItemType Directory -Path $mutDir -Force | Out-Null
        [IO.File]::WriteAllText((Join-Path $mutDir 'pic8259.h'), $original.Replace($find, $replace))
        $m = Invoke-Harness $mutRoot "-$name"
        $failLines = @($m.Output | Where-Object { "$_" -match '^FAIL' }).Count
        $rejected = (-not $m.Compiled) -or ($m.Exit -ne 0)
        $how = if (-not $m.Compiled) { 'compile-error' } elseif ($failLines -gt 0) { "fail-lines=$failLines" } else { "exit=$($m.Exit)" }
        $mutationResults += [pscustomobject]@{ Mutation = $name; Rejected = $rejected; Detail = $how }
        Write-Output ("mutation {0,-30} rejected={1} {2}" -f $name, $rejected, $how)
    }
    $mutationResults | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'mutations.json') -Encoding ascii
    $survivors = @($mutationResults | Where-Object { -not $_.Rejected })
    if ($survivors.Count -gt 0) { throw "Surviving mutations: $($survivors.Mutation -join ', ')" }
    Write-Output "mutations: $($mutationResults.Count) rejected, 0 survived"
}

# 3. Source ownership scan.
$kernelRoot = Join-Path $repoRoot 'kernel'
$scanFiles = @(Get-ChildItem -LiteralPath (Join-Path $kernelRoot 'core') -Recurse -Include *.cpp, *.h) +
             @(Get-ChildItem -LiteralPath (Join-Path $kernelRoot 'arch\amd64') -Recurse -Include *.cpp, *.h, *.asm)
$eoiCalls = @($scanFiles | Select-String -Pattern 'interrupts::eoi\s*\(' )
$publicEoi = @(Select-String -LiteralPath (Join-Path $kernelRoot 'core\include\kernel\interrupts.h') -Pattern '\beoi\s*\(')
$pattern = 'outb\s*\(\s*(0x20|0xA0|0xa0|kPICMaster|kPICSlave|PIC1_CMD|PIC2_CMD)\s*,'
$directCommandWrites = @($scanFiles | Select-String -Pattern $pattern)
# kernel/arch/amd64/syscall.cpp keeps an unreferenced legacy PIC init/ack path
# (amd64::syscall::init is never called); it is reported, not allowed to grow.
$dormant = @($directCommandWrites | Where-Object { $_.Path -like '*\arch\amd64\syscall.cpp' })
$unexpected = @($directCommandWrites | Where-Object { $_.Path -notlike '*\arch\amd64\syscall.cpp' })
$ioOut = @(Select-String -LiteralPath $headerPath -Pattern 'io\.out8\((kMasterCommand|kSlaveCommand|command_port)')
Write-Output "ownership: interrupts::eoi calls=$($eoiCalls.Count) public-eoi=$($publicEoi.Count) direct-command-writes=$($unexpected.Count) dormant-syscall-cpp=$($dormant.Count) pic8259.h-command-writes=$($ioOut.Count)"
$eoiCalls + $publicEoi + $unexpected | ForEach-Object { Write-Output "  offending: $($_.Path):$($_.LineNumber): $($_.Line.Trim())" }
$dormant | ForEach-Object { Write-Output "  dormant: $($_.Path):$($_.LineNumber): $($_.Line.Trim())" }
if ($eoiCalls.Count -ne 0 -or $publicEoi.Count -ne 0 -or $unexpected.Count -ne 0) { throw 'PIC EOI ownership scan failed' }
if ($dormant.Count -ne 4) { throw "Dormant amd64 syscall.cpp PIC writes changed ($($dormant.Count)); re-audit" }

# 4. Emitted code (optional).
if ($KernelObjectDirectory) {
    $objdump = Get-Command objdump -ErrorAction Stop
    $obj = Get-ChildItem -LiteralPath $KernelObjectDirectory -Recurse -Filter interrupts.o | Select-Object -First 1
    if (-not $obj) { throw "interrupts.o not found under $KernelObjectDirectory" }
    $dump = & $objdump.Source -drC -M intel --no-show-raw-insn $obj.FullName
    $dump | Set-Content -LiteralPath (Join-Path $outputPath 'interrupts.disassembly.txt') -Encoding ascii
    $body = New-Object System.Collections.Generic.List[string]; $inside = $false
    foreach ($line in $dump) {
        if ($line -match '^[0-9a-f]+ <(.+)>:$') { $inside = ($Matches[1] -eq 'irq_dispatch'); continue }
        if ($inside -and $line.Trim()) { $body.Add($line) }
    }
    $body | Set-Content -LiteralPath (Join-Path $outputPath 'irq_dispatch.disassembly.txt') -Encoding ascii
    $outCalls = @($body | Where-Object { $_ -match 'outb' }).Count
    $inCalls = @($body | Where-Object { $_ -match 'inb' }).Count
    Write-Output "emitted irq_dispatch: lines=$($body.Count) outb-relocs=$outCalls inb-relocs=$inCalls"
    if ($body.Count -eq 0) { throw 'irq_dispatch not found in interrupts.o' }
}
Write-Output 'AMD64 PIC acknowledgment test: PASS'
