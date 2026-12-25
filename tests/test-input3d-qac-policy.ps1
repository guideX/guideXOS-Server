Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path (Split-Path -Parent $PSScriptRoot) 'scripts/input3d-qac-policy.ps1')
$script:checks = 0
$script:queries = @()
function Assert-Policy([bool]$Condition, [string]$Name) {
    $script:checks++
    if (-not $Condition) { throw "FAIL $Name" }
}
function Read-FakeCensus([string]$Command) {
    $script:queries += $Command
    if ($script:case -in 'unavailable','timeout') { return @{ExitCode=2;Text=''} }
    if ($script:case -eq 'denied') { return @{ExitCode=0;Text='Coordinator: Offline'} }
    return @{ExitCode=0;Text="Coordinator: Online`nQEMU processes: 0 (0 foreign)"}
}
function Get-FakePlan {
    New-Input3dQacPlan -QacPath 'qac.exe' -QemuPath 'qemu-system-x86_64.exe' -GuestArguments @('-name','a b') -ReadCensus ${function:Read-FakeCensus}
}
$script:case = 'valid'
$script:queries = @()
$plan = Get-FakePlan
Assert-Policy ($plan.FilePath -eq 'qac.exe') 'QAC executable only'
Assert-Policy (($plan.Arguments[0..6] -join '|') -eq 'run|--project|guideXOSServer|--mode|acceptance|--|qemu-system-x86_64.exe') 'direct child contract'
Assert-Policy ($plan.Arguments[8] -eq 'a b') 'argument boundary'
Assert-Policy (($script:queries -join ',') -eq 'status') 'QAC run owns admission and queue'
foreach ($script:case in 'unavailable','timeout','denied') {
    $rejected = $false
    try { $null = Get-FakePlan } catch { $rejected = $true }
    Assert-Policy $rejected $script:case
}
foreach ($script:case in 'foreign','owned','queued') {
    $queuedPlan = Get-FakePlan
    Assert-Policy ($queuedPlan.Arguments[0] -eq 'run') "$script:case delegated to QAC"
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
Assert-Policy (Test-Input3dGuestSafety ('0' * 64)) 'unblocked candidate remains eligible for review'
Assert-Policy (-not (Test-Input3dGuestSafety 'daf279d88c5e39b29249616dc0c2cf479a849cefa1da32961212d48837c5f6cd')) 'R17R9 live NIC DMA image refused before admission'
"Input3d QAC plan: $script:checks checks passed"
