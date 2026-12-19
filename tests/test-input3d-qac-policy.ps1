Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path (Split-Path -Parent $PSScriptRoot) 'scripts/input3d-qac-policy.ps1')
$script:checks = 0
function Assert-Policy([bool]$Condition, [string]$Name) {
    $script:checks++
    if (-not $Condition) { throw "FAIL $Name" }
}
function Read-FakeCensus([string]$Command) {
    if ($script:case -in 'unavailable','timeout') { return @{ExitCode=2;Text=''} }
    $text = switch ($Command) {
        status {
            if ($script:case -eq 'foreign') { 'Coordinator: Online' + "`nQEMU processes: 1 (1 foreign)" }
            elseif ($script:case -eq 'denied') { 'Coordinator: Offline' }
            else { "Coordinator: Online`nQEMU processes: 0 (0 foreign)`nManaged sessions: 0; queued: 0; blocked: 0" }
        }
        list { if ($script:case -eq 'owned') { 'Reservations: 1' } else { 'Reservations: 0' } }
        queue { if ($script:case -eq 'queued') { 'Queued reservations: 1' } else { 'Queued reservations: 0' } }
    }
    return @{ExitCode=0;Text=$text}
}
function Get-FakePlan {
    New-Input3dQacPlan -QacPath 'qac.exe' -QemuPath 'qemu-system-x86_64.exe' -GuestArguments @('-name','a b') -ReadCensus ${function:Read-FakeCensus}
}
$script:case = 'valid'
$plan = Get-FakePlan
Assert-Policy ($plan.FilePath -eq 'qac.exe') 'QAC executable only'
Assert-Policy (($plan.Arguments[0..6] -join '|') -eq 'run|--project|guideXOSServer|--mode|acceptance|--|qemu-system-x86_64.exe') 'direct child contract'
Assert-Policy ($plan.Arguments[8] -eq 'a b') 'argument boundary'
foreach ($script:case in 'unavailable','timeout','foreign','denied','owned','queued') {
    $rejected = $false
    try { $null = Get-FakePlan } catch { $rejected = $true }
    Assert-Policy $rejected $script:case
}
$rejected = $false
try { $null = New-Input3dQacPlan -QacPath 'qac.exe' -QemuPath 'wrapper.ps1' -GuestArguments @('x') -ReadCensus ${function:Read-FakeCensus} } catch { $rejected = $true }
Assert-Policy $rejected 'wrapper rejected'
$child = Get-Input3dQacChildEvidence 'QAC QEMU launched: reservation=abc123 pid=42'
Assert-Policy ($child.ProcessId -eq 42 -and $child.Reservation -eq 'abc123') 'registered child evidence'
Assert-Policy ($null -eq (Get-Input3dQacChildEvidence 'launch failed')) 'missing reservation evidence'
Assert-Policy (Test-Input3dQacRelease 'QAC reservation released: id=abc123 pid=42' $child 0) 'verified release'
Assert-Policy (-not (Test-Input3dQacRelease 'QAC reservation released: id=abc123 pid=43' $child 0)) 'foreign child rejected'
Assert-Policy (-not (Test-Input3dQacRelease 'QAC reservation released: id=abc123 pid=42' $child 3)) 'failure rejected'
Assert-Policy (-not (Test-Input3dQacRelease 'cleanup failed' $child 0)) 'unverified cleanup rejected'
Assert-Policy (-not (Test-Input3dQacRelease 'anything' $null 0)) 'missing token rejected'
"Input3d QAC plan: $script:checks checks passed"
