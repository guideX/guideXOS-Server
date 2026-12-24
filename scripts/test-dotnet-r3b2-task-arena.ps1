#Requires -Version 7.0
# RECOVERY3-R3B2 hosted qualification of the task-owned NativeAOT arena.
#
#  1. Native arena contract regression on the production adapter sources.
#  2. The real fixture ELF (startup wrapper, runtime pack, compiled C#) run in
#     a Windows harness on an arena owned by the production adapter.
#  3. The built images: binding present in the fixture, absent from the default
#     profile; default profile code and data equal to the accepted R3A5 image.
#  4. The built kernels: production byte-identical and free of R3B2; port
#     kernel carries the hook.
#  5. Offline evaluator rehearsal, including rejection of real R3B1 evidence.
#  6. Mutants of the adapter and contract, each of which must fail 1.
# The R3B1 suite (test-dotnet-task-memory.ps1) is separate and unmodified.
# Hosted execution is neither guest evidence nor hardware isolation.
param(
    [Parameter(Mandatory = $true)][string]$OutputDirectory,
    [Parameter(Mandatory = $true)][string]$FixtureRoot,
    [Parameter(Mandatory = $true)][string]$DefaultNativeAotRoot,
    [Parameter(Mandatory = $true)][string]$ProductionKernel,
    [Parameter(Mandatory = $true)][string]$FixtureKernel,
    [string]$AcceptedNativeAotRoot = '',
    [string]$R3B1Run = ''
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$phase = Join-Path $repo 'out\dotnet\c188-external-app-identity'
if (-not $AcceptedNativeAotRoot) { $AcceptedNativeAotRoot = Join-Path $phase 'recovery3-r3a5-nativeaot-20261219T055838Z' }
if (-not $R3B1Run) { $R3B1Run = Join-Path $phase 'recovery3-r3b1-guest-port-20261224T033000Z' }
$out = [IO.Path]::GetFullPath($OutputDirectory)
$null = New-Item -ItemType Directory -Path $out -Force
$script:checks = 0
$script:failures = [Collections.Generic.List[string]]::new()
function Check([bool]$condition, [string]$name) {
    $script:checks++
    if (-not $condition) { $script:failures.Add($name); Write-Output "FAIL: $name" }
}
function Sha([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash }

$gxx = (Get-Command g++ -ErrorAction Stop).Source
$python = (Get-Command python -ErrorAction Stop).Source
$link = '-Wl,--disable-dynamicbase,--image-base,0x140000000'
$flags = @('-std=c++14', '-O2', '-Wall', '-Wextra', '-Werror', '-DGXOS_DOTNET_TASK_MEMORY_HOSTED_TEST')
$adapter = @('kernel\core\dotnet_task_memory.cpp', 'kernel\core\physical_frame_owner.cpp', 'kernel\core\task_address_space.cpp')
$sources = @($adapter | ForEach-Object { Join-Path $repo $_ })

# 1
$arenaExe = Join-Path $out 'arena.exe'
& $gxx @flags -fno-exceptions -fno-rtti (Join-Path $repo 'tests\dotnet_task_managed_arena_test.cpp') @sources $link -o $arenaExe
Check ($LASTEXITCODE -eq 0) 'arena regression compiles without warnings'
$text = (& $arenaExe | Out-String); $exit = $LASTEXITCODE
Write-Output ($text -split "`n" | Select-String 'checks=|fault points')
Check ($exit -eq 0 -and $text -match 'DOTNET_TASK_MANAGED_ARENA checks=249 failures=0') 'arena regression 249/249'
Check ($text -match 'fault points=181 leaks=0') 'every arena construction fault point is leak-free'

# 2
$elf = Join-Path $FixtureRoot 'nativeaot\artifacts\HostLogProof.elf'
$imageExe = Join-Path $out 'image.exe'
& $gxx @flags (Join-Path $repo 'tests\dotnet_task_arena_image_test.cpp') @sources $link -o $imageExe
Check ($LASTEXITCODE -eq 0) 'image harness compiles without warnings'
$modes = [ordered]@{ run = 14; exhaust = 7; header = 5; identity = 5; range = 5; image = 5; dirty = 5; unbound = 5; nomagic = 4 }
foreach ($mode in $modes.Keys) {
    $text = (& $imageExe $elf $mode | Out-String); $exit = $LASTEXITCODE
    Set-Content -LiteralPath (Join-Path $out "image-$mode.txt") -Value $text
    Write-Output ($text -split "`n" | Select-String '^DOTNET_TASK_ARENA_IMAGE|^session=|^references')
    Check ($exit -eq 0 -and $text -match "mode=$mode checks=$($modes[$mode]) failures=0") "real image: $mode"
}

# 3
$fixtureMap = [IO.File]::ReadAllText((Join-Path $FixtureRoot 'nativeaot\artifacts\HostLogProof.map'))
$defaultMap = [IO.File]::ReadAllText((Join-Path $DefaultNativeAotRoot 'nativeaot\artifacts\HostLogProof.map'))
Check ($fixtureMap.Contains('guidexos_nativeaot_bind_task_arena')) 'fixture image has the binding entry'
Check (-not $defaultMap.Contains('guidexos_nativeaot_bind_task_arena')) 'default image has no binding entry'
$heapSymbol = '\?g_guideXosManagedHeap@\?A0x[0-9a-f]+@@3'
Check ($fixtureMap -match ($heapSymbol + 'PEAEEA')) 'fixture arena symbol is a pointer'
Check ($defaultMap -match ($heapSymbol + 'PAEA')) 'default arena symbol is still the image array'
$fixtureManifest = Get-Content -LiteralPath (Join-Path $FixtureRoot 'r3b2-fixture.json') -Raw | ConvertFrom-Json
Check ($fixtureManifest.msvcToolset -eq '14.51.36231') 'fixture built with pinned MSVC 14.51.36231'
Check ($fixtureManifest.elfSha256 -eq (Sha $elf)) 'fixture manifest matches the ELF'
$accepted = Join-Path $AcceptedNativeAotRoot 'nativeaot\artifacts\HostLogProof.elf'
Check ((Sha $accepted) -eq 'B75EBD4BB540EDA02F0219B9B358DD505522DB82276916573C3093F7B5CD6B9D') 'accepted R3A5 image unchanged'
$compare = @'
import sys
a, b = (open(p, "rb").read() for p in sys.argv[1:3])
assert len(a) == len(b), "size"
diff = [i for i in range(len(a)) if a[i] != b[i]]
runs = []
for i in diff:
    if runs and i - runs[-1][1] <= 16: runs[-1][1] = i
    else: runs.append([i, i])
# PE time stamp and checksum, four debug-directory stamps, the module version
# id, the PDB signature and the build path are the only build-identity fields.
assert len(diff) <= 80 and len(runs) <= 10 and all(y - x < 24 for x, y in runs), (len(diff), runs)
rsds = a.find(b"RSDS"); assert rsds > 0
late = [r for r in runs if r[0] >= 0x2000 and not (rsds - 0x1000 <= r[0] <= rsds + 0x200)]
assert len(late) == 1 and late[0][1] - late[0][0] == 15, late
print("identity-only bytes", len(diff), "runs", len(runs))
'@
$compareFile = Join-Path $out 'compare.py'
Set-Content -LiteralPath $compareFile -Value $compare
$text = (& $python $compareFile $accepted (Join-Path $DefaultNativeAotRoot 'nativeaot\artifacts\HostLogProof.elf') 2>&1 | Out-String)
Write-Output $text.Trim()
Check ($LASTEXITCODE -eq 0) 'default profile equals accepted R3A5 image except build-identity fields'

# With every R3B2 block removed, the shared sources are the starting commit's.
$strip = @'
import subprocess, sys
repo, base, path, macro = sys.argv[1:5]
old = subprocess.check_output(["git", "-C", repo, "show", f"{base}:{path}"]).replace(b"\r\n", b"\n").split(b"\n")
new = open(f"{repo}/{path}", "rb").read().replace(b"\r\n", b"\n").split(b"\n")
opening = f"#if defined({macro})".encode()
kept, stack, blocks = [], [], 0       # stack: None = ordinary, True = keep, False = drop
for line in new:
    word = line.strip()
    if word.startswith(b"#if"):
        if word == opening:
            stack.append(False); blocks += 1
            continue
        stack.append(None)
    elif word.startswith((b"#else", b"#elif")) and stack[-1] is not None:
        assert word == b"#else"
        stack[-1] = True
        continue
    elif word.startswith(b"#endif"):
        if stack.pop() is not None:
            continue
    if all(state is not False for state in stack):
        kept.append(line)
assert not stack and blocks and kept == old, (path, blocks, len(kept), len(old))
print(path, "blocks", blocks)
'@
$stripFile = Join-Path $out 'strip.py'
Set-Content -LiteralPath $stripFile -Value $strip
foreach ($entry in @(
        @('tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_platform.cpp', 'GUIDEXOS_NATIVEAOT_TASK_ARENA_BINDING'),
        @('samples/managed/HostLogProof/c102_startup.c', 'HOSTLOGPROOF_TASK_ARENA_BINDING'),
        @('kernel/core/nativeaot_application.cpp', 'GXOS_NATIVEAOT_TASK_ARENA_FIXTURE'))) {
    $text = (& $python $stripFile $repo '5d6640b9d77ae20c7ce67909b308f19cd636c294' $entry[0] $entry[1] 2>&1 | Out-String)
    Write-Output $text.Trim()
    Check ($LASTEXITCODE -eq 0) "without its R3B2 blocks, $($entry[0]) equals the starting commit"
}

# 4
Check ((Sha $ProductionKernel) -eq '1252F46BD2DE7D4B4CF8C4A45B1CD69984E4DF3B6E461E49261D6BD3A0DC96A7') 'production kernel is byte-identical to the accepted kernel'
$production = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($ProductionKernel))
$port = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($FixtureKernel))
Check (-not $production.Contains('TASK-ARENA-R3B2') -and -not $production.Contains('TASK-MEMORY')) 'production kernel has no task-memory or R3B2 text'
foreach ($needle in @('[TASK-ARENA-R3B2] census', '[TASK-ARENA-R3B2] begin=', 'runtime-shutdown=unsupported',
        'context=kernel-trusted', '[TASK-MEMORY-R3B1] lifecycle=', '/system/wall/C102.ELF')) {
    Check ($port.Contains($needle)) "fixture kernel contains $needle"
}
$platformText = Get-Content -LiteralPath (Join-Path $repo 'kernel\core\dotnet_task_memory_platform.cpp') -Raw
Check ($platformText -notmatch 'write_msr|write_cr3|write_cr4|iretq|mov[^\n]*%cr') 'port glue still writes no CR3, CR4 or MSR'

