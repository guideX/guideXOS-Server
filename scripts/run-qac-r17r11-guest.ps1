[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Boot1','Boot2')][string]$Scenario,
    [Parameter(Mandatory)][string]$IsoPath,
    [Parameter(Mandatory)][string]$IsoSha256,
    [Parameter(Mandatory)][string]$ManifestPath
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'input3d-r17r11-policy.ps1')
. (Join-Path $PSScriptRoot 'input3d-qac-policy.ps1')
$root = Split-Path -Parent $PSScriptRoot
$iso = (Resolve-Path -LiteralPath $IsoPath).Path
$manifestFile = (Resolve-Path -LiteralPath $ManifestPath).Path
$actualHash = (Get-FileHash -LiteralPath $iso -Algorithm SHA256).Hash.ToLowerInvariant()
if ($actualHash -cne $IsoSha256.ToLowerInvariant()) { throw 'R17R11 candidate ISO hash mismatch' }
$manifest = Get-Content -LiteralPath $manifestFile -Raw | ConvertFrom-Json
if (-not (Test-Input3dR17R11CandidateManifest $manifest $actualHash)) {
    throw 'Candidate policy or authenticated build identity is incompatible; QAC was not invoked.'
}
& (Join-Path $PSScriptRoot 'test-release-iso.ps1') -IsoPath $iso -ManifestPath $manifestFile
if ($LASTEXITCODE -ne 0) { throw 'Static ISO artifact audit failed; QAC was not invoked.' }

$qac = 'D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe'
$qemu = 'C:\Program Files\qemu\qemu-system-x86_64.exe'
$firmware = 'C:\Program Files\qemu\share\edk2-x86_64-code.fd'
$vars = 'C:\Program Files\qemu\share\edk2-i386-vars.fd'
foreach ($path in @($qac,$qemu,$firmware,$vars)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Required QAC guest tool is unavailable: $path" }
}

# Do not create a run or reservation while another owner's acceptance is live.
$census = @{}
foreach ($command in 'status','list','queue') {
    $output = & $qac $command 2>&1
    if ($LASTEXITCODE -ne 0) { throw "QAC $command failed; candidate was not launched." }
    $census[$command] = $output | Out-String
}
if ($census.status -notmatch 'Coordinator: Online' -or
    $census.status -notmatch 'QEMU processes: 0' -or
    $census.status -notmatch 'Managed sessions: 0; queued: 0; blocked: 0' -or
    $census.list -notmatch 'Reservations: 0' -or
    $census.queue -notmatch 'Queued reservations: 0') {
    throw 'QAC is not idle and exclusive; candidate was not launched and existing reservations were left untouched.'
}

$run = Join-Path $root ('out\input3d-r17r11-current\guest\' + $Scenario + '-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $run -Force | Out-Null
$census.GetEnumerator() | ForEach-Object { "[$($_.Key)]`n$($_.Value)" } |
    Set-Content -LiteralPath (Join-Path $run 'preflight-qac.txt')
Copy-Item -LiteralPath $vars -Destination (Join-Path $run 'vars.fd')
$listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0)
$listener.Start(); $port = $listener.LocalEndpoint.Port; $listener.Stop()
$guestName = 'gxos-r17r11-' + [guid]::NewGuid().ToString('N')
$serial = Join-Path $run 'serial.log'
$qmpLog = Join-Path $run 'qmp.log'
$arguments = @('-machine','q35','-m','1024M',
    '-drive',"if=pflash,format=raw,unit=0,readonly=on,file=$firmware",
    '-drive',"if=pflash,format=raw,unit=1,file=$run\vars.fd",
    '-drive',"if=none,id=cd,file=$iso,media=cdrom,readonly=on,format=raw",
    '-device','ide-cd,drive=cd,bootindex=1','-device','intel-iommu',
    '-device','qemu-xhci,id=xhci','-display','none','-monitor','none',
    '-qmp',"tcp:127.0.0.1:$port,server=on,wait=off",'-serial',"file:$serial",'-no-reboot',
    '-name',$guestName)
