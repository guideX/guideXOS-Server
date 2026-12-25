#Requires -Version 7.0
# Hosted regression of the AMD64 context switch (context_switch.cpp).
# Every register that the calling convention preserves must survive a switch,
# and joins that depend on it must succeed. The current source passes; the
# revision before the fix and every mutant fail.
# Hosted execution is not evidence of interrupts or of a guest.
param(
    [Parameter(Mandatory = $true)][string]$OutputDirectory,
    [string]$BeforeFixRevision = '7a757844'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$out = [IO.Path]::GetFullPath($OutputDirectory)
$null = New-Item -ItemType Directory -Path $out -Force
$gxx = (Get-Command g++ -ErrorAction Stop).Source
$flags = @('-std=c++14', '-O2', '-DGXOS_BARE_METAL', '-DGXOS_THREAD_DEBUG_ASSERTS',
    '-iquote', (Join-Path $repo 'kernel\core'), '-iquote', $repo, '-idirafter', (Join-Path $repo 'kernel\core\include'))
$arch = Join-Path $repo 'kernel\arch\amd64'
$units = @('kernel\core\process.cpp', 'runtime\synchronization\guidexos_scheduler_wait.cpp',
    'runtime\synchronization\guidexos_event_baremetal.cpp', 'runtime\synchronization\guidexos_mutex_baremetal.cpp',
    'runtime\thread\guidexos_native_thread_baremetal.cpp', 'runtime\thread\guidexos_native_stack_bounds.cpp',
    'runtime\local_storage\guidexos_local_storage.cpp')
$objects = @($units | ForEach-Object -ThrottleLimit 6 -Parallel {
    $object = Join-Path $using:out ([IO.Path]::GetFileNameWithoutExtension($_) + '.o')
    $log = & $using:gxx @using:flags -idirafter (Join-Path $using:arch 'include') -w -c (Join-Path $using:repo $_) -o $object 2>&1
    if ($LASTEXITCODE -ne 0) { throw "$_ : $($log | Select-Object -First 8)" }
    $object
})
$source = [IO.File]::ReadAllText((Join-Path $arch 'context_switch.cpp')).Replace("`r`n", "`n")
$header = [IO.File]::ReadAllText((Join-Path $arch 'include\arch\context_switch.h')).Replace("`r`n", "`n")
$beforeSource = (& git -C $repo show "${BeforeFixRevision}:kernel/arch/amd64/context_switch.cpp") -join "`n"
$beforeHeader = (& git -C $repo show "${BeforeFixRevision}:kernel/arch/amd64/include/arch/context_switch.h") -join "`n"
if ($LASTEXITCODE -ne 0) { throw 'The revision before the fix is not available.' }
$variants = @(@{ n = 'current'; s = $source; h = $header; expect = 'passed' }
    @{ n = 'before-fix'; s = $beforeSource; h = $beforeHeader; expect = 'failed' })
# One mutant per saved and per restored register.
$lines = @($source -split "`n" | Where-Object { $_ -match '^\s+"\s+mov(ups)?\s+(%(rbx|rbp|r1[2-5]|rsi|rdi|xmm\d+), \d+\(%rsp\)|\d+\(%rdx\), %(rbx|rbp|r1[2-5]|rsi|rdi|xmm\d+))\\n"' })
if ($lines.Count -ne 36) { throw "Expected 36 register moves, found $($lines.Count)." }
foreach ($line in $lines) {
    if ([regex]::Matches($source, [regex]::Escape($line)).Count -ne 1) { throw "Not unique: $line" }
    $name = ($line -replace '\\n.*' -replace '[^a-z0-9]+', '-').Trim('-')
    $variants += @{ n = "drop-$name"; s = $source.Replace($line, ''); h = $header; expect = 'failed' }
}
$results = @($variants | ForEach-Object -ThrottleLimit 8 -Parallel {
    $v = $_; $root = Join-Path $using:out $v.n
    $null = New-Item -ItemType Directory -Force -Path (Join-Path $root 'include\arch')
    Copy-Item (Join-Path $using:arch 'include\arch\*.h') (Join-Path $root 'include\arch') -Force
    [IO.File]::WriteAllText((Join-Path $root 'include\arch\context_switch.h'), $v.h)
    $cpp = Join-Path $root 'context_switch.cpp'; $exe = Join-Path $root 'switch.exe'
    [IO.File]::WriteAllText($cpp, $v.s)
    $log = & $using:gxx @using:flags -idirafter (Join-Path $root 'include') -w $cpp (Join-Path $using:repo 'tests\kernel_context_switch_test.cpp') @using:objects -o $exe 2>&1
    if ($LASTEXITCODE -ne 0) { return [pscustomobject]@{ n = $v.n; expect = $v.expect; state = 'NOT-COMPILED'; log = ($log | Select-Object -First 10 | Out-String) } }
    $log = (& $exe 2>&1 | Out-String); $exit = $LASTEXITCODE
    Set-Content -LiteralPath (Join-Path $root 'run.txt') -Value $log
    $state = if ($log -notmatch 'KERNEL_CONTEXT_SWITCH cases=4 failed=(\d+)') { 'NO-RESULT' } elseif ($exit -eq 0) { 'passed' } else { 'failed' }
    [pscustomobject]@{ n = $v.n; expect = $v.expect; state = $state; log = $log }
})
$bad = $variants.Count - $results.Count
foreach ($r in $results) {
    Write-Output "[$($r.n)] $($r.state), expected $($r.expect)"
    if ($r.n -eq 'current' -or $r.state -ne $r.expect) { Write-Output $r.log.Trim() }
    if ($r.state -ne $r.expect) { $bad++ }
}
Write-Output "KERNEL_CONTEXT_SWITCH_SUITE=$(if ($bad) { 'FAIL' } else { 'PASS' }) variants=$($variants.Count) unexpected=$bad"
exit [int]($bad -ne 0)
