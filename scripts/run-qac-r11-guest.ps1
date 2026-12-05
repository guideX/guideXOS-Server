[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('NoUsb', 'EmptyXhci', 'KeyboardInput')]
    [string]$Scenario,
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^[A-Za-z0-9._-]+$')]
    [string]$RunId,
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^[0-9a-fA-F]{64}$')]
    [string]$ExpectedIsoSha256,
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^[0-9a-fA-F]{64}$')]
    [string]$KernelSha256,
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^[0-9a-fA-F]{40}$')]
    [string]$SourceCommit,
    [ValidateRange(30, 600)]
    [int]$TimeoutSeconds = 180,
    [ValidateSet('a', 'b')]
    [string]$Key = 'a',
    [string]$IsoPath = 'D:\dev\guideXOSServer_MODERN_INPUT\dist\guideXOS-ModernInput-INPUT3D-R11-QAC.iso'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repo = 'D:\dev\guideXOSServer_MODERN_INPUT'
$runRoot = Join-Path $repo 'out\input3d-r11\runs'
$runDir = Join-Path $runRoot $RunId
$qac = 'D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe'
$qemu = 'C:\Program Files\qemu\qemu-system-x86_64.exe'
$firmwareCode = 'C:\Program Files\qemu\share\edk2-x86_64-code.fd'
$firmwareVarsTemplate = 'C:\Program Files\qemu\share\edk2-i386-vars.fd'
$iso = [IO.Path]::GetFullPath($IsoPath)
if (Test-Path -LiteralPath $runDir) { throw "Run directory already exists: $runDir" }
New-Item -ItemType Directory -Path $runDir -Force | Out-Null
foreach ($path in @($qac, $qemu, $firmwareCode, $firmwareVarsTemplate, $iso)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Required file missing: $path"
    }
}
$isoHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $iso).Hash.ToLowerInvariant()
if ($isoHash -ne $ExpectedIsoSha256.ToLowerInvariant()) {
    throw "Refusing launch: ISO SHA-256 changed ($isoHash); expected $ExpectedIsoSha256."
}

$varsCopy = Join-Path $runDir 'OVMF_VARS.fd'
Copy-Item -LiteralPath $firmwareVarsTemplate -Destination $varsCopy
$qmpLog = Join-Path $runDir 'qmp.jsonl'
$serialLog = Join-Path $runDir 'serial.log'
$qemuDebugLog = Join-Path $runDir 'qemu-debug.log'
$qacStdout = Join-Path $runDir 'qac.stdout.log'
$qacStderr = Join-Path $runDir 'qac.stderr.log'
$preflightPath = Join-Path $runDir 'qac-preflight.log'
$postflightPath = Join-Path $runDir 'qac-postflight.log'
$runManifestPath = Join-Path $runDir 'run.json'

function Quote-ProcessArgument([string]$Value) {
    if ($Value -notmatch '[\s"]') { return $Value }
    return '"' + $Value.Replace('"', '\"') + '"'
}

function Write-QacCensus([string]$Destination) {
    $parts = @()
    $healthy = $true
    foreach ($command in @('status', 'list', 'queue')) {
        $result = & $qac $command 2>&1
        $exitCode = $LASTEXITCODE
        $parts += "COMMAND=qac $command"
        $parts += ($result | Out-String).TrimEnd()
        $parts += "EXIT=$exitCode"
        if ($exitCode -ne 0) { $healthy = $false }
    }
    $text = $parts -join [Environment]::NewLine
    Set-Content -LiteralPath $Destination -Value $text -Encoding UTF8
    return [PSCustomObject]@{ Text = $text; Healthy = $healthy }
}

function Invoke-QmpCommand($Writer, $Reader, [hashtable]$Payload, [string]$Label) {
    $json = $Payload | ConvertTo-Json -Depth 24 -Compress
    $Writer.WriteLine($json)
    Add-Content -LiteralPath $qmpLog -Value (([DateTime]::UtcNow.ToString('o')) + " SEND $Label $json") -Encoding UTF8
    while ($true) {
        $line = $Reader.ReadLine()
        if ($null -eq $line) { throw "QMP closed while waiting for $Label." }
        Add-Content -LiteralPath $qmpLog -Value (([DateTime]::UtcNow.ToString('o')) + " RECV $Label $line") -Encoding UTF8
        $parsed = $line | ConvertFrom-Json -ErrorAction Stop
        if ($parsed.PSObject.Properties.Name -contains 'return') { return $parsed }
        if ($parsed.PSObject.Properties.Name -contains 'error') {
            throw "QMP command $Label failed: $($parsed.error | ConvertTo-Json -Compress)"
        }
    }
}