$readCensus = {
    param($command)
    $output = & $qac $command 2>&1
    [PSCustomObject]@{ ExitCode=$LASTEXITCODE; Text=($output | Out-String) }
}
$plan = New-Input3dQacPlan -QacPath $qac -QemuPath $qemu -GuestArguments $arguments -ReadCensus $readCensus
$plan.Arguments | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $run 'qac-arguments.json')
$quoted = $plan.Arguments | ForEach-Object { '"' + $_.Replace('"','\"') + '"' }
$process = $null; $client = $null; $reader = $null; $writer = $null
$childEvidence = $null; $endpointVerified = $false; $boot = $false; $quit = $false; $failure = $null
$serialText = ''; $policyDenied = $false; $forbiddenSoftwareMarkers = @()
function Send-Qmp([string]$Command) {
    $writer.WriteLine((@{execute=$Command} | ConvertTo-Json -Compress))
    Add-Content -LiteralPath $qmpLog -Value ("UTC={0:o} SEND {1}" -f [DateTime]::UtcNow,$Command)
    while ($true) {
        $line = $reader.ReadLine()
        if ($null -eq $line) { throw 'QMP connection closed' }
        Add-Content -LiteralPath $qmpLog -Value ("UTC={0:o} {1}" -f [DateTime]::UtcNow,$line)
        $response = $line | ConvertFrom-Json
        if ($response.PSObject.Properties.Name -contains 'error') { throw $line }
        if ($response.PSObject.Properties.Name -contains 'return') { return $response.return }
    }
}
try {
    $process = Start-Process -FilePath $plan.FilePath -ArgumentList ($quoted -join ' ') -PassThru -WindowStyle Hidden `
        -RedirectStandardOutput (Join-Path $run 'qac.stdout.log') -RedirectStandardError (Join-Path $run 'qac.stderr.log')
    $deadline = [DateTime]::UtcNow.AddSeconds(90)
    while ([DateTime]::UtcNow -lt $deadline -and -not $process.HasExited -and $null -eq $client) {
        $qacText = [string](Get-Content -LiteralPath (Join-Path $run 'qac.stderr.log') -Raw -ErrorAction SilentlyContinue)
        $childEvidence = Get-Input3dQacChildEvidence $qacText
        $candidate = [Net.Sockets.TcpClient]::new()
        try { $candidate.Connect('127.0.0.1',$port); $client = $candidate }
        catch { $candidate.Dispose(); Start-Sleep -Milliseconds 200 }
    }
    if ($null -eq $client) { throw 'QAC did not register the direct child or the QMP endpoint did not open.' }
    $stream = $client.GetStream(); $stream.ReadTimeout = 5000
    $reader = [IO.StreamReader]::new($stream)
    $writer = [IO.StreamWriter]::new($stream); $writer.AutoFlush = $true
    Add-Content -LiteralPath $qmpLog -Value $reader.ReadLine()
    $null = Send-Qmp 'qmp_capabilities'
    $identity = Send-Qmp 'query-name'
    if ($identity.name -cne $guestName) { throw 'QMP endpoint name does not match the requested guest.' }
    $qacText = [string](Get-Content -LiteralPath (Join-Path $run 'qac.stderr.log') -Raw)
    $childEvidence = Get-Input3dQacChildEvidence $qacText
    $listenerOwner = @(Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction Stop |
        Where-Object LocalAddress -eq '127.0.0.1' | Select-Object -ExpandProperty OwningProcess -Unique)
    if ($null -eq $childEvidence -or $listenerOwner.Count -ne 1 -or
        $listenerOwner[0] -ne $childEvidence.ProcessId) { throw 'QMP endpoint is not owned by the registered QAC child.' }
    $endpointVerified = $true
    $null = Send-Qmp 'query-version'
    $null = Send-Qmp 'query-pci'
    $null = Send-Qmp 'query-blockstats'
    $deadline = [DateTime]::UtcNow.AddSeconds(90)
    while ([DateTime]::UtcNow -lt $deadline -and -not $process.HasExited) {
        if (Test-Path -LiteralPath $serial) { $serialText = [string](Get-Content -LiteralPath $serial -Raw) }
        if ($serialText -match '\[KERNEL\] Entering main loop') { $boot = $true; break }
        if ($serialText -match 'Failed to locate GOP|PANIC|Kernel panic') { break }
        Start-Sleep -Milliseconds 250
    }
    $policyDenied = $serialText -match '\[NIC\] requester admission denied operation=controller-reset decision=RESTRICTED_POLICY'
    foreach ($marker in @('E1000 initialization complete','TDT updated','TX complete','DHCP.*Sending DISCOVER')) {
        if ($serialText -match $marker) { $forbiddenSoftwareMarkers += $marker }
    }
    $null = Send-Qmp 'query-pci'
    $null = Send-Qmp 'query-blockstats'
    $null = Send-Qmp 'quit'; $quit = $true
    if (-not $process.WaitForExit(30000)) { throw 'QAC did not finish after QMP quit.' }
    $qacText = [string](Get-Content -LiteralPath (Join-Path $run 'qac.stderr.log') -Raw)
    if (-not (Test-Input3dQacRelease $qacText $childEvidence $process.ExitCode)) {
        throw 'QAC child exit or reservation release was not verified.'
    }
    if ($qacText -match 'QAC warning:.*degraded') { throw 'QAC marked exclusive ownership degraded.' }
} catch {
    $failure = $_.ToString() + ' at ' + $_.ScriptStackTrace
} finally {
    if ($null -ne $writer -and $endpointVerified -and -not $quit) {
        try { $null = Send-Qmp 'quit'; $quit = $true } catch { }
    }
    if ($null -ne $process -and $quit) { $null = $process.WaitForExit(30000) }
    if ($null -ne $writer) { $writer.Dispose() }
    if ($null -ne $reader) { $reader.Dispose() }
    if ($null -ne $client) { $client.Dispose() }
    $result = [ordered]@{
        scenario=$Scenario; isoSha256=$actualHash; sourceGitCommit=$manifest.sourceGitCommit
        requesterPolicyId=$manifest.requesterPolicyId; boot=$boot; qacChild=$childEvidence
        qacExclusiveClean=($null -ne $childEvidence -and $failure -notmatch 'degraded')
        nicAdmissionDenied=$policyDenied; forbiddenSoftwareMarkers=$forbiddenSoftwareMarkers
        hardwareAbsenceProven=$false; inheritedDeviceQuiescence='UNKNOWN'
        qmpQuit=$quit; error=$failure
    }
    $result | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $run 'result.json')
    Write-Output $run
    $result
}
if ($null -ne $failure -or -not $boot -or -not $policyDenied -or $forbiddenSoftwareMarkers.Count -ne 0) {
    throw 'R17R11 guest evidence is incomplete; no qualified outcome is declared.'
}
