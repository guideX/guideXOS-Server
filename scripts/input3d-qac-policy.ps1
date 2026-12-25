Set-StrictMode -Version Latest

# QAC owns admission, reservation tokens, child registration and release.
# The run command waits in QAC's normal queue and must obtain its own grant.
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
    $result = & $ReadCensus 'status'
    if ($result.ExitCode -ne 0) { throw 'QAC status failed' }
    if ([string]$result.Text -notmatch 'Coordinator: Online') {
        throw 'QAC coordinator is unavailable'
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

function Test-Input3dGuestSafety([string]$IsoSha256) {
    # This authenticated R17R9 image activates E1000 DMA and transmits during
    # boot. R17R10 forbids live NIC DMA testing, so it cannot enter QAC.
    $blockedR17R9 = 'daf279d88c5e39b29249616dc0c2cf479a849cefa1da32961212d48837c5f6cd'
    return $IsoSha256 -notmatch ('^(?i)' + [regex]::Escape($blockedR17R9) + '$')
}
