[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidateSet('Boot1','Boot2','InputProbe','R6InputProbe')]
    [string]$Scenario,
    [Parameter(Mandatory)]
    [string]$IsoSha256,
    [string]$IsoPath
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'input3d-qac-policy.ps1')
$root = Split-Path -Parent $PSScriptRoot
$qac = 'D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe'
$qemu = 'C:\Program Files\qemu\qemu-system-x86_64.exe'
$firmware = 'C:\Program Files\qemu\share\edk2-x86_64-code.fd'
$vars = 'C:\Program Files\qemu\share\edk2-i386-vars.fd'
$iso = Join-Path $root 'dist\guideXOS-ModernInput-INPUT3D-R17R9-FirmwareResources-QAC.iso'
if ($IsoPath) { $iso = (Resolve-Path -LiteralPath $IsoPath).Path }
$actualIsoSha256 = (Get-FileHash $iso -Algorithm SHA256).Hash
if ($actualIsoSha256 -ne $IsoSha256) { throw 'ISO hash mismatch' }
if (-not (Test-Input3dGuestSafety -IsoSha256 $actualIsoSha256)) {
    throw 'R17R9 safety refusal: authenticated image initializes E1000 RX/TX DMA and transmits during boot; R17R10 forbids live NIC DMA tests'
}
$run = Join-Path $root ("out\input3d-r17r10\runs\" + $Scenario + '-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $run | Out-Null
function Get-Census([string]$File) {
    $lines = @()
    foreach ($command in 'status','list','queue') {
        $output = & $qac $command 2>&1
        $code = $LASTEXITCODE
        $lines += "COMMAND=$command EXIT=$code"
        $lines += $output | Out-String
        if ($code -ne 0) { $lines | Set-Content $File; throw 'QAC census failed' }
    }
    $lines | Set-Content $File
    return ($lines -join "`n")
}
function Send-Qmp([string]$Command, $Arguments=$null) {
    $request=@{execute=$Command}
    if ($null -ne $Arguments) { $request.arguments=$Arguments }
    $writer.WriteLine(($request | ConvertTo-Json -Depth 6 -Compress))
    Add-Content $qmpLog ("UTC={0:o} SEND {1}" -f [DateTime]::UtcNow, $Command)
    while ($true) {
        $line = $reader.ReadLine()
        if ($null -eq $line) { throw 'QMP closed' }
        Add-Content $qmpLog ("UTC={0:o} {1}" -f [DateTime]::UtcNow, $line)
        $response = $line | ConvertFrom-Json
        if ($response.PSObject.Properties.Name -contains 'error') { throw $line }
        if ($response.PSObject.Properties.Name -contains 'return') {
            if ($Command -eq 'query-name') { return $response.return }
            return
        }
    }
}
Copy-Item $vars (Join-Path $run 'vars.fd')
$listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0)
$listener.Start()
$port = $listener.LocalEndpoint.Port
$listener.Stop()
$guestName = 'gxos-r17r10-' + [guid]::NewGuid().ToString('N')
$serial = Join-Path $run 'serial.log'
$qmpLog = Join-Path $run 'qmp.log'
$machine = 'q35'
$arguments = @('-machine',$machine,'-m','1024M','-drive',"if=pflash,format=raw,unit=0,readonly=on,file=$firmware",
    '-drive',"if=pflash,format=raw,unit=1,file=$run\vars.fd",
    '-drive',"if=none,id=cd,file=$iso,media=cdrom,readonly=on,format=raw",
    '-device','ide-cd,drive=cd,bootindex=1','-device','intel-iommu',
    '-device','qemu-xhci,id=xhci','-display','none','-monitor','none',
    '-qmp',"tcp:127.0.0.1:$port,server=on,wait=off",'-serial',"file:$serial",'-no-reboot')
