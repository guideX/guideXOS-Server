param([Parameter(Mandatory)][string]$OutputDirectory)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$output = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $output) { throw 'Choose a fresh output directory.' }
New-Item -ItemType Directory -Path $output | Out-Null
$shell = (Get-Process -Id $PID).Path
$tests = @(
    'test-amd64-context-switch', 'test-amd64-memory-foundation',
    'test-amd64-exception-recovery-contract', 'test-amd64-protected-task-contract',
    'test-amd64-timer-preemption-contract', 'test-rexx-recovery7-stack-probes',
    'test-rexx-recovery8-entry-gate', 'test-rexx-recovery8r2-ownership',
    'test-rexx-recovery3-bridge', 'test-native-elf-security-policy'
)
$results = [ordered]@{}
foreach ($test in $tests) {
    $arguments = @('-NoProfile', '-File', (Join-Path $PSScriptRoot ($test + '.ps1')))
    if ($test -ne 'test-rexx-recovery3-bridge') {
        $arguments += @('-OutputDirectory', (Join-Path $output $test))
    }
    $log = Join-Path $output ($test + '.log')
    & $shell @arguments *> $log
    $code = $LASTEXITCODE
    $results[$test] = @{ exit_code = $code; log_sha256 = (Get-FileHash -LiteralPath $log).Hash.ToLowerInvariant() }
    Write-Output "$test exit=$code"
}
$handoffLog = Join-Path $output 'handoff.log'
& python -B (Join-Path $PSScriptRoot 'test-rexx-recovery9r2-handoff.py') *> $handoffLog
$results['handoff'] = @{ exit_code = $LASTEXITCODE; log_sha256 = (Get-FileHash -LiteralPath $handoffLog).Hash.ToLowerInvariant() }
$results | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $output 'results.json') -Encoding utf8
if (@($results.Values | Where-Object { $_.exit_code -ne 0 }).Count) { exit 1 }