function Get-DirectQemuChild([int]$OwnerPid) {
    try {
        return Get-CimInstance Win32_Process |
            Where-Object { $_.Name -eq 'qemu-system-x86_64.exe' -and $_.ParentProcessId -eq $OwnerPid } |
            Select-Object -First 1 ProcessId, ParentProcessId, ExecutablePath, CommandLine
    } catch { return $null }
}

function Get-SerialText {
    if (-not (Test-Path -LiteralPath $serialLog -PathType Leaf)) { return '' }
    try { return Get-Content -Raw -LiteralPath $serialLog -ErrorAction Stop }
    catch [System.IO.IOException] { return '' }
}

function Wait-ForSerialPattern([string]$Pattern, [int]$Seconds, [string]$Label) {
    $deadline = [DateTime]::UtcNow.AddSeconds($Seconds)
    while ([DateTime]::UtcNow -lt $deadline) {
        if ((Get-SerialText) -match $Pattern) { return $true }
        if ($null -ne $qacProcess) {
            $qacProcess.Refresh()
            if ($qacProcess.HasExited) { throw "QAC exited before $Label was observed." }
        }
        Start-Sleep -Milliseconds 100
    }
    return $false
}

function Send-Key([bool]$Down, [string]$KeyName, [string]$Label) {
    $payload = @{
        execute = 'input-send-event'
        arguments = @{
            events = @(@{
                type = 'key'
                data = @{
                    down = $Down
                    key = @{ type = 'qcode'; data = $KeyName }
                }
            })
        }
    }
    $null = Invoke-QmpCommand $writer $reader $payload $Label
}

$deviceArgs = @()
switch ($Scenario) {
    'NoUsb' { $machine = 'pc,usb=off' }
    'EmptyXhci' {
        $machine = 'pc,usb=off'
        $deviceArgs = @('-device', 'qemu-xhci,id=xhci')
    }
    'KeyboardInput' {
        $machine = 'pc,usb=off'
        $deviceArgs = @('-device', 'qemu-xhci,id=xhci', '-device', 'usb-kbd,bus=xhci.0,id=hostkbd')
    }
}
$qmpPortLease = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback, 0)
$qmpPortLease.Start()
$qmpPort = ([System.Net.IPEndPoint]$qmpPortLease.LocalEndpoint).Port
$qmpPortLease.Stop()

$qemuArgs = @(
    '-machine', $machine,
    '-drive', "if=pflash,format=raw,unit=0,readonly=on,file=$firmwareCode",
    '-drive', "if=pflash,format=raw,unit=1,file=$varsCopy",
    '-drive', "if=none,id=releasecdrom,file=$iso,media=cdrom,readonly=on,format=raw",
    '-device', 'ide-cd,drive=releasecdrom,bootindex=1',
    '-boot', 'order=d',
    '-m', '1024M',
    '-vga', 'std',
    '-display', 'none',
    '-monitor', 'none',
    '-qmp', "tcp:127.0.0.1:$qmpPort,server=on,wait=off",
    '-serial', "file:$serialLog",
    '-D', $qemuDebugLog,
    '-d', 'guest_errors',
    '-rtc', 'base=utc,clock=host',
    '-netdev', 'user,id=net0',
    '-device', 'e1000,netdev=net0',
    '-no-reboot'
) + $deviceArgs
$qacArgs = @('run', '--project', 'guideXOSServer', '--mode', 'acceptance', '--', $qemu) + $qemuArgs
$qemuCommandLine = '"' + $qemu + '" ' + (($qemuArgs | ForEach-Object { Quote-ProcessArgument $_ }) -join ' ')
$qacCommandLine = '"' + $qac + '" ' + (($qacArgs | ForEach-Object { Quote-ProcessArgument $_ }) -join ' ')
Set-Content -LiteralPath (Join-Path $runDir 'qemu-command.txt') -Value $qemuCommandLine -Encoding UTF8
Set-Content -LiteralPath (Join-Path $runDir 'qac-command.txt') -Value $qacCommandLine -Encoding UTF8

