[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidateSet('ControlledEdu','Baseline','Ram')]
    [string]$Scenario,
    [Parameter(Mandatory)]
    [string]$IsoSha256
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'input3d-qac-policy.ps1')
$root = Split-Path -Parent $PSScriptRoot
$qac = 'D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe'
$qemu = 'C:\Program Files\qemu\qemu-system-x86_64.exe'
$firmware = 'C:\Program Files\qemu\share\edk2-x86_64-code.fd'
$vars = 'C:\Program Files\qemu\share\edk2-i386-vars.fd'
$iso = if ($Scenario -eq 'Ram') {
    Join-Path $root 'dist\guideXOS-ModernInput-INPUT3D-R17R2-Handoff-QAC.iso'
} else {
    Join-Path $root 'dist\guideXOS-ModernInput-INPUT3D-R17R1-VTd-Controlled-QAC.iso'
}
if ((Get-FileHash $iso -Algorithm SHA256).Hash -ne $IsoSha256) { throw 'ISO hash mismatch' }
$run = Join-Path $root ("out\input3d-r17r2\runs\" + $Scenario + '-' + [guid]::NewGuid().ToString('N'))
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
function Send-Qmp([string]$Command) {
    $writer.WriteLine((@{execute=$Command} | ConvertTo-Json -Compress))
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
$guestName = 'gxos-r17r2-' + [guid]::NewGuid().ToString('N')
$serial = Join-Path $run 'serial.log'
$qmpLog = Join-Path $run 'qmp.log'
$machine = 'q35,usb=off'
$arguments = @('-machine',$machine,'-drive',"if=pflash,format=raw,unit=0,readonly=on,file=$firmware",
    '-drive',"if=pflash,format=raw,unit=1,file=$run\vars.fd",
    '-drive',"if=none,id=cd,file=$iso,media=cdrom,readonly=on,format=raw",
    '-device','ide-cd,drive=cd,bootindex=1','-boot','order=d','-m','1024M',
    '-nodefaults','-vga','std','-display','none','-monitor','none','-qmp',"tcp:127.0.0.1:$port,server=on,wait=off",
    '-serial',"file:$serial",'-no-reboot')
if ($Scenario -in 'ControlledEdu','Ram') {
    $arguments += @('-device','intel-iommu','-device','edu,id=edu0,addr=04.0')
} else {
    $arguments = @($arguments | Where-Object { $_ -ne '-nodefaults' })
    $arguments += @('-device','qemu-xhci,id=xhci','-device','intel-iommu')
}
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
    $deadline = [DateTime]::UtcNow.AddSeconds(60)
    while ([DateTime]::UtcNow -lt $deadline -and -not $process.HasExited -and $null -eq $client) {
        $candidate = [Net.Sockets.TcpClient]::new()
        try { $candidate.Connect('127.0.0.1',$port); $client = $candidate }
        catch { $candidate.Dispose(); Start-Sleep -Milliseconds 200 }
    }
    if ($null -eq $client) { throw 'QMP unavailable' }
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
    Send-Qmp 'query-pci'
    Send-Qmp 'query-blockstats'
    $deadline = [DateTime]::UtcNow.AddSeconds(180)
    $seenMarkers = @{}
    while ([DateTime]::UtcNow -lt $deadline -and -not $process.HasExited) {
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
        $blocked = $serialText -match '\[XHCI\] DMA blocked:'
    if ($Scenario -eq 'Ram' -and ($serialText -notmatch '\[R17R2\] Qualification storage drivers skipped' -or
        $serialText -notmatch '\[R17R2\] Persistent mount skipped')) { throw 'RAM qualification markers missing' }
    Send-Qmp 'query-pci'
    Send-Qmp 'query-blockstats'
    Send-Qmp 'quit'; $quit = $true
    if (-not $process.WaitForExit(30000)) { throw 'QAC did not finish after QMP quit' }
    if (-not (Test-Input3dQacRelease ([string](Get-Content $childLog -Raw)) $childEvidence $process.ExitCode)) {
        throw 'QAC child exit or reservation release was not verified'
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
    $result = @{scenario=$Scenario; boot=$boot; dmaBlocked=$blocked; qmpQuit=$quit; error=$failure
        qacExited=($null -ne $process -and $process.HasExited); isoSha256=$IsoSha256}
    $result | ConvertTo-Json | Set-Content (Join-Path $run 'result.json')
    Write-Output "$run"
    $result
}
if ($failure -or -not $boot) { throw 'Guest qualification incomplete' }

