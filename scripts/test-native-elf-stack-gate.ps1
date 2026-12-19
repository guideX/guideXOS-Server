param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    # Optional: the exact public-preview PacMan build output. Its SHA-256 must
    # equal the kernel pin (native_elf_security_policy.h) and it must pass.
    [string]$PinnedPacManElf = '',
    [switch]$NoMutations
)

# CPU7D4: Native ELF stack-guard compatibility gate
# (scripts/native-elf-stack-gate.psm1 + native-elf-stack-inspector.cs).
#  1. assembled and compiled fixture ELFs with known verdicts (limits,
#     descents, touches, RSP writes, probes, calls, indirect branches, jump
#     tables, loader-rebase hazards, undecodable bytes, control flow);
#  2. stripped variants (no section headers) give the same verdicts;
#  3. malformed ELF variants fail closed;
#  4. tool failures fail closed (missing or non-GNU objdump, unreadable
#     policy headers), the policy follows the kernel headers, byte binding;
#  5. every committed Apps/*.elf and the pinned preview PacMan are gated
#     (DeveloperStudio is the one known failure, by frame size only);
#  6. wiring: build.ps1 and build-pacman-package.ps1 run the gate with no
#     skip path; the kernel has no unguarded Native ELF fallback;
#  7. known-bad copies of the inspector and module, each of which must change
#     at least one fixture verdict.

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null
$fixtureDir = Join-Path $outputPath 'fixtures'
New-Item -ItemType Directory -Path $fixtureDir -Force | Out-Null

$llvmBin = 'C:\Program Files\LLVM\bin'
$nasm = (Get-Command nasm -ErrorAction Stop).Source
$lld = Join-Path $llvmBin 'ld.lld.exe'
$clang = Join-Path $llvmBin 'clang.exe'
$objcopy = Join-Path $llvmBin 'llvm-objcopy.exe'
$llvmObjdump = Join-Path $llvmBin 'llvm-objdump.exe'
foreach ($t in @($lld, $clang, $objcopy, $llvmObjdump)) { if (!(Test-Path -LiteralPath $t)) { throw "required tool missing: $t" } }

$checks = 0
$failures = New-Object System.Collections.Generic.List[string]
function Check([bool]$ok, [string]$what) {
    $script:checks++
    if (!$ok) { $script:failures.Add($what); Write-Output "FAIL $what" }
}

# ---- 1. fixtures
$fixtures = New-Object System.Collections.Generic.List[object]
function Add-AsmFixture([string]$name, [string]$expect, [string]$body) {
    $asm = "[BITS 64]`ndefault rel`nsection .text`nglobal gx_main`ngx_main:`n$body`nsection .rodata`nalign 8`nro_word: dq 0`n"
    $src = Join-Path $fixtureDir "$name.asm"
    $obj = Join-Path $fixtureDir "$name.o"
    $elf = Join-Path $fixtureDir "$name.elf"
    [IO.File]::WriteAllText($src, $asm)
    & $nasm -f elf64 -o $obj $src 2>&1 | ForEach-Object { Write-Output "  nasm: $_" }
    if ($LASTEXITCODE -ne 0) { throw "nasm failed for fixture $name" }
    & $lld -m elf_x86_64 -static -e gx_main -o $elf $obj 2>&1 | ForEach-Object { Write-Output "  lld: $_" }
    if ($LASTEXITCODE -ne 0) { throw "ld.lld failed for fixture $name" }
    $script:fixtures.Add([pscustomobject]@{ Name = $name; Path = $elf; Expect = $expect })
}

