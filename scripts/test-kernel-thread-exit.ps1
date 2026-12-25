#Requires -Version 7.0
# Hosted regression of thread exit with an empty ready queue (process.cpp).
# Each variant must behave as named: the current source passes; the revision
# before the fix and every mutant fail.
# Hosted execution is not evidence of interrupts or of a guest.
param(
    [Parameter(Mandatory = $true)][string]$OutputDirectory,
    [string]$BeforeFixRevision = '03501ef7'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$out = [IO.Path]::GetFullPath($OutputDirectory)
$null = New-Item -ItemType Directory -Path $out -Force
$gxx = (Get-Command g++ -ErrorAction Stop).Source
$flags = @('-std=c++14', '-O2', '-DGXOS_BARE_METAL', '-DGXOS_THREAD_DEBUG_ASSERTS',
    '-iquote', (Join-Path $repo 'kernel\core'), '-iquote', $repo,
    '-idirafter', (Join-Path $repo 'kernel\core\include'), '-idirafter', (Join-Path $repo 'kernel\arch\amd64\include'))
$units = @('kernel\arch\amd64\context_switch.cpp', 'runtime\synchronization\guidexos_scheduler_wait.cpp', 'runtime\synchronization\guidexos_event_baremetal.cpp',
    'runtime\synchronization\guidexos_mutex_baremetal.cpp', 'runtime\thread\guidexos_native_thread_baremetal.cpp',
    'runtime\thread\guidexos_native_stack_bounds.cpp', 'runtime\local_storage\guidexos_local_storage.cpp', 'tests\kernel_thread_exit_test.cpp')
$objects = @($units | ForEach-Object -ThrottleLimit 6 -Parallel {
    $object = Join-Path $using:out ([IO.Path]::GetFileNameWithoutExtension($_) + '.o')
    $log = & $using:gxx @using:flags -Wall -Wextra -c (Join-Path $using:repo $_) -o $object 2>&1
    if ($LASTEXITCODE -ne 0) { throw "$_ : $($log | Select-Object -First 8)" }
    $object
})
$source = [IO.File]::ReadAllText((Join-Path $repo 'kernel\core\process.cpp')).Replace("`r`n", "`n")
$before = ((& git -C $repo show "${BeforeFixRevision}:kernel/core/process.cpp") -join "`n") + "`n"
if ($LASTEXITCODE -ne 0) { throw 'The revision before the fix is not available.' }
$variants = @(
    @{ n = 'current'; t = $source; expect = 'passed' }
    @{ n = 'before-fix'; t = $before; expect = 'failed' }
    @{ n = 'exit-ignores-later-threads'; a = "        KernelThread* next = wait_for_ready();`n        next->state"; b = "        KernelThread* next = pop_ready(); while (next == nullptr) arch::halt();`n        next->state"; expect = 'failed' }
    @{ n = 'teardown-ignores-later-threads'; a = "    KernelThread* next = wait_for_ready();`n    next->state"; b = "    KernelThread* next = pop_ready(); while (next == nullptr) arch::halt();`n    next->state"; expect = 'failed' }
    @{ n = 'idle-with-interrupts-off'; a = "        while (ready_head == nullptr) {`n            arch::enable_interrupts();"; b = "        while (ready_head == nullptr) {"; expect = 'failed' }
    @{ n = 'idle-once'; a = 'while (ready_head == nullptr) {'; b = 'if (ready_head == nullptr) {'; expect = 'failed' }
)
$results = @($variants | ForEach-Object -ThrottleLimit 6 -Parallel {
    $v = $_; $text = $v.t
    if ($v.a) {
        $source = $using:source; $at = $source.IndexOf($v.a)
        # The teardown pattern is less indented, so match it at a line start.
        if ($v.n -like 'teardown*') { $at = $source.IndexOf("`n" + $v.a) + 1 }
        if ($at -le 0) { return [pscustomobject]@{ n = $v.n; expect = $v.expect; state = 'NOT-APPLIED'; log = '' } }
        $text = $source.Substring(0, $at) + $v.b + $source.Substring($at + $v.a.Length)
    }
    $root = Join-Path $using:out $v.n
    $null = New-Item -ItemType Directory -Force -Path $root
    $cpp = Join-Path $root 'process.cpp'; $exe = Join-Path $root 'exit.exe'
    [IO.File]::WriteAllText($cpp, $text)
    $log = & $using:gxx @using:flags -w $cpp @using:objects -o $exe 2>&1
    if ($LASTEXITCODE -ne 0) { return [pscustomobject]@{ n = $v.n; expect = $v.expect; state = 'NOT-COMPILED'; log = ($log | Select-Object -First 10 | Out-String) } }
    $log = (& $exe 2>&1 | Out-String); $exit = $LASTEXITCODE
    Set-Content -LiteralPath (Join-Path $root 'run.txt') -Value $log
    $state = if ($log -notmatch 'KERNEL_THREAD_EXIT cases=7 failed=(\d+)') { 'NO-RESULT' } elseif ($exit -eq 0) { 'passed' } else { 'failed' }
    [pscustomobject]@{ n = $v.n; expect = $v.expect; state = $state; log = $log }
})
$bad = $variants.Count - $results.Count
foreach ($r in $results) {
    Write-Output "[$($r.n)] $($r.state), expected $($r.expect)"
    if ($r.n -in 'current', 'before-fix' -or $r.state -ne $r.expect) { Write-Output $r.log.Trim() }
    if ($r.state -ne $r.expect) { $bad++ }
}
Write-Output "KERNEL_THREAD_EXIT_SUITE=$(if ($bad) { 'FAIL' } else { 'PASS' }) variants=$($variants.Count) unexpected=$bad"
exit [int]($bad -ne 0)