$state = [ordered]@{
    scenario = $Scenario
    runId = $RunId
    isoPath = $iso
    isoSha256 = $isoHash
    kernelSha256 = $KernelSha256.ToLowerInvariant()
    sourceCommit = $SourceCommit.ToLowerInvariant()
    key = $Key
    inputInjection = if ($Scenario -eq 'KeyboardInput') { 'QMP input-send-event without device/head; unconfigured default route; usb-kbd replaces the pc PS/2 keyboard' } else { $null }
    machine = $machine
    devices = $deviceArgs
    qemuArgs = $qemuArgs
    startedUtc = [DateTime]::UtcNow.ToString('o')
    endedUtc = $null
    timeoutSeconds = $TimeoutSeconds
    qmpPort = $qmpPort
    qacProcessId = $null
    qacReservationId = $null
    qemuChildPid = $null
    qemuChildParentPid = $null
    qemuCommandLineObserved = $null
    qacExitCode = $null
    qemuExitCode = $null
    qacOwnerStillRunning = $false
    preflightHealthy = $false
    postflightHealthy = $false
    bootReady = $false
    xhciRunning = $false
    noUsbControllerObserved = $false
    emptyXhciNoDeviceObserved = $false
    hidReportsStarted = $false
    qmpConnected = $false
    qmpQuitSent = $false
    qmpSchemaVerified = $false
    qmpQueryPci = $null
    qmpQueryUsb = $null
    qmpQueryUsbAvailable = $false
    qmpCommandNames = @()
    qmpInputDownAccepted = $false
    qmpInputUpAccepted = $false
    pressReportObserved = $false
    releaseReportObserved = $false
    pressReportLine = $null
    releaseReportLine = $null
    firstFailureLine = $null
    error = $null
}
$client = $null
$reader = $null
$writer = $null
$qacProcess = $null
$qmpQuitSent = $false
$keyDownSent = $false
try {
    $preflight = Write-QacCensus $preflightPath
    $state.preflightHealthy = $preflight.Healthy -and
        $preflight.Text -match 'Coordinator: Online' -and
        $preflight.Text -match 'QEMU processes:\s*0 \(0 foreign\)' -and
        $preflight.Text -match 'Managed sessions:\s*0; queued:\s*0; blocked:\s*0' -and
        $preflight.Text -match 'Reservations:\s*0' -and
        $preflight.Text -match 'Queued reservations:\s*0'
    if (-not $state.preflightHealthy) { throw "QAC is not idle and healthy; no guest was launched. See $preflightPath" }

    $encodedQacArgs = @($qacArgs | ForEach-Object { Quote-ProcessArgument $_ })
    $qacProcess = Start-Process -FilePath $qac -ArgumentList $encodedQacArgs `
        -WorkingDirectory $repo -RedirectStandardOutput $qacStdout `
        -RedirectStandardError $qacStderr -PassThru -WindowStyle Hidden
    $state.qacProcessId = $qacProcess.Id
    $connectDeadline = [DateTime]::UtcNow.AddSeconds(45)
    while ([DateTime]::UtcNow -lt $connectDeadline -and -not $qacProcess.HasExited -and $null -eq $client) {
        $child = Get-DirectQemuChild $qacProcess.Id
        if ($null -ne $child) {
            $state.qemuChildPid = [int]$child.ProcessId
            $state.qemuChildParentPid = [int]$child.ParentProcessId
            $state.qemuCommandLineObserved = $child.CommandLine
        }
        $candidate = [System.Net.Sockets.TcpClient]::new()
        try {
            $candidate.Connect('127.0.0.1', $qmpPort)
            if ($candidate.Connected) { $client = $candidate } else { $candidate.Dispose() }
        } catch {
            $candidate.Dispose()
            Start-Sleep -Milliseconds 200
        }
    }
    if ($null -eq $client) {
        $qacProcess.Refresh()
        if ($qacProcess.HasExited) { throw "QAC exited before QMP became available; exit=$($qacProcess.ExitCode)." }
        throw 'QMP did not become available; QEMU was left under QAC ownership for operator inspection.'
    }
    $state.qmpConnected = $true
    $stream = $client.GetStream()
    $stream.ReadTimeout = 5000
    $reader = [System.IO.StreamReader]::new($stream, [System.Text.UTF8Encoding]::new($false), $false, 4096, $true)
    $writer = [System.IO.StreamWriter]::new($stream, [System.Text.UTF8Encoding]::new($false), 4096, $true)
    $writer.NewLine = [Environment]::NewLine
    $writer.AutoFlush = $true
    $greeting = $reader.ReadLine()
    Add-Content -LiteralPath $qmpLog -Value (([DateTime]::UtcNow.ToString('o')) + " GREETING $greeting") -Encoding UTF8
    $null = Invoke-QmpCommand $writer $reader @{ execute = 'qmp_capabilities' } 'qmp_capabilities'

    $bootDeadline = [DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
    $bootPattern = '\[KERNEL\] Entering main loop'
    while ([DateTime]::UtcNow -lt $bootDeadline -and -not $qacProcess.HasExited) {
        $serialText = Get-SerialText
        $state.xhciRunning = $serialText -match '\[XHCI\] controller running'
        $state.hidReportsStarted = $serialText -match '\[USB-HID\] interrupt-IN reports started'
        if ($serialText -match $bootPattern -and
            ($Scenario -ne 'KeyboardInput' -or $state.hidReportsStarted)) {
            $state.bootReady = $true
            break
        }
        Start-Sleep -Milliseconds 200
        $qacProcess.Refresh()
    }
    if (-not $state.bootReady) { throw "Guest did not reach required boot markers within $TimeoutSeconds seconds." }

    $pciResponse = Invoke-QmpCommand $writer $reader @{ execute = 'query-pci' } 'query-pci'
    $state.qmpQueryPci = $pciResponse.return
    $commandResponse = Invoke-QmpCommand $writer $reader @{ execute = 'query-commands' } 'query-commands'
    $state.qmpCommandNames = @($commandResponse.return | ForEach-Object { $_.name })
    $commandEvidence = [PSCustomObject]@{
        commandNames = $state.qmpCommandNames
        queryUsbAvailable = $state.qmpCommandNames -contains 'query-usb'
    } | ConvertTo-Json -Depth 8
    Set-Content -LiteralPath (Join-Path $runDir 'qmp-command-inventory.json') -Value $commandEvidence -Encoding UTF8
    $state.qmpQueryUsbAvailable = $state.qmpCommandNames -contains 'query-usb'
    if ($state.qmpQueryUsbAvailable) {
        $usbResponse = Invoke-QmpCommand $writer $reader @{ execute = 'query-usb' } 'query-usb'
        $state.qmpQueryUsb = $usbResponse.return
    }
    $serialText = Get-SerialText
    if ($Scenario -eq 'NoUsb') {
        $state.noUsbControllerObserved = -not $state.xhciRunning -and
            $qemuArgs -notcontains 'qemu-xhci,id=xhci'
        if (-not $state.noUsbControllerObserved) {
            throw 'The no-USB scenario unexpectedly reported a running xHCI controller.'
        }
    } elseif ($Scenario -eq 'EmptyXhci') {
        $state.emptyXhciNoDeviceObserved = $state.xhciRunning -and
            ($serialText -match '\[XHCI\] enumerate: no connected port') -and
            (-not $state.hidReportsStarted)
        if (-not $state.emptyXhciNoDeviceObserved) {
            throw 'The empty xHCI scenario did not show a running controller with no connected device.'
        }
    }
    if ($Scenario -eq 'KeyboardInput') {
        $schemaResponse = Invoke-QmpCommand $writer $reader @{ execute = 'query-qmp-schema' } 'query-qmp-schema'
        $schemaEntries = @($schemaResponse.return)
        $inputSchema = @($schemaEntries | Where-Object { $_.name -eq 'input-send-event' })
        if ($inputSchema.Count -ne 1) { throw 'QMP query-qmp-schema did not expose exactly one input-send-event command.' }
        $argumentTypeName = $inputSchema[0].'arg-type'
        $argumentSchema = @($schemaEntries | Where-Object { $_.name -eq $argumentTypeName })
        if ($argumentSchema.Count -ne 1) { throw 'QMP input-send-event argument schema could not be resolved.' }
        $argumentMembers = @($argumentSchema[0].members | ForEach-Object { $_.name })
        if ($argumentMembers -notcontains 'events' -or $argumentMembers -notcontains 'device') {
            throw 'QMP input-send-event schema did not contain the expected event and optional routing fields.'
        }
        $state.qmpSchemaVerified = $true
        $schemaEvidence = [PSCustomObject]@{
            command = $inputSchema[0]
            arguments = $argumentSchema[0]
        } | ConvertTo-Json -Depth 16 -Compress
        Set-Content -LiteralPath (Join-Path $runDir 'input-send-event-schema.json') -Value $schemaEvidence -Encoding UTF8

        $usage = if ($Key -eq 'a') { '0000040000000000' } else { '0000050000000000' }
        $pressPattern = '\[USB-HID\] report=' + $usage + ' slot=\d+ ep=\d+ cc=Success bytes=8 trb=0x[0-9A-Fa-f]{16} reports=\d+ pressed=\d+ released=\d+'
        $releasePattern = '\[USB-HID\] report=0000000000000000 slot=\d+ ep=\d+ cc=Success bytes=8 trb=0x[0-9A-Fa-f]{16} reports=\d+ pressed=\d+ released=\d+'
        Send-Key $true $Key 'input-send-event-down'
        $state.qmpInputDownAccepted = $true
        $keyDownSent = $true
        $state.pressReportObserved = Wait-ForSerialPattern $pressPattern 20 'key-press report'
        if ($state.pressReportObserved) {
            $state.pressReportLine = (Select-String -LiteralPath $serialLog -Pattern $pressPattern | Select-Object -Last 1).Line
        }
        Start-Sleep -Milliseconds 300
        Send-Key $false $Key 'input-send-event-up'
        $state.qmpInputUpAccepted = $true
        $keyDownSent = $false
        $state.releaseReportObserved = Wait-ForSerialPattern $releasePattern 20 'key-release report'
        if ($state.releaseReportObserved) {
            $state.releaseReportLine = (Select-String -LiteralPath $serialLog -Pattern $releasePattern | Select-Object -Last 1).Line
        }
        if (-not $state.pressReportObserved -or -not $state.releaseReportObserved) {
            throw 'QMP key down/up was accepted, but an exact successful guest DMA report was not observed for both states.'
        }
    }

    $child = Get-DirectQemuChild $qacProcess.Id
    if ($null -ne $child) {
        $state.qemuChildPid = [int]$child.ProcessId
        $state.qemuChildParentPid = [int]$child.ParentProcessId
        $state.qemuCommandLineObserved = $child.CommandLine
    }
    $null = Invoke-QmpCommand $writer $reader @{ execute = 'quit' } 'quit'
    $state.qmpQuitSent = $true
    $qmpQuitSent = $true
    $qacProcess.Refresh()
    if (-not $qacProcess.HasExited) { $null = $qacProcess.WaitForExit(30000); $qacProcess.Refresh() }
    if ($qacProcess.HasExited) { $state.qacExitCode = [int]$qacProcess.ExitCode; $state.qemuExitCode = [int]$qacProcess.ExitCode }
} catch {
    $state.error = $_.Exception.Message
} finally {
    if ($keyDownSent -and $null -ne $writer -and $null -ne $reader) {
        try { Send-Key $false $Key 'input-send-event-up-finally' } catch { }
    }
    if ($null -ne $writer -and -not $qmpQuitSent) {
        try {
            $null = Invoke-QmpCommand $writer $reader @{ execute = 'quit' } 'quit-finally'
            $qmpQuitSent = $true
            $state.qmpQuitSent = $true
        } catch { Add-Content -LiteralPath $qmpLog -Value (([DateTime]::UtcNow.ToString('o')) + " QMP_QUIT_ERROR $($_.Exception.Message)") -Encoding UTF8 }
    }
    if ($null -ne $qacProcess -and $qmpQuitSent) {
        $qacProcess.Refresh()
        if (-not $qacProcess.HasExited) {
            $null = $qacProcess.WaitForExit(30000)
            $qacProcess.Refresh()
        }
        if ($qacProcess.HasExited) {
            $state.qacExitCode = [int]$qacProcess.ExitCode
            $state.qemuExitCode = [int]$qacProcess.ExitCode
        }
    }
    if ($null -ne $writer) { $writer.Dispose() }
    if ($null -ne $reader) { $reader.Dispose() }
    if ($null -ne $client) { $client.Dispose() }
    if ($null -ne $qacProcess) {
        $qacProcess.Refresh()
        if ($qacProcess.HasExited) { $state.qacExitCode = [int]$qacProcess.ExitCode; $state.qemuExitCode = [int]$qacProcess.ExitCode }
    }
    $qacErrorText = ''
    if (Test-Path -LiteralPath $qacStderr -PathType Leaf) { try { $qacErrorText = Get-Content -Raw -LiteralPath $qacStderr } catch { } }
    if ($qacErrorText -match 'id=([A-Za-z0-9-]+)') { $state.qacReservationId = $Matches[1] }
    if ($qacErrorText -match 'QAC QEMU exited:.*exitCode=(\d+)') { $state.qemuExitCode = [int]$Matches[1] }
    if ($null -ne $state.qacProcessId) {
        $ownerProcess = Get-CimInstance Win32_Process -Filter "ProcessId=$($state.qacProcessId)" -ErrorAction SilentlyContinue
        $state.qacOwnerStillRunning = $null -ne $ownerProcess
    }
    try {
        $postflight = Write-QacCensus $postflightPath
        $state.postflightHealthy = $postflight.Healthy -and
            $postflight.Text -match 'Coordinator: Online' -and
            $postflight.Text -match 'QEMU processes:\s*0 \(0 foreign\)' -and
            $postflight.Text -match 'Managed sessions:\s*0; queued:\s*0; blocked:\s*0' -and
            $postflight.Text -match 'Reservations:\s*0' -and
            $postflight.Text -match 'Queued reservations:\s*0'
    } catch { $state.error = if ($state.error) { $state.error } else { "QAC postflight census failed: $($_.Exception.Message)" } }
    if (Test-Path -LiteralPath $serialLog -PathType Leaf) {
        $failure = Select-String -LiteralPath $serialLog -Pattern '\[(XHCI|USB-HID)\].*(blocked|timeout|failed|invalid|refusing)' -CaseSensitive:$false | Select-Object -First 1
        if ($null -ne $failure) { $state.firstFailureLine = $failure.Line }
    }
    $state.endedUtc = [DateTime]::UtcNow.ToString('o')
    $state | ConvertTo-Json -Depth 16 | Set-Content -LiteralPath $runManifestPath -Encoding UTF8
}

if ($state.error) { throw "$($state.error) See $runDir" }
if ($state.qacOwnerStillRunning) { throw "QAC owner remains live. See $runDir" }
if (-not $state.postflightHealthy) { throw "QAC postflight is not clean. See $postflightPath" }
if ($state.qemuExitCode -ne 0) { throw "QAC reported QEMU exit code '$($state.qemuExitCode)'. See $runDir" }
if ($Scenario -eq 'KeyboardInput' -and (-not $state.pressReportObserved -or -not $state.releaseReportObserved)) {
    throw "Guest press/release reports were not both observed. See $runDir"
}
Write-Output "RUN_DIR=$runDir"
Write-Output "SCENARIO=$Scenario"
Write-Output "QAC_EXIT=$($state.qacExitCode)"
Write-Output "QAC_OWNER_STILL_RUNNING=$($state.qacOwnerStillRunning)"
Write-Output "QEMU_EXIT=$($state.qemuExitCode)"
Write-Output "QEMU_CHILD_PID=$($state.qemuChildPid)"
Write-Output "QAC_RESERVATION=$($state.qacReservationId)"
Write-Output "BOOT_READY=$($state.bootReady)"
Write-Output "XHCI_RUNNING=$($state.xhciRunning)"
Write-Output "HID_REPORTS_STARTED=$($state.hidReportsStarted)"
Write-Output "PRESS_REPORT=$($state.pressReportObserved)"
Write-Output "RELEASE_REPORT=$($state.releaseReportObserved)"
Write-Output "FIRST_FAILURE=$($state.firstFailureLine)"
Write-Output "MANIFEST=$runManifestPath"