$arguments += @('-name', $guestName)
$readCensus = {
    param($command)
    $output = & $qac $command 2>&1
    $code = $LASTEXITCODE
    $output | Out-String | Add-Content (Join-Path $run 'preflight.log')
    [PSCustomObject]@{ ExitCode = $code; Text = ($output | Out-String) }
}
$plan = New-Input3dQacPlan -QacPath $qac -QemuPath $qemu -GuestArguments $arguments -ReadCensus $readCensus
$all = $plan.Arguments
$all | ConvertTo-Json | Set-Content (Join-Path $run 'arguments.json')
$quoted = $all | ForEach-Object { '"' + $_.Replace('"','\"') + '"' }
$process = $null; $client = $null; $reader = $null; $writer = $null; $childEvidence = $null
$boot = $false; $blocked = $false; $quit = $false; $endpointVerified = $false; $failure = $null; $serialText = ''
try {
    $process = Start-Process $plan.FilePath -ArgumentList ($quoted -join ' ') -PassThru -WindowStyle Hidden `
        -RedirectStandardOutput (Join-Path $run 'qac.stdout.log') -RedirectStandardError (Join-Path $run 'qac.stderr.log')
    $qmpDeadline = $null
    while (-not $process.HasExited -and $null -eq $client) {
        $childLog = Join-Path $run 'qac.stderr.log'
        $childEvidence = Get-Input3dQacChildEvidence ([string](Get-Content $childLog -Raw -ErrorAction SilentlyContinue))
        if ($null -ne $childEvidence -and $null -eq $qmpDeadline) {
            $qmpDeadline = [DateTime]::UtcNow.AddSeconds(60)
        }
        $candidate = [Net.Sockets.TcpClient]::new()
        try { $candidate.Connect('127.0.0.1',$port); $client = $candidate }
        catch { $candidate.Dispose(); Start-Sleep -Milliseconds 200 }
        if ($null -ne $qmpDeadline -and [DateTime]::UtcNow -ge $qmpDeadline -and $null -eq $client) {
            throw 'QMP unavailable after QAC registered the direct QEMU child'
        }
    }
    if ($null -eq $client) { throw 'QAC admission or guest launch ended before QMP became available' }
    $stream = $client.GetStream(); $stream.ReadTimeout = 5000
    $reader = [IO.StreamReader]::new($stream)
    $writer = [IO.StreamWriter]::new($stream); $writer.AutoFlush = $true
    Add-Content $qmpLog $reader.ReadLine()
    Send-Qmp 'qmp_capabilities'
    $identity = Send-Qmp 'query-name'
    if ($identity.name -ne $guestName) { throw 'QMP endpoint identity mismatch' }
    $childLog = Join-Path $run 'qac.stderr.log'
    $childEvidence = Get-Input3dQacChildEvidence ([string](Get-Content $childLog -Raw))
    $listenerOwner = @(Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction Stop |
        Where-Object LocalAddress -eq '127.0.0.1' | Select-Object -ExpandProperty OwningProcess -Unique)
    if ($null -eq $childEvidence -or $listenerOwner.Count -ne 1 -or $listenerOwner[0] -ne $childEvidence.ProcessId) {
        throw 'QMP listener is not the QAC registered child'
    }
    $endpointVerified = $true
    Send-Qmp 'query-version'
    Send-Qmp 'query-pci'
    Send-Qmp 'query-blockstats'
    $nextSample = [DateTime]::UtcNow
    $deadline = [DateTime]::UtcNow.AddSeconds(45)
    $seenMarkers = @{}
    while ([DateTime]::UtcNow -lt $deadline -and -not $process.HasExited) {
        if ([DateTime]::UtcNow -ge $nextSample) {
            $nextSample = [DateTime]::UtcNow.AddSeconds(1)
            $log = [string](Get-Content $childLog -Raw -ErrorAction SilentlyContinue)
            $child = Get-Input3dQacChildEvidence $log
            if ($null -ne $child) {
                $stamp = [DateTime]::UtcNow.ToString('o')
                $proc = Get-CimInstance Win32_Process -Filter "ProcessId=$($child.ProcessId)" -ErrorAction SilentlyContinue |
                    Select-Object ProcessId,ParentProcessId,ExecutablePath,CommandLine,CreationDate
                $inspect = & $qac inspect $child.Reservation 2>&1 | Out-String
                $list = & $qac list 2>&1 | Out-String
                [ordered]@{utc=$stamp; reservation=$child.Reservation; process=$proc; qacOwnerPid=$process.Id; inspect=$inspect; list=$list} |
                    ConvertTo-Json -Depth 6 -Compress | Add-Content (Join-Path $run 'ownership-samples.jsonl')
            }
        }
        $serialText = ''
        if (Test-Path $serial) { $serialText = [string](Get-Content $serial -Raw) }
        foreach ($marker in 'BEGIN pass=00','END pass=00','BEGIN pass=01','END pass=01') {
            if (-not $seenMarkers.ContainsKey($marker) -and $serialText -match [regex]::Escape("[VTD-R17R1] $marker")) {
                $seenMarkers[$marker] = $true
                Add-Content (Join-Path $run 'guest-markers.log') ("UTC={0:o} observed {1}" -f [DateTime]::UtcNow, $marker)
            }
        }
        if ($serialText -match 'Failed to locate GOP') { break }
        if ($serialText -match '\[KERNEL\] Entering main loop') { $boot = $true; break }
        Start-Sleep -Milliseconds 250
    }
    if ($boot -and $Scenario -like '*InputProbe') {
        Send-Qmp 'send-key' @{keys=@(@{type='qcode';data='a'}); 'hold-time'=100}
        $deadline=[DateTime]::UtcNow.AddSeconds(8)
        while ([DateTime]::UtcNow -lt $deadline) {
            $serialText=[string](Get-Content $serial -Raw)
            if ($serialText -match '\[INPUT-R12\] desktop=DELIVERED source=PS2_KEYBOARD') { break }
            Start-Sleep -Milliseconds 200
        }
    }
    $blocked = $serialText -match '\[XHCI\] DMA blocked:'
    Send-Qmp 'query-version'
    Send-Qmp 'query-pci'
    Send-Qmp 'query-blockstats'
    Send-Qmp 'quit'; $quit = $true
    if (-not $process.WaitForExit(30000)) { throw 'QAC did not finish after QMP quit' }
    if (-not (Test-Input3dQacRelease ([string](Get-Content $childLog -Raw)) $childEvidence $process.ExitCode)) {
        throw 'QAC child exit or reservation release was not verified'
    }
    if ([string](Get-Content $childLog -Raw) -match 'QAC warning:.*degraded') {
        throw 'QAC reported degraded exclusivity during the reservation'
    }
} catch { $failure = $_.ToString() + ' at ' + $_.ScriptStackTrace }
finally {
    if ($null -ne $writer -and $endpointVerified -and -not $quit) {
        try { Send-Qmp 'quit'; $quit = $true } catch { }
    }
    if ($null -ne $process -and $quit) { $null = $process.WaitForExit(30000) }
    if ($null -ne $writer) { $writer.Dispose() }
    if ($null -ne $reader) { $reader.Dispose() }
    if ($null -ne $client) { $client.Dispose() }
    try { $null = Get-Census (Join-Path $run 'postflight.log') } catch { $failure = $_.Exception.Message }
    $qacLogPath=Join-Path $run 'qac.stderr.log'
    $qacText=if (Test-Path $qacLogPath) { [string](Get-Content $qacLogPath -Raw) } else { '' }
    $exclusiveClean=($null -ne $childEvidence -and $qacText -notmatch 'QAC warning:.*degraded')
    $result = @{scenario=$Scenario; boot=$boot; dmaBlocked=$blocked; desktopInput=($serialText -match '\[INPUT-R12\] desktop=DELIVERED source=PS2_KEYBOARD'); firmwareCollected=($serialText -match '\[PCI-RESOURCE\] records='); handoffAccepted=($serialText -match 'handoff accepted records='); ahciObserved=($serialText -match 'MMIO=RETIRED'); qmpQuit=$quit; qacExclusiveClean=$exclusiveClean; error=$failure
        qacExited=($null -ne $process -and $process.HasExited); isoSha256=$IsoSha256}
    $result | ConvertTo-Json | Set-Content (Join-Path $run 'result.json')
    Write-Output "$run"
    $result
}
if ($failure -or -not $boot) { throw 'Guest qualification incomplete' }
