param(
    [Parameter(Mandatory)][string]$EvidenceDirectory,
    [Parameter(Mandatory)][switch]$OwnerApproved
)

$ErrorActionPreference = 'Stop'
if (-not $OwnerApproved) { throw 'Explicit owner approval is required.' }
if (Test-Path -LiteralPath $EvidenceDirectory) { throw 'Evidence directory must be new.' }
$null = New-Item -ItemType Directory -Path $EvidenceDirectory
$info = [Diagnostics.ProcessStartInfo]::new()
$info.FileName = "$env:WINDIR\System32\wsl.exe"
$info.Arguments = '--distribution Ubuntu-24.04 --user root --exec /usr/bin/journalctl --boot --no-pager --output=short-iso --lines=250'
$info.UseShellExecute = $false
$info.RedirectStandardOutput = $true
$info.RedirectStandardError = $true
$info.CreateNoWindow = $true
$client = [Diagnostics.Process]::new()
$client.StartInfo = $info
$record = [ordered]@{ command = "wsl.exe $($info.Arguments)"; start = (Get-Date).ToString('o'); pid = $null; timedOut = $false; exitCode = $null; error = $null; stdoutTruncated = $false; stderrTruncated = $false; cleanupConfirmed = $false }
$buffers = @([byte[]]::new(4096), [byte[]]::new(4096))
$outputs = @([IO.MemoryStream]::new(), [IO.MemoryStream]::new())
$limits = @(524288, 65536)
$tasks = @($null, $null)
$started = $false
$watch = [Diagnostics.Stopwatch]::StartNew()
try {
    $started = $client.Start()
    if (-not $started) { throw 'Client did not start.' }
    $record.pid = $client.Id
    $streams = @($client.StandardOutput.BaseStream, $client.StandardError.BaseStream)
    for ($i = 0; $i -lt 2; $i++) { $tasks[$i] = $streams[$i].ReadAsync($buffers[$i], 0, 4096) }
    while ($watch.ElapsedMilliseconds -lt 15000) {
        for ($i = 0; $i -lt 2; $i++) {
            if ($null -ne $tasks[$i] -and $tasks[$i].IsCompleted) {
                $count = $tasks[$i].GetAwaiter().GetResult()
                if ($count -eq 0) { $tasks[$i] = $null; continue }
                $keep = [Math]::Min($count, [int]($limits[$i] - $outputs[$i].Length))
                if ($keep -gt 0) { $outputs[$i].Write($buffers[$i], 0, $keep) }
                if ($keep -lt $count) {
                    if ($i -eq 0) { $record.stdoutTruncated = $true } else { $record.stderrTruncated = $true }
                }
                $tasks[$i] = $streams[$i].ReadAsync($buffers[$i], 0, 4096)
            }
        }
        if ($client.HasExited -and $null -eq $tasks[0] -and $null -eq $tasks[1]) { break }
        Start-Sleep -Milliseconds 10
    }
    if (-not $client.HasExited) { $record.timedOut = $true }
} catch {
    $record.error = $_.Exception.Message
} finally {
    if ($started) {
        try {
            if (-not $client.HasExited) { $client.Kill() }
            $record.cleanupConfirmed = $client.WaitForExit(2000)
            if ($record.cleanupConfirmed) { $record.exitCode = $client.ExitCode }
        } catch { $record.error = $_.Exception.Message }
    }
    $watch.Stop()
    $record.elapsedSeconds = $watch.Elapsed.TotalSeconds
    $record.end = (Get-Date).ToString('o')
    [IO.File]::WriteAllBytes((Join-Path $EvidenceDirectory 'stdout.txt'), $outputs[0].ToArray())
    [IO.File]::WriteAllBytes((Join-Path $EvidenceDirectory 'stderr.txt'), $outputs[1].ToArray())
    $record | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $EvidenceDirectory 'probe.json') -Encoding UTF8
    $client.Dispose()
}
$record | ConvertTo-Json
