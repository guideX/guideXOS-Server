#Requires -Version 7.0
# RECOVERY3-R3B3 hosted qualification of the stoppable finalizer worker.
#
#  1. The gate, the kernel's worker functions (extracted verbatim) and the real
#     scheduler and context switch sources.
#  2. Placement of the gate and of the stop in the kernel source.
#  3. The built kernels: production byte-identical and free of the gate; the
#     fixture kernel carries it; the fixture image is the accepted one.
#  4. Mutants, each of which must compile and then fail 1.
# Hosted execution is not evidence of interrupts or of a guest.
param(
    [Parameter(Mandatory = $true)][string]$OutputDirectory,
    [Parameter(Mandatory = $true)][string]$FixtureImage,
    [Parameter(Mandatory = $true)][string]$ProductionKernel,
    [Parameter(Mandatory = $true)][string]$FixtureKernel
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$out = [IO.Path]::GetFullPath($OutputDirectory)
$null = New-Item -ItemType Directory -Path $out -Force
$script:checks = 0
$script:failures = [Collections.Generic.List[string]]::new()
function Check([bool]$condition, [string]$name) {
    $script:checks++
    if (-not $condition) { $script:failures.Add($name); Write-Output "FAIL: $name" }
}
function Sha([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash }
function Cut([string]$text, [string]$from, [string]$to) {
    $a = $text.IndexOf($from); $b = $text.IndexOf($to, [Math]::Max($a, 0))
    if ($a -lt 0 -or $b -lt 0 -or $text.IndexOf($from, $a + 1) -ge 0) { throw "Region not found: $from" }
    $text.Substring($a, $b - $a)
}

$gxx = (Get-Command g++ -ErrorAction Stop).Source
$source = [IO.File]::ReadAllText((Join-Path $repo 'kernel\core\nativeaot_application.cpp')).Replace("`r`n", "`n")
$header = [IO.File]::ReadAllText((Join-Path $repo 'kernel\core\include\kernel\dotnet_worker_gate.h')).Replace("`r`n", "`n")
$worker = (Cut $source 'struct WorkerSlot {' 'struct NativeAotTlsGsArea {') +
    "WorkerSlot g_workers[kMaxWorkerSlots] = {};`n" +
    (Cut $source "#if defined(GXOS_NATIVEAOT_TASK_ARENA_FIXTURE)`n// RECOVERY3-R3B3: engaged for the task-arena fixture only." 'uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL counter()')
$stop = Cut $source 'bool stopTaskArenaWorker() {' "#endif`nLaunchStatus launchInternal("

$flags = @('-std=c++14', '-O2', '-DGXOS_BARE_METAL', '-DGXOS_THREAD_DEBUG_ASSERTS', '-DGXOS_NATIVEAOT_TASK_ARENA_FIXTURE',
    '-iquote', $repo, '-idirafter', (Join-Path $repo 'kernel\core\include'), '-idirafter', (Join-Path $repo 'kernel\arch\amd64\include'))
# The scheduler and runtime objects are the same for every variant.
$units = @('kernel\core\process.cpp', 'kernel\arch\amd64\context_switch.cpp', 'runtime\synchronization\guidexos_scheduler_wait.cpp',
    'runtime\synchronization\guidexos_event_baremetal.cpp', 'runtime\synchronization\guidexos_mutex_baremetal.cpp',
    'runtime\thread\guidexos_native_thread_baremetal.cpp', 'runtime\thread\guidexos_native_stack_bounds.cpp',
    'runtime\local_storage\guidexos_local_storage.cpp')
$objects = @($units | ForEach-Object -ThrottleLimit 6 -Parallel {
    $object = Join-Path $using:out ([IO.Path]::GetFileNameWithoutExtension($_) + '.o')
    $log = & $using:gxx @using:flags -w -c (Join-Path $using:repo $_) -o $object 2>&1
    if ($LASTEXITCODE -ne 0) { throw "$_ : $($log | Select-Object -First 8)" }
    $object
})
Check ($objects.Count -eq $units.Count) 'scheduler and runtime sources compile'

# 1 and 4. Each mutant is one exact replacement in the gate (h), the worker
# functions (w) or the kernel stop (s).
$variants = @(
    @{ n = 'original' }
    @{ n = 'gate-removed'; f = 'w'; a = 'if (g_workerGate.owns(worker)) return g_workerGate.hold();'; b = '' }
    @{ n = 'gate-after-attach'; f = 'w'; a = 'if (g_workerGate.owns(worker)) return'; b = '(void)guidexos::nativeaot::threadstore::attachCurrentThread(); if (g_workerGate.owns(worker)) return' }
    @{ n = 'signal-omitted'; f = 'h'; a = 'return release_.signal() == gxos::runtime::EventStatus::Ok;'; b = 'return true;' }
    @{ n = 'stop-flag-omitted'; f = 'h'; a = '__atomic_store_n(&stop_, 1u, __ATOMIC_RELEASE);'; b = '' }
    @{ n = 'release-after-timeout'; f = 'h'; a = 'if (joined == 1) return StopStatus::JoinTimedOut;'; b = 'if (joined == 1) { (void)release(); return StopStatus::JoinTimedOut; }' }
    @{ n = 'timeout-treated-as-joined'; f = 'h'; a = 'if (joined == 1) return StopStatus::JoinTimedOut;'; b = 'if (joined == 1) return StopStatus::Ok;' }
    @{ n = 'exit-result-ignored'; f = 'h'; a = 'if (result != kStoppedAtGate) return StopStatus::UnexpectedExit;'; b = '' }
    @{ n = 'failed-wait-counts-as-stop'; f = 'h'; a = 'return stopRequested() ? kStoppedAtGate : 0u;'; b = 'return kStoppedAtGate;' }
    @{ n = 'second-stop-not-detected'; f = 'h'; a = 'if (gate.state() == GateState::Stopped) return StopStatus::AlreadyStopped;'; b = '' }
    @{ n = 'second-worker-allowed'; f = 'w'; a = 'if (g_workerGate.engaged() && !g_workerGate.claim(&worker)) {'; b = 'if (g_workerGate.engaged()) (void)g_workerGate.claim(&worker); if (false) {' }
    @{ n = 'claim-kept-after-create-failure'; f = 'w'; a = 'if (g_workerGate.owns(&worker)) g_workerGate.unclaim();'; b = '' }
    @{ n = 'slot-not-released'; f = 'h'; a = 'if (release() != 0) return StopStatus::ReleaseFailed;'; b = '(void)release;' }
    @{ n = 'gs-not-compared'; f = 's'; a = 'bool unchanged = arch::amd64::read_msr(kGsBaseMsr) == gsBefore;'; b = '(void)gsBefore; bool unchanged = true;' }
    @{ n = 'tls-not-compared'; f = 's'; a = 'unchanged = unchanged && taskArenaTlsWord(kWords[i]) == before[i];'; b = '' }
    @{ n = 'frame-not-compared'; f = 's'; a = "unchanged = unchanged && taskArenaTlsWord(kWords[i]) == before[i];"; b = 'unchanged = unchanged && (i == 2u || taskArenaTlsWord(kWords[i]) == before[i]);' }
)
$results = @($variants | ForEach-Object -ThrottleLimit 6 -Parallel {
    $v = $_
    $text = @{ h = $using:header; w = $using:worker; s = $using:stop }
    if ($v.f) {
        $t = $text[$v.f]; $at = $t.IndexOf($v.a)
        if ($at -lt 0 -or $t.IndexOf($v.a, $at + 1) -ge 0) { return [pscustomobject]@{ n = $v.n; state = 'NOT-APPLIED'; log = '' } }
        $text[$v.f] = $t.Substring(0, $at) + $v.b + $t.Substring($at + $v.a.Length)
    }
    $root = Join-Path $using:out "variants\$($v.n)"
    $null = New-Item -ItemType Directory -Force -Path $root
    [IO.File]::WriteAllText((Join-Path $root 'dotnet_worker_gate.h'), $text.h)
    [IO.File]::WriteAllText((Join-Path $root 'worker_region.inc'), $text.w)
    [IO.File]::WriteAllText((Join-Path $root 'stop_region.inc'), $text.s)
    $exe = Join-Path $root 'gate.exe'
    [string[]]$warnings = if ($v.f) { @('-w') } else { @('-Wall', '-Wextra', '-Werror', '-Wno-attributes', '-Wno-ignored-attributes') }
    $log = & $using:gxx -I $root @using:flags @warnings (Join-Path $using:repo 'tests\dotnet_worker_gate_test.cpp') @using:objects -o $exe 2>&1
    if ($LASTEXITCODE -ne 0) { return [pscustomobject]@{ n = $v.n; state = 'NOT-COMPILED'; log = ($log | Select-Object -First 12 | Out-String) } }
    $log = (& $exe 2>&1 | Out-String); $exit = $LASTEXITCODE
    Set-Content -LiteralPath (Join-Path $root 'run.txt') -Value $log
    [pscustomobject]@{ n = $v.n; state = $(if ($exit -eq 0) { 'passed' } else { 'failed' }); log = $log }
})
Check ($results.Count -eq $variants.Count) 'every variant reported'
$killed = 0
foreach ($r in $results) {
    if ($r.n -eq 'original') {
        Write-Output $r.log.Trim()
        Check ($r.state -eq 'passed' -and $r.log -match 'DOTNET_WORKER_GATE cases=15 failed=0') 'worker gate 15/15 cases'
        continue
    }
    if ($r.state -eq 'failed') { $killed++ } elseif ($r.log) { Write-Output $r.log }
    Write-Output "  [mutant] $($r.n)=$($r.state)"
    Check ($r.state -eq 'failed') "mutant $($r.n) is killed"
}

# 2
$launch = $source.Substring($source.IndexOf('LaunchStatus launchInternal('))
$order = @('g_workerGate.engage()', 'managedReturn = finishTaskArenaFixture(', "    arch::amd64::enable_interrupts();`n    g_activeManagedContext = nullptr;", '!stopTaskArenaWorker()', 'report->managedReturn = managedReturn;')
$at = 0; $ordered = $true
foreach ($needle in $order) { $at = $launch.IndexOf($needle, $at); if ($at -lt 0) { $ordered = $false; break } }
Check $ordered 'engaged before entry; stopped after the census, with interrupts enabled, before the result is reported'
Check (-not ($worker + $stop + $header).Contains('terminate_process_threads')) 'the stop does not use process teardown'

# 3
Check ((Sha $FixtureImage) -eq '837E8894108D6F35A73DBB453ABBD5B1F92978DFB46DC6F93FFDF029D593B945') 'fixture image is the accepted R3B2 image'
Check ((Sha $ProductionKernel) -eq '1252F46BD2DE7D4B4CF8C4A45B1CD69984E4DF3B6E461E49261D6BD3A0DC96A7') 'production kernel is byte-identical to the accepted kernel'
Check (-not [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($ProductionKernel)).Contains('TASK-ARENA-R3B3')) 'production kernel has no gate text'
Check ([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($FixtureKernel)).Contains('[TASK-ARENA-R3B3] worker-stop=')) 'fixture kernel carries the stop'

Write-Output "R3B3_WORKER_GATE checks=$($script:checks) failures=$($script:failures.Count) mutants=$killed/$($variants.Count - 1)"
exit [int]($script:failures.Count -ne 0)