Add-AsmFixture 'valid' 'PASS' "sub rsp, 4096`nmov qword [rsp], 0`nadd rsp, 4096`nxor eax, eax`nret"
Add-AsmFixture 'gap-below-limit' 'PASS' "sub rsp, 15352`nadd rsp, 15352`nret"
Add-AsmFixture 'gap-at-limit' 'stack-gap-limit' "sub rsp, 15360`nadd rsp, 15360`nret"
Add-AsmFixture 'gap-above-limit' 'stack-gap-limit' "sub rsp, 15368`nadd rsp, 15368`nret"
Add-AsmFixture 'consecutive-descents' 'stack-gap-limit' "sub rsp, 8000`nsub rsp, 8000`nadd rsp, 16000`nret"
Add-AsmFixture 'consecutive-touched' 'PASS' "sub rsp, 8000`nmov qword [rsp], 0`nsub rsp, 8000`nadd rsp, 16000`nret"
Add-AsmFixture 'touch-high' 'stack-gap-limit' "sub rsp, 12000`nmov [rsp+11000], rax`nsub rsp, 8000`nadd rsp, 20000`nret"
Add-AsmFixture 'touch-low' 'PASS' "sub rsp, 12000`nmov [rsp+8], rax`nsub rsp, 12000`nadd rsp, 24000`nret"
Add-AsmFixture 'lea-descent' 'stack-gap-limit' "lea rsp, [rsp-20000]`nlea rsp, [rsp+20000]`nret"
Add-AsmFixture 'lea-small' 'PASS' "lea rsp, [rsp-256]`nlea rsp, [rsp+256]`nret"
Add-AsmFixture 'add-negative' 'stack-gap-limit' "add rsp, -20000`nsub rsp, -20000`nret"
Add-AsmFixture 'dynamic-sub' 'rsp-write-dynamic' "sub rsp, rax`nadd rsp, rax`nret"
Add-AsmFixture 'alloca-style' 'rsp-write-dynamic' "lea rax, [rdi+15]`nand rax, -16`nsub rsp, rax`nmov qword [rsp], 0`nret"
Add-AsmFixture 'and-align' 'PASS' "and rsp, -64`nxor eax, eax`nret"
Add-AsmFixture 'and-large' 'stack-gap-limit' "and rsp, -65536`nret"
Add-AsmFixture 'and-odd' 'rsp-alignment-unsupported' "and rsp, -24`nret"
Add-AsmFixture 'leave' 'frame-pointer-rsp-restore' "push rbp`nmov rbp, rsp`nleave`nret"
Add-AsmFixture 'mov-rsp-rbp' 'frame-pointer-rsp-restore' "push rbp`nmov rbp, rsp`nmov rsp, rbp`npop rbp`nret"
Add-AsmFixture 'probe-loop' 'PASS' "mov ecx, 8`n.l:`nsub rsp, 4096`nmov qword [rsp], 0`ndec ecx`njnz .l`nadd rsp, 32768`nret"
Add-AsmFixture 'probe-loop-untouched' 'stack-gap-limit' "mov ecx, 8`n.l:`nsub rsp, 4096`ndec ecx`njnz .l`nadd rsp, 32768`nret"
Add-AsmFixture 'call-push-limit' 'stack-gap-limit' "sub rsp, 15352`ncall f`nadd rsp, 15352`nret`nf:`nret"
Add-AsmFixture 'call-push-ok' 'PASS' "sub rsp, 15344`ncall f`nadd rsp, 15344`nret`nf:`nret"
Add-AsmFixture 'push-touches' 'PASS' "sub rsp, 8000`npush rax`nsub rsp, 8000`nadd rsp, 8000`npop rax`nadd rsp, 8000`nret"
Add-AsmFixture 'push-limit' 'stack-gap-limit' "sub rsp, 15352`npush rax`npop rax`nadd rsp, 15352`nret"
# The return-address push touches the new RSP, so the callee starts at gap 0.
Add-AsmFixture 'callee-frame-after-call' 'PASS' "sub rsp, 8000`ncall f`nadd rsp, 8000`nret`nf:`nsub rsp, 8000`nadd rsp, 8000`nret"
Add-AsmFixture 'indirect-jump-unresolved' 'stack-gap-limit' "sub rsp, 8000`njmp rax`nother:`nsub rsp, 8000`nadd rsp, 16000`nret"
Add-AsmFixture 'indirect-jump-touched' 'PASS' "sub rsp, 8000`nmov qword [rsp], 0`njmp rax`nother:`nsub rsp, 8000`nadd rsp, 16000`nret"
Add-AsmFixture 'indirect-call' 'PASS' "sub rsp, 8000`nmov qword [rsp], 0`ncall rax`nadd rsp, 8000`nret"
Add-AsmFixture 'tail-call' 'PASS' "sub rsp, 8000`nadd rsp, 8000`njmp other`nother:`nsub rsp, 8000`nadd rsp, 8000`nret"
Add-AsmFixture 'tail-call-descended' 'stack-gap-limit' "sub rsp, 8000`njmp other`nother:`nsub rsp, 8000`nadd rsp, 16000`nret"
Add-AsmFixture 'undecodable' 'undecodable' "xor eax, eax`ndb 0x06`nret"
Add-AsmFixture 'mid-instruction-branch' 'branch-target-invalid' "jmp .x+1`n.x:`nmov eax, 1`nret"
Add-AsmFixture 'falls-off' 'falls-off-executable-segment' "xor eax, eax`nnop"
Add-AsmFixture 'access-below-rsp' 'access-below-rsp' "mov [rsp-8], rax`nret"
Add-AsmFixture 'pointer-below-rsp' 'pointer-below-rsp' "lea rax, [rsp-8]`nret"
Add-AsmFixture 'xchg-rsp' 'rsp-write-dynamic' "xchg rsp, rax`nret"
Add-AsmFixture 'partial-rsp' 'rsp-partial-write' "mov esp, eax`nret"
Add-AsmFixture 'pop-rsp' 'rsp-write-dynamic' "pop rsp`nret"
Add-AsmFixture 'push-16bit' 'stack-operation-width' "push ax`npop ax`nret"
# Loader rebase hazards: a movabs pattern (48 B8) at the end of a mov eax
# immediate whose following 8 bytes (other instructions) read as an in-range
# address, and an absolute disp32 inside an instruction that reads RSP.
Add-AsmFixture 'rebase-spans-instructions' 'loader-rebase-spans-instructions' "mov eax, 0xB8480000`ndb 0x00, 0x10, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00`nret"
Add-AsmFixture 'rebase-in-stack-instruction' 'loader-rebase-in-stack-instruction' "cmp qword [rax*4+0x201000], rsp`nret"
Add-AsmFixture 'rebase-ordinary' 'PASS' "mov rax, qword 0x201000`nmov eax, [rcx*4+0x201000]`nret"