# 5
$text = (& $python (Join-Path $repo 'tests\dotnet_r3b2_guest_evaluate_test.py') $R3B1Run | Out-String)
Write-Output $text.Trim()
Check ($LASTEXITCODE -eq 0) 'evaluator rehearsal'

# 6. Each mutant is one exact replacement; it must compile and then fail.
$cpp = 'kernel\core\dotnet_task_memory.cpp'
$mutants = @(
    @{ n = 'destroy-ignores-bound-arena'; a = 'if (slot->arena.state == TaskArenaState::Bound) return TaskMemoryStatus::ArenaInUse;'; b = '' }
    @{ n = 'unbind-ignores-runtime-shutdown'; a = '!evidence.runtimeShutdownCompleted || '; b = '' }
    @{ n = 'unbind-ignores-census-completeness'; a = '!evidence.referenceCensusComplete ||'; b = '' }
    @{ n = 'unbind-ignores-references'; a = "evidence.outstandingReferences != 0u) {"; b = 'false) {' }
    @{ n = 'unbind-ignores-lease'; a = 'if (lease == 0u || lease != arena.lease)'; b = 'if (lease == 0u)' }
    @{ n = 'bind-ignores-owner'; a = 'if (taskId == 0u || taskId != slot->taskId) return'; b = 'if (taskId == 0u) return' }
    @{ n = 'bind-ignores-range'; a = 'if (kernelVirtualBase != arena.kernelVirtualBase || bytes != arena.bytes ||'; b = 'if (' }
    @{ n = 'arena-ignores-budget'; a = 'needed > s_domain.taskFrameBudget - slot->ownedFrames'; b = 'false' ; w = '    const uint32_t needed = frames_needed(*slot, taskVirtualBase) + (pageCount - 1u);' }
    @{ n = 'arena-charges-one-frame'; a = '+ (pageCount - 1u);'; b = ';' }
    @{ n = 'arena-ignores-contiguity'; a = 'physical != runBase + static_cast<uint64_t>(allocated) * kArenaPageBytes'; b = 'physical == 0u' }
    @{ n = 'zero-check-disabled'; a = 'if (!frame_all_zero(arena_page_physical(arena, page))) return TaskMemoryStatus::ArenaNotZero;'; b = '' }
    @{ n = 'managed-pattern-unchecked'; a = 'if (data[i] != expected) pattern = false;'; b = '' }
    @{ n = 'managed-checksum-unchecked'; a = 'R3B2_CHECK(record.checksum == checksum);'; b = '' }
    @{ n = 'managed-limit-unchecked'; a = 'R3B2_CHECK(e.allocationLimit == arena.kernelVirtualBase + arena.bytes);'; b = '' }
    @{ n = 'reference-end-not-counted'; a = 'value - arena.kernelVirtualBase <= arena.bytes'; b = 'value - arena.kernelVirtualBase < arena.bytes' }
    @{ n = 'contract-ignores-lease'; f = 'kernel\core\include\kernel\dotnet_task_arena_contract.h'; a = ' || binding->lease == 0u'; b = '' }
    @{ n = 'contract-ignores-size'; f = 'kernel\core\include\kernel\dotnet_task_arena_contract.h'; a = ' || binding->bytes != GUIDEXOS_TASK_ARENA_BYTES'; b = '' }
    @{ n = 'contract-ignores-contents'; f = 'kernel\core\include\kernel\dotnet_task_arena_contract.h'; a = 'if (words[index] != 0u) return GUIDEXOS_TASK_ARENA_BIND_NOT_ZERO;'; b = '(void)words[index];' }
)
$results = $mutants | ForEach-Object -ThrottleLimit 6 -Parallel {
    $m = $_; $repo = $using:repo
    $file = if ($m.f) { $m.f } else { $using:cpp }
    $root = Join-Path $using:out "mutants\$($m.n)"
    foreach ($directory in @('kernel\core\include\kernel', 'tests')) { $null = New-Item -ItemType Directory -Force -Path (Join-Path $root $directory) }
    Copy-Item (Join-Path $repo 'kernel\core\include\kernel\*.h') (Join-Path $root 'kernel\core\include\kernel')
    foreach ($s in $using:adapter) { Copy-Item (Join-Path $repo $s) (Join-Path $root $s) }
    Copy-Item (Join-Path $repo 'tests\dotnet_task_managed_arena_test.cpp'), (Join-Path $repo 'tests\dotnet_task_arena_rig.h') (Join-Path $root 'tests')
    $path = Join-Path $root $file
    $t = [IO.File]::ReadAllText($path)
    $from = 0
    if ($m.w) { $from = $t.IndexOf($m.w); if ($from -lt 0) { return "$($m.n)=NOT-APPLIED" } }
    $at = $t.IndexOf($m.a, $from)
    if ($at -lt 0 -or (-not $m.w -and $t.IndexOf($m.a, $at + 1) -ge 0)) { return "$($m.n)=NOT-APPLIED" }
    [IO.File]::WriteAllText($path, $t.Substring(0, $at) + $m.b + $t.Substring($at + $m.a.Length))
    $exe = Join-Path $root 'mutant.exe'
    # Warnings stay off: a mutant may leave a parameter unused.
    $log = & $using:gxx -std=c++14 -O2 -w -fno-exceptions -fno-rtti -DGXOS_DOTNET_TASK_MEMORY_HOSTED_TEST `
        (Join-Path $root 'tests\dotnet_task_managed_arena_test.cpp') @($using:adapter | ForEach-Object { Join-Path $root $_ }) $using:link -o $exe 2>&1
    if ($LASTEXITCODE -ne 0) { return "$($m.n)=NOT-COMPILED $($log | Select-Object -First 3)" }
    $null = & $exe
    if ($LASTEXITCODE -ne 0) { "$($m.n)=killed" } else { "$($m.n)=SURVIVED" }
}
foreach ($line in $results) { Write-Output "  [mutant] $line" }
Check (@($results).Count -eq $mutants.Count) 'every mutant reported'
foreach ($line in $results) { Check ($line.EndsWith('=killed')) "mutant $line" }

Write-Output "R3B2_HOSTED checks=$($script:checks) failures=$($script:failures.Count) mutants=$(@($results | Where-Object { $_.EndsWith('=killed') }).Count)/$($mutants.Count)"
exit [int]($script:failures.Count -ne 0)
