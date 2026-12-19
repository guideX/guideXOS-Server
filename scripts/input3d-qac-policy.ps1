Set-StrictMode -Version Latest

# QAC owns admission, reservation tokens, child registration and release.
# Preflight is informational. The run command must still obtain its own grant.
function New-Input3dQacPlan {
    param(
        [Parameter(Mandatory)][string]$QacPath,
        [Parameter(Mandatory)][string]$QemuPath,
        [Parameter(Mandatory)][string[]]$GuestArguments,
        [Parameter(Mandatory)][scriptblock]$ReadCensus
    )
    if ([IO.Path]::GetFileName($QemuPath) -notmatch '^qemu-system-[a-z0-9_-]+\.exe$') {
        throw 'A direct QEMU executable is required'
    }
    foreach ($command in 'status','list','queue') {
        $result = & $ReadCensus $command
        if ($result.ExitCode -ne 0) { throw "QAC $command failed" }
        $text = [string]$result.Text
        switch ($command) {
            'status' {
                if ($text -notmatch 'Coordinator: Online' -or
                    $text -notmatch 'QEMU processes:\s*0 \(0 foreign\)' -or
                    $text -notmatch 'Managed sessions: 0; queued: 0; blocked: 0') {
                    throw 'QAC status is unavailable or resources are occupied'
                }
            }
            'list' { if ($text -notmatch '(?m)^Reservations: 0\s*$') { throw 'Reservations exist or list is invalid' } }
            'queue' { if ($text -notmatch '(?m)^Queued reservations: 0\s*$') { throw 'Queue is occupied or invalid' } }
        }
    }
    # No alternate launch command is returned on any failure.
    return [PSCustomObject]@{
        FilePath = $QacPath
        Arguments = @('run','--project','guideXOSServer','--mode','acceptance','--',$QemuPath) + $GuestArguments
    }
}

function Get-Input3dQacChildEvidence([string]$LogText) {
    $match = [regex]::Match($LogText, 'QAC QEMU launched: reservation=([a-fA-F0-9]+) pid=(\d+)')
    if (-not $match.Success) { return $null }
    return [PSCustomObject]@{ Reservation = $match.Groups[1].Value; ProcessId = [int]$match.Groups[2].Value }
}

function Test-Input3dQacRelease([string]$LogText, $Child, [int]$ExitCode) {
    if ($null -eq $Child -or $ExitCode -ne 0) { return $false }
    $pattern = 'QAC reservation released: id=' + [regex]::Escape($Child.Reservation) + ' pid=' + $Child.ProcessId + '(?:\s|$)'
    return $LogText -match $pattern
}