# clang -O0 switch (the PacMan toolchain and flags): the jump table must be
# resolved, or its 8000-byte gap at the indirect jump would seed deep().
$cSrc = Join-Path $fixtureDir 'jump-table.c'
[IO.File]::WriteAllText($cSrc, @'
static int pick(int k) {
    volatile char big[8000];
    big[0] = (char)k;
    switch (k) {
    case 0: return 3; case 1: return 7; case 2: return 11; case 3: return 13;
    case 4: return 17; case 5: return 19; case 6: return 23; default: return big[0];
    }
}
static int deep(int k) {
    volatile char big[8000];
    big[7999] = (char)k;
    return big[7999] + pick(k);
}
int gx_main(void* context) { return deep((int)(unsigned long long)context); }
'@)
$cObj = Join-Path $fixtureDir 'jump-table.o'
$cElf = Join-Path $fixtureDir 'jump-table.elf'
& $clang --target=x86_64-unknown-elf -std=c11 -ffreestanding -fno-stack-protector -mno-red-zone -c $cSrc -o $cObj
if ($LASTEXITCODE -ne 0) { throw 'clang failed for the jump-table fixture' }
& $lld -m elf_x86_64 -static -e gx_main -o $cElf $cObj
if ($LASTEXITCODE -ne 0) { throw 'ld.lld failed for the jump-table fixture' }
$fixtures.Add([pscustomobject]@{ Name = 'jump-table-c-O0'; Path = $cElf; Expect = 'PASS' })

# ---- 2. stripped variants
foreach ($base in @('valid', 'consecutive-descents', 'jump-table-c-O0')) {
    $src = ($fixtures | Where-Object Name -eq $base).Path
    $expect = ($fixtures | Where-Object Name -eq $base).Expect
    foreach ($mode in @('strip-all', 'strip-sections')) {
        $dst = Join-Path $fixtureDir "$base.$mode.elf"
        & $objcopy "--$mode" $src $dst
        if ($LASTEXITCODE -ne 0) { throw "llvm-objcopy --$mode failed for $base" }
        $fixtures.Add([pscustomobject]@{ Name = "$base.$mode"; Path = $dst; Expect = $expect })
    }
}

# ---- 3. malformed ELF variants of the valid fixture
$validBytes = [IO.File]::ReadAllBytes(($fixtures | Where-Object Name -eq 'valid').Path)
$phoff = [BitConverter]::ToUInt64($validBytes, 32)
$phnum = [BitConverter]::ToUInt16($validBytes, 56)
$loads = @()
$otherHeader = -1
for ($i = 0; $i -lt $phnum; ++$i) {
    $p = [int]($phoff + 56 * $i)
    $type = [BitConverter]::ToUInt32($validBytes, $p)
    if ($type -eq 1) { $loads += [pscustomobject]@{ At = $p; Flags = [BitConverter]::ToUInt32($validBytes, $p + 4) } }
    elseif ($type -eq 0x6474e551) { $otherHeader = $p }
}
$xLoad = @($loads | Where-Object { ($_.Flags -band 1) -ne 0 })[0]
$roLoad = @($loads | Where-Object { ($_.Flags -band 3) -eq 0 })[0]
if (!$xLoad -or !$roLoad -or $otherHeader -lt 0) { throw 'valid fixture lacks the expected R, RX and GNU_STACK program headers' }
function Add-Malformed([string]$name, [string]$expect, [scriptblock]$patch) {
    $b = [byte[]]$validBytes.Clone()
    $b = & $patch $b
    $path = Join-Path $fixtureDir "malformed-$name.elf"
    [IO.File]::WriteAllBytes($path, $b)
    $script:fixtures.Add([pscustomobject]@{ Name = "malformed-$name"; Path = $path; Expect = $expect })
}
function Set-U16([byte[]]$b, [int]$at, [uint16]$v) { [BitConverter]::GetBytes($v).CopyTo($b, $at); return , $b }
function Set-U32([byte[]]$b, [int]$at, [uint32]$v) { [BitConverter]::GetBytes($v).CopyTo($b, $at); return , $b }
function Set-U64([byte[]]$b, [int]$at, [uint64]$v) { [BitConverter]::GetBytes($v).CopyTo($b, $at); return , $b }
Add-Malformed 'magic' 'elf-magic' { param($b) $b[0] = 0; , $b }
Add-Malformed 'class32' 'elf-class' { param($b) $b[4] = 1; , $b }
Add-Malformed 'big-endian' 'elf-data' { param($b) $b[5] = 2; , $b }
Add-Malformed 'version' 'elf-version' { param($b) $b[6] = 0; , $b }
Add-Malformed 'type-dyn' 'elf-type' { param($b) Set-U16 $b 16 3 }
Add-Malformed 'machine' 'elf-machine' { param($b) Set-U16 $b 18 3 }
Add-Malformed 'ehsize' 'elf-header-size' { param($b) Set-U16 $b 52 0 }
Add-Malformed 'phentsize' 'elf-phentsize' { param($b) Set-U16 $b 54 32 }
Add-Malformed 'phnum-zero' 'elf-phnum' { param($b) Set-U16 $b 56 0 }
Add-Malformed 'entry-zero' 'elf-entry' { param($b) Set-U64 $b 24 0 }
Add-Malformed 'phoff-past-end' 'elf-program-table-bounds' { param($b) Set-U64 $b 32 ([uint64]$b.Length) }
Add-Malformed 'truncated' 'elf-truncated' { param($b) , ([byte[]]$b[0..39]) }
Add-Malformed 'filesz-past-end' 'elf-segment-bounds' { param($b) Set-U64 $b ($xLoad.At + 32) 0x10000000 }
Add-Malformed 'writable-executable' 'elf-segment-wx' { param($b) Set-U32 $b ($xLoad.At + 4) 7 }
Add-Malformed 'dynamic-header' 'elf-program-header-unsupported' { param($b) Set-U32 $b $otherHeader 2 }
Add-Malformed 'entry-outside-code' 'elf-entry' { param($b) Set-U64 $b 24 ([BitConverter]::ToUInt64($b, $roLoad.At + 16)) }
Add-Malformed 'overlapping-loads' 'elf-segment-overlap' { param($b) Set-U64 $b ($xLoad.At + 16) ([BitConverter]::ToUInt64($b, $roLoad.At + 16)) }

# Tool and policy fixtures: the valid ELF through llvm-objdump, and under kernel
# headers whose guard slack (128) cannot hold the 192-byte exception frame.
$validPathForTools = ($fixtures | Where-Object Name -eq 'valid').Path
$fixtures.Add([pscustomobject]@{ Name = 'tool-llvm-objdump'; Path = $validPathForTools; Expect = 'disassembler-unavailable'; Objdump = $llvmObjdump })
$slackRoot = Join-Path $outputPath 'policy-slack-root'
$slackDir = Join-Path $slackRoot 'kernel\core\include\kernel'
New-Item -ItemType Directory -Force $slackDir | Out-Null
Copy-Item (Join-Path $repoRoot 'kernel\core\include\kernel\amd64_native_elf_stack.h') $slackDir -Force
$slackText = [IO.File]::ReadAllText((Join-Path $repoRoot 'kernel\core\include\kernel\amd64_kernel_guard_pages.h'))
if (([regex]::Matches($slackText, 'kMaxStackStepBytes = kGuardBytes - 1024u;')).Count -ne 1) { throw 'guard slack anchor not found' }
[IO.File]::WriteAllText((Join-Path $slackDir 'amd64_kernel_guard_pages.h'), $slackText.Replace('kMaxStackStepBytes = kGuardBytes - 1024u;', 'kMaxStackStepBytes = kGuardBytes - 128u;'))
$fixtures.Add([pscustomobject]@{ Name = 'policy-slack-below-frame'; Path = $validPathForTools; Expect = 'policy-invalid'; Root = $slackRoot })

$fixtures | ConvertTo-Json | Set-Content (Join-Path $outputPath 'fixtures.json')

# Evaluates every fixture in a fresh process (Add-Type types are per process)
# with the module and inspector found in $moduleDir.
$evaluator = Join-Path $outputPath 'evaluate-fixtures.ps1'
[IO.File]::WriteAllText($evaluator, @'
param([string]$ModuleDir, [string]$FixtureJson, [string]$RepositoryRoot, [string]$ReportDir, [string]$OutJson)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $ModuleDir 'native-elf-stack-gate.psm1') -Force
$fixtures = Get-Content -LiteralPath $FixtureJson -Raw | ConvertFrom-Json
$results = foreach ($f in $fixtures) {
    try {
        $root = if ($f.PSObject.Properties['Root'] -and $f.Root) { $f.Root } else { $RepositoryRoot }
        $tool = if ($f.PSObject.Properties['Objdump'] -and $f.Objdump) { $f.Objdump } else { '' }
        $r = Test-NativeElfStackCompatibility -ElfPath $f.Path -ReportDirectory $ReportDir -RepositoryRoot $root -Label $f.Name -Objdump $tool
        [pscustomobject]@{ Name = $f.Name; Passed = [bool]$r.Passed; Rules = @($r.Findings | ForEach-Object Rule | Sort-Object -Unique); Error = '' }
    } catch {
        [pscustomobject]@{ Name = $f.Name; Passed = $false; Rules = @('exception'); Error = $_.Exception.Message }
    }
}
$results | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $OutJson
'@)
function Invoke-Fixtures([string]$moduleDir, [string]$tag) {
    $out = Join-Path $outputPath "verdicts-$tag.json"
    $reports = Join-Path $outputPath "reports-$tag"
    & pwsh -NoProfile -File $evaluator -ModuleDir $moduleDir -FixtureJson (Join-Path $outputPath 'fixtures.json') `
        -RepositoryRoot $repoRoot -ReportDir $reports -OutJson $out | Out-Null
    if (!(Test-Path -LiteralPath $out)) { return $null }
    return @(Get-Content -LiteralPath $out -Raw | ConvertFrom-Json)
}
function Test-Verdict($fixture, $verdict) {
    if (!$verdict) { return $false }
    if ($fixture.Expect -eq 'PASS') { return $verdict.Passed -and $verdict.Rules.Count -eq 0 }
    return (-not $verdict.Passed) -and (@($verdict.Rules) -contains $fixture.Expect)
}

# A mutant that cannot be evaluated (compile error, module load failure) is
# not a rejection: every fixture would then report 'exception'.
function Test-EvaluationFailed($verdicts) {
    if ($null -eq $verdicts) { return $true }
    return @($verdicts | Where-Object { @($_.Rules) -contains 'exception' }).Count -eq @($verdicts).Count
}
$production = Invoke-Fixtures $PSScriptRoot 'production'
if (Test-EvaluationFailed $production) { throw 'fixture evaluation failed to run' }
Check (@($production | Where-Object { @($_.Rules) -contains 'exception' }).Count -eq 0) 'no fixture evaluation threw'
foreach ($f in $fixtures) {
    $v = $production | Where-Object Name -eq $f.Name
    $ok = Test-Verdict $f $v
    $got = if ($v) { if ($v.Passed) { 'PASS' } else { "FAIL[$(@($v.Rules) -join ',')]$($v.Error)" } } else { 'missing' }
    Write-Output ("fixture {0,-40} expect={1,-36} got={2}" -f $f.Name, $f.Expect, $got)
    Check $ok "fixture $($f.Name): expected $($f.Expect), got $got"
}

# ---- 4. tools, policy and byte binding
Import-Module (Join-Path $PSScriptRoot 'native-elf-stack-gate.psm1') -Force
$validPath = ($fixtures | Where-Object Name -eq 'valid').Path
$threw = $false
try { [void](Test-NativeElfStackCompatibility -ElfPath $validPath -ReportDirectory (Join-Path $outputPath 'tool') -Objdump 'C:\nonexistent\objdump.exe') } catch { $threw = $true }
Check $threw 'missing objdump fails the gate'
$nonGnu = Test-NativeElfStackCompatibility -ElfPath $validPath -ReportDirectory (Join-Path $outputPath 'tool') -Objdump $llvmObjdump
Check ((-not $nonGnu.Passed) -and (@($nonGnu.Findings | ForEach-Object Rule) -contains 'disassembler-unavailable')) 'non-GNU objdump fails the gate'
$prodPolicy = Get-NativeElfStackPolicy -RepositoryRoot $repoRoot
Check ($prodPolicy.GuardBytes -eq 16384 -and $prodPolicy.MaxGapBytes -eq 15360 -and $prodPolicy.InterruptFrameBytes -eq 192) 'policy read from the kernel headers is 16384/15360/192'

$policyRoot = Join-Path $outputPath 'policy-root'
$policyDir = Join-Path $policyRoot 'kernel\core\include\kernel'
New-Item -ItemType Directory -Force $policyDir | Out-Null
$guardText = [IO.File]::ReadAllText((Join-Path $repoRoot 'kernel\core\include\kernel\amd64_kernel_guard_pages.h'))
Copy-Item (Join-Path $repoRoot 'kernel\core\include\kernel\amd64_native_elf_stack.h') $policyDir -Force
$pagesAnchor = [regex]::Match($guardText, 'constexpr uint64_t kGuardPages = \d+;').Value
[IO.File]::WriteAllText((Join-Path $policyDir 'amd64_kernel_guard_pages.h'), $guardText.Replace($pagesAnchor, 'constexpr uint64_t kGuardPages = 2;'))
$small = Test-NativeElfStackCompatibility -ElfPath ($fixtures | Where-Object Name -eq 'consecutive-touched').Path -ReportDirectory (Join-Path $outputPath 'tool') -RepositoryRoot $policyRoot
Check ((-not $small.Passed) -and $small.GuardBytes -eq 8192 -and $small.MaxGapBytes -eq 7168) 'a smaller kernel guard tightens the gate'
[IO.File]::WriteAllText((Join-Path $policyDir 'amd64_kernel_guard_pages.h'), $guardText.Replace($pagesAnchor, '// kGuardPages removed'))
$threw = $false
try { [void](Get-NativeElfStackPolicy -RepositoryRoot $policyRoot) } catch { $threw = $true }
Check $threw 'unreadable kernel policy fails the gate'

$bound = Join-Path $outputPath 'bound.elf'
Copy-Item $validPath $bound -Force
$gate = Assert-NativeElfStackCompatibility -ElfPath $bound -ReportDirectory (Join-Path $outputPath 'tool')
Check ($gate.Sha256 -eq (Get-FileHash -LiteralPath $bound -Algorithm SHA256).Hash) 'gate records the full SHA-256 of the inspected bytes'
$threw = $false
try { Assert-NativeElfInspectedBytes -Path $bound -Sha256 $gate.Sha256 } catch { $threw = $true }
Check (-not $threw) 'unchanged bytes are accepted'
$b = [IO.File]::ReadAllBytes($bound); $b[$b.Length - 1] = $b[$b.Length - 1] -bxor 1; [IO.File]::WriteAllBytes($bound, $b)
$threw = $false
try { Assert-NativeElfInspectedBytes -Path $bound -Sha256 $gate.Sha256 } catch { $threw = $true }
Check $threw 'bytes changed after inspection are refused'
$threw = $false
try { [void](Assert-NativeElfStackCompatibility -ElfPath ($fixtures | Where-Object Name -eq 'gap-at-limit').Path -ReportDirectory (Join-Path $outputPath 'tool')) } catch { $threw = $true }
Check $threw 'Assert-NativeElfStackCompatibility throws on a failing ELF'
$cli = Join-Path $PSScriptRoot 'check-native-elf-stack.ps1'
& pwsh -NoProfile -File $cli -ElfPath $validPath -ReportDirectory (Join-Path $outputPath 'cli') | Out-Null
Check ($LASTEXITCODE -eq 0) 'CLI exits 0 on a passing ELF'
& pwsh -NoProfile -File $cli -ElfPath "$validPath,$(($fixtures | Where-Object Name -eq 'leave').Path)" -ReportDirectory (Join-Path $outputPath 'cli') | Out-Null
Check ($LASTEXITCODE -eq 1) 'CLI exits 1 when any ELF fails'

# ---- 5. committed and pinned packages
Push-Location $repoRoot
try { $committed = @(git ls-files 'Apps/*.elf') } finally { Pop-Location }
$packageLines = @()
foreach ($rel in $committed) {
    $r = Test-NativeElfStackCompatibility -ElfPath (Join-Path $repoRoot $rel) -ReportDirectory (Join-Path $outputPath 'packages') -RepositoryRoot $repoRoot
    $rules = @($r.Findings | ForEach-Object Rule | Sort-Object -Unique)
    $line = "package {0} sha256={1} verdict={2} max-gap={3} rules={4}" -f $rel, $r.Sha256, $(if ($r.Passed) { 'PASS' } else { 'FAIL' }), $r.MaxGapObserved, ($rules -join ',')
    Write-Output $line
    $packageLines += $line
    if ($rel -like 'Apps/DeveloperStudio/*') {
        Check ((-not $r.Passed) -and $rules.Count -eq 1 -and $rules[0] -eq 'stack-gap-limit') 'DeveloperStudio fails by frame size only (known, Development profile)'
    } else {
        Check $r.Passed "committed package $rel passes"
    }
}
$policyHeader = [IO.File]::ReadAllText((Join-Path $repoRoot 'kernel\core\include\kernel\native_elf_security_policy.h'))
$pinMatch = [regex]::Match($policyHeader, 'kPacManExecutableSha256\[32\] = \{([^}]*)\}')
$pin = (([regex]::Matches($pinMatch.Groups[1].Value, '0x([0-9a-fA-F]{2})') | ForEach-Object { $_.Groups[1].Value }) -join '').ToUpperInvariant()
Check ($pin.Length -eq 64) 'preview PacMan pin parsed from native_elf_security_policy.h'
$packageLines += "preview-pin sha256=$pin"
if ($PinnedPacManElf) {
    $r = Test-NativeElfStackCompatibility -ElfPath $PinnedPacManElf -ReportDirectory (Join-Path $outputPath 'packages') -RepositoryRoot $repoRoot -Label 'pinned-pacman'
    $line = "pinned-pacman {0} sha256={1} verdict={2} max-gap={3}" -f $PinnedPacManElf, $r.Sha256, $(if ($r.Passed) { 'PASS' } else { 'FAIL' }), $r.MaxGapObserved
    Write-Output $line
    $packageLines += $line
    Check ($r.Sha256 -eq $pin) 'pinned PacMan is the ELF the preview profile admits'
    Check $r.Passed 'pinned preview PacMan passes the gate'
} else {
    Write-Output 'pinned-pacman not supplied (-PinnedPacManElf): pin-to-gate binding not checked in this run'
}
$packageLines | Set-Content (Join-Path $outputPath 'packages.txt')

# ---- 6. wiring
$buildText = [IO.File]::ReadAllText((Join-Path $repoRoot 'build.ps1'))
$stage = $buildText.Substring($buildText.IndexOf('function Stage-AppModelPackages {'))
$stage = $stage.Substring(0, $stage.IndexOf("`nStage-AppModelPackages"))
$gateAt = $stage.IndexOf('Test-NativeElfStackCompatibility -ElfPath $elfPath')
$copyAt = $stage.IndexOf('Copy-Item -LiteralPath $sourceFile.FullName')
$bindAt = $stage.IndexOf('Assert-NativeElfInspectedBytes -Path $stagedElf -Sha256 $stackGate.Sha256')
Check ($gateAt -gt 0 -and $copyAt -gt $gateAt -and $bindAt -gt $copyAt) 'build.ps1 gates every staged ELF before the copy and binds the staged bytes after it'
Check ($buildText.Contains("Import-Module -Name (Join-Path `$RootDir 'scripts\native-elf-stack-gate.psm1') -Force")) 'build.ps1 imports the gate module unconditionally'
Check (([regex]::Matches($stage, "development-known-incompatible")).Count -eq 1 -and
       $stage.Contains("`$ReleaseProfile -eq 'Development' -and `$spec.Name -eq 'DeveloperStudio' -and") -and
       $stage.Contains("`$sourceElfHash -eq `$spec.ExpectedElfHash -and `$onlyFrameFindings")) 'the only accepted failure is the pinned DeveloperStudio in the Development profile'
$pkgText = [IO.File]::ReadAllText((Join-Path $repoRoot 'scripts\build-pacman-package.ps1'))
$pGate = $pkgText.IndexOf('Assert-NativeElfStackCompatibility -ElfPath $builtElf')
$pCopy = $pkgText.IndexOf('Copy-Item -LiteralPath $builtElf -Destination $outputElf')
$pBind = $pkgText.IndexOf('Assert-NativeElfInspectedBytes -Path $outputElf')
Check ($pGate -gt 0 -and $pCopy -gt $pGate -and $pBind -gt $pCopy) 'PacMan package build gates the linked ELF before packaging it'
$moduleText = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'native-elf-stack-gate.psm1'))
Check (-not ($moduleText -match '(?i)\[switch\]|\$env:GUIDEXOS_SKIP|SkipStack|-Skip')) 'gate module has no skip switch'
$guardPagesText = [IO.File]::ReadAllText((Join-Path $repoRoot 'kernel\core\amd64_kernel_guard_pages.cpp')) + [IO.File]::ReadAllText((Join-Path $repoRoot 'kernel\core\include\kernel\amd64_guard_pages.h'))
Check (-not $guardPagesText.Contains('RuntimeStackMode::Unguarded') -and -not $guardPagesText.Contains('Unguarded,')) 'kernel has no unguarded runtime-stack mode'
$elfText = [IO.File]::ReadAllText((Join-Path $repoRoot 'kernel\core\native_elf_baremetal.cpp'))
Check ($elfText.Contains('if (mode != RuntimeStackMode::Guarded) return false;')) 'launch accepts only a guarded runtime stack'

# ---- 7. mutations of the inspector and module
if (-not $NoMutations) {
    $csText = ([IO.File]::ReadAllText((Join-Path $PSScriptRoot 'native-elf-stack-inspector.cs'))) -replace "`r`n", "`n"
    $psmText = ([IO.File]::ReadAllText((Join-Path $PSScriptRoot 'native-elf-stack-gate.psm1'))) -replace "`r`n", "`n"
    $mutations = [ordered]@{
        'gap-limit-inclusive' = @('cs', 'if (gap >= limit)', 'if (gap > limit)')
        'push-not-counted' = @('cs', "case InsnKind.Push:`n                    u += 8;", "case InsnKind.Push:`n")
        'call-push-not-counted' = @('cs', 'long pushed = u + 8;', 'long pushed = u;')
        'touch-ignored' = @('cs', "            if (ins.HasTouch) u = Math.Min(u, ins.TouchDisp);`n            switch (ins.Kind)", "            switch (ins.Kind)")
        'push-not-touch' = @('cs', "                    if (check != null) check(u, `"push`");`n                    u = Math.Min(u, 0);", "                    if (check != null) check(u, `"push`");")
        'align-slack-ignored' = @('cs', 'u += ins.AlignSlack;', '')
        'indirect-seed-ignored' = @('cs', 'if (j <= seed) break;', 'if (j <= seed || j > 0) break;')
        'tables-never-resolved' = @('cs', 'if (targets != null) { insns[i].TableTargets = targets; ++r.ResolvedJumpTables; }', 'if (targets != null && targets.Count < 0) { insns[i].TableTargets = targets; ++r.ResolvedJumpTables; }')
        'leave-accepted' = @('cs', "            if (m == `"leave`")`n            {`n                Unsupported(ins, `"frame-pointer-rsp-restore`", `"RSP restored from RBP is outside the supported profile`");", "            if (m == `"leave`")`n            {`n                ins.Kind = InsnKind.Normal;")
        'dynamic-rsp-accepted' = @('cs', 'Unsupported(ins, "rsp-write-dynamic", m + " writes RSP with a value the gate cannot bound (dynamic allocation, alloca or stack switch)");', 'ins.Kind = InsnKind.Normal;')
        'red-zone-accepted' = @('cs', "                    Unsupported(ins, `"access-below-rsp`", `"accesses the stack below RSP (red zone)`");`n                    return;", '                    continue;')
        'undecodable-accepted' = @('cs', 'Unsupported(ins, "undecodable", "the disassembler cannot decode these bytes");', 'ins.Kind = InsnKind.Normal;')
        'wx-accepted' = @('cs', 'if (s.Writable) { Add(r, "elf-segment-wx"', 'if (s.Writable && s.FileSize == ulong.MaxValue) { Add(r, "elf-segment-wx"')
        'branch-target-unchecked' = @('cs', "if (!at.ContainsKey(ins.Target))`n                        Add(r, `"branch-target-invalid`"", "if (!at.ContainsKey(ins.Target) && ins.Length < 0)`n                        Add(r, `"branch-target-invalid`"")
        'falls-off-unchecked' = @('cs', "if (!at.ContainsKey(ins.Address + (ulong)ins.Length))`n                    Add(r, `"falls-off-executable-segment`"", "if (!at.ContainsKey(ins.Address + (ulong)ins.Length) && ins.Length < 0)`n                    Add(r, `"falls-off-executable-segment`"")
        'rebase-windows-ignored' = @('cs', 'CheckWindows(insns, at, codeWindows, xsegs, segBytes, objdump, work, r, fileOffset);', '')
        'objdump-not-gnu-checked' = @('cs', 'StartsWith("GNU objdump"', 'StartsWith(""')
        'policy-slack-dropped' = @('psm', '$policy.MaxGapBytes = $policy.GuardBytes - [int64]$slack.Groups[1].Value', '$policy.MaxGapBytes = $policy.GuardBytes - 1')
        'policy-frame-ignored' = @('psm', '$policy.InterruptFrameBytes = 192', '$policy.InterruptFrameBytes = 1')
    }
    $mutationResults = @()
    foreach ($name in $mutations.Keys) {
        $kind = $mutations[$name][0]; $find = $mutations[$name][1]; $replace = $mutations[$name][2]
        $text = if ($kind -eq 'cs') { $csText } else { $psmText }
        $count = ([regex]::Matches($text, [regex]::Escape($find))).Count
        if ($count -ne 1) { throw "Mutation $name anchor matched $count times" }
        $mutDir = Join-Path $outputPath "mut-$name"
        New-Item -ItemType Directory -Force $mutDir | Out-Null
        [IO.File]::WriteAllText((Join-Path $mutDir 'native-elf-stack-inspector.cs'), $(if ($kind -eq 'cs') { $text.Replace($find, $replace) } else { $csText }))
        [IO.File]::WriteAllText((Join-Path $mutDir 'native-elf-stack-gate.psm1'), $(if ($kind -eq 'psm') { $text.Replace($find, $replace) } else { $psmText }))
        $verdicts = Invoke-Fixtures $mutDir $name
        $changed = @()
        $evaluationFailed = Test-EvaluationFailed $verdicts
        if ($evaluationFailed) { $changed = @('evaluation-failed') }
        else {
            foreach ($f in $fixtures) {
                if (-not (Test-Verdict $f ($verdicts | Where-Object Name -eq $f.Name))) { $changed += $f.Name }
            }
        }
        $rejected = $changed.Count -gt 0 -and -not $evaluationFailed
        $mutationResults += [pscustomobject]@{ Mutation = $name; Rejected = $rejected; EvaluationFailed = $evaluationFailed; Fixtures = ($changed | Select-Object -First 4) -join ',' }
        Write-Output ("mutation {0,-26} rejected={1} by={2}" -f $name, $rejected, (($changed | Select-Object -First 4) -join ','))
    }
    $survivors = @($mutationResults | Where-Object { -not $_.Rejected })
    Write-Output "mutations: $($mutationResults.Count - $survivors.Count)/$($mutationResults.Count) rejected"
    $mutationResults | ConvertTo-Json | Set-Content (Join-Path $outputPath 'mutations.json')
    Check ($survivors.Count -eq 0) "no surviving mutations ($(($survivors | ForEach-Object Mutation) -join ', '))"
}

Write-Output "native-elf-stack-gate checks=$checks failures=$($failures.Count)"
if ($failures.Count -ne 0) { throw "Native ELF stack gate tests failed: $($failures -join '; ')" }
Write-Output 'native-elf-stack-gate: PASS'
