[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('NoUsb', 'EmptyXhci', 'KeyboardInput', 'PanelLifecycle')]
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
    [string]$IsoPath = 'D:\dev\guideXOSServer_MODERN_INPUT\dist\guideXOS-ModernInput-INPUT3D-R13-PhysicalQualification.iso'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repo = 'D:\dev\guideXOSServer_MODERN_INPUT'
$runRoot = Join-Path $repo 'out\input3d-r13\runs'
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
$initialScreenshot = Join-Path $runDir 'desktop-initial.png'
$finalScreenshot = Join-Path $runDir 'desktop-final.png'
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

function Get-SerialMatchCount([string]$Pattern) {
    if (-not (Test-Path -LiteralPath $serialLog -PathType Leaf)) { return 0 }
    try { return @(Select-String -LiteralPath $serialLog -Pattern $Pattern).Count }
    catch [System.IO.IOException] { return 0 }
}

function Wait-ForNewSerialPattern([string]$Pattern, [int]$PreviousCount,
                                  [int]$Seconds, [string]$Label) {
    $deadline = [DateTime]::UtcNow.AddSeconds($Seconds)
    while ([DateTime]::UtcNow -lt $deadline) {
        $matches = @(Select-String -LiteralPath $serialLog -Pattern $Pattern)
        if ($matches.Count -gt $PreviousCount) { return $matches[-1].Line }
        if ($null -ne $qacProcess) {
            $qacProcess.Refresh()
            if ($qacProcess.HasExited) { throw "QAC exited before $Label was observed." }
        }
        Start-Sleep -Milliseconds 100
    }
    return $null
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

function Send-MouseDelta([int]$Dx, [int]$Dy, [string]$Label) {
    $events = @()
    if ($Dx -ne 0) { $events += @{ type = 'rel'; data = @{ axis = 'x'; value = $Dx } } }
    if ($Dy -ne 0) { $events += @{ type = 'rel'; data = @{ axis = 'y'; value = $Dy } } }
    if ($events.Count -eq 0) { return }
    $null = Invoke-QmpCommand $writer $reader @{
        execute = 'input-send-event'
        arguments = @{ events = $events }
    } $Label
}

function Send-MouseButton([bool]$Down, [string]$Button, [string]$Label) {
    $null = Invoke-QmpCommand $writer $reader @{
        execute = 'input-send-event'
        arguments = @{
            events = @(@{
                type = 'btn'
                data = @{ button = $Button; down = $Down }
            })
        }
    } $Label
}

function Toggle-Input3dPanel([string]$Label) {
    $held = @()
    try {
        foreach ($keyName in @('ctrl', 'alt', 'f11')) {
            Send-Key $true $keyName "$Label-$keyName-down"
            $held += $keyName
        }
    } finally {
        for ($index = $held.Count - 1; $index -ge 0; --$index) {
            try { Send-Key $false $held[$index] "$Label-$($held[$index])-up" } catch { }
        }
    }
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
    'PanelLifecycle' { $machine = 'pc,usb=off' }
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
    inputInjection = if ($Scenario -eq 'KeyboardInput') { 'QMP input-send-event; usb-kbd id=hostkbd attached to qemu-xhci id=xhci bus xhci.0; successful DMA report confirms xHCI receipt' } else { $null }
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
    ps2InputObserved = $false
    ps2ArbitratedObserved = $false
    panelHidden = $false
    panelMoved = $false
    panelReopened = $false
    legacyMouseObserved = $false
    keyboardAfterHideObserved = $false
    settingsAccessedWhileHidden = $false
    settingsScreenshotPath = $null
    usbDownTransitions = 0
    usbUpTransitions = 0
    usbDownConsumed = 0
    usbUpConsumed = 0
    usbDesktopDown = 0
    usbDesktopUp = 0
    focusedWindowId = 0
    repeatedReportDeduplicated = $false
    shiftReportObserved = $false
    shiftADownObserved = $false
    shiftAUpObserved = $false
    shiftReleaseObserved = $false
    initialScreenshotPath = $null
    finalScreenshotPath = $null
    screenshotError = $null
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
$activeKeyName = $null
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
    $targetPattern = '\[INPUT-R12\] focused target=Notepad ready=1 window=0x(?!0{8})[0-9A-Fa-f]{8}'
    if ($serialText -match $targetPattern) {
        $targetLine = (Select-String -LiteralPath $serialLog -Pattern $targetPattern |
            Select-Object -Last 1).Line
        if ($targetLine -match 'window=0x([0-9A-Fa-f]{8})') {
            $state.focusedWindowId = [Convert]::ToUInt32($Matches[1], 16)
        }
    }
    if ($Scenario -eq 'KeyboardInput' -and $state.focusedWindowId -eq 0) {
        throw 'The existing Notepad acceptance target did not obtain compositor focus.'
    }
    if ($state.qmpCommandNames -contains 'screendump') {
        try {
            $null = Invoke-QmpCommand $writer $reader @{
                execute = 'screendump'
                arguments = @{ filename = $initialScreenshot; format = 'png' }
            } 'screendump-initial'
            if (Test-Path -LiteralPath $initialScreenshot -PathType Leaf) {
                $state.initialScreenshotPath = $initialScreenshot
            }
        } catch { $state.screenshotError = $_.Exception.Message }
    }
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
    if ($Scenario -eq 'NoUsb' -or $Scenario -eq 'EmptyXhci') {
        Send-Key $true 'a' 'ps2-baseline-a-down'
        Start-Sleep -Milliseconds 300
        Send-Key $false 'a' 'ps2-baseline-a-up'
        $ps2Pattern = '\[INPUT3D-LEGACY\] keyboard source=PS2 action=DOWN key=0x00000061'
        $state.ps2InputObserved = Wait-ForSerialPattern $ps2Pattern 10 'active PS/2 keyboard input'
        if (-not $state.ps2InputObserved) {
            throw 'The QMP PS/2 baseline key did not reach the existing active desktop input path.'
        }
        if ($Scenario -eq 'EmptyXhci') {
            $serialText = Get-SerialText
            if ($serialText -match '\[INPUT-R12\] source=USB_HID_KEYBOARD') {
                throw 'Empty xHCI scenario produced a phantom USB keyboard transition.'
            }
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
        if ($argumentMembers -notcontains 'events') {
            throw 'QMP input-send-event schema did not contain the required events argument.'
        }
        $state.qmpSchemaVerified = $true
        $schemaEvidence = [PSCustomObject]@{
            command = $inputSchema[0]
            arguments = $argumentSchema[0]
        } | ConvertTo-Json -Depth 16 -Compress
        Set-Content -LiteralPath (Join-Path $runDir 'input-send-event-schema.json') -Value $schemaEvidence -Encoding UTF8

        foreach ($testKey in @('a', 'b')) {
            $usageByte = if ($testKey -eq 'a') { '04' } else { '05' }
            $reportUsage = if ($testKey -eq 'a') { '0000040000000000' } else { '0000050000000000' }
            $logical = if ($testKey -eq 'a') { '00000061' } else { '00000062' }
            $textByte = if ($testKey -eq 'a') { '61' } else { '62' }
            $pressPattern = '\[USB-HID\] report=' + $reportUsage + '0{112} slot=\d+ ep=\d+ cc=Success bytes=8 trb=0x[0-9A-Fa-f]{16} reports=\d+ pressed=\d+ released=\d+'
            $releasePattern = '\[USB-HID\] report=0{128} slot=\d+ ep=\d+ cc=Success bytes=8 trb=0x[0-9A-Fa-f]{16} reports=\d+ pressed=\d+ released=\d+'
            $publishedDown = '\[INPUT-R12\] source=USB_HID_KEYBOARD device=0x[0-9A-Fa-f]{8} usage=0x' + $usageByte + ' logical=0x' + $logical + ' action=DOWN modifiers=0x00 text=0x' + $textByte + ' queue=PUBLISHED'
            $publishedUp = '\[INPUT-R12\] source=USB_HID_KEYBOARD device=0x[0-9A-Fa-f]{8} usage=0x' + $usageByte + ' logical=0x' + $logical + ' action=UP modifiers=0x00 text=0x00 queue=PUBLISHED'
            $consumedDown = '\[INPUT-R12\] queue=CONSUMED source=USB_HID_KEYBOARD usage=0x' + $usageByte + ' logical=0x' + $logical + ' modifiers=0x00 text=0x' + $textByte + ' action=DOWN'
            $consumedUp = '\[INPUT-R12\] queue=CONSUMED source=USB_HID_KEYBOARD usage=0x' + $usageByte + ' logical=0x' + $logical + ' modifiers=0x00 text=0x00 action=UP'
            $desktopDown = '\[INPUT-R12\] desktop=DELIVERED source=USB_HID_KEYBOARD window=0x(?!00000000)[0-9A-Fa-f]{8} usage=0x' + $usageByte + ' logical=0x' + $logical + ' action=DOWN'
            $desktopUp = '\[INPUT-R12\] desktop=DELIVERED source=USB_HID_KEYBOARD window=0x(?!00000000)[0-9A-Fa-f]{8} usage=0x' + $usageByte + ' logical=0x' + $logical + ' action=UP'
            $pressLineCount = Get-SerialMatchCount $pressPattern
            Send-Key $true $testKey "input-send-event-$testKey-down"
            $state.qmpInputDownAccepted = $true
            $keyDownSent = $true
            $activeKeyName = $testKey
            $pressLine = Wait-ForNewSerialPattern $pressPattern $pressLineCount 20 "$testKey key-press report"
            if ($null -eq $pressLine) { throw "No successful xHCI DMA press report observed for $testKey." }
            $state.pressReportObserved = $true
            if ($testKey -eq 'a') {
                $state.pressReportLine = $pressLine
            }
            if (-not (Wait-ForSerialPattern $publishedDown 10 "$testKey USB key-down publication") -or
                -not (Wait-ForSerialPattern $consumedDown 10 "$testKey common queue consumption") -or
                -not (Wait-ForSerialPattern $desktopDown 10 "$testKey focused desktop key-down")) {
                throw "The USB $testKey key-down did not reach the focused desktop consumer."
            }
            Start-Sleep -Milliseconds 300
            if (@(Select-String -LiteralPath $serialLog -Pattern $publishedDown).Count -ne 1) {
                throw "Repeated USB reports generated multiple $testKey key-down transitions."
            }
            $state.repeatedReportDeduplicated = $true

            $releaseLineCount = Get-SerialMatchCount $releasePattern
            Send-Key $false $testKey "input-send-event-$testKey-up"
            $state.qmpInputUpAccepted = $true
            $keyDownSent = $false
            $activeKeyName = $null
            $releaseLine = Wait-ForNewSerialPattern $releasePattern $releaseLineCount 20 "$testKey key-release report"
            if ($null -eq $releaseLine) { throw "No successful xHCI DMA release report observed for $testKey." }
            $state.releaseReportObserved = $true
            if ($testKey -eq 'a') { $state.releaseReportLine = $releaseLine }
            if (-not (Wait-ForSerialPattern $publishedUp 10 "$testKey USB key-up publication") -or
                -not (Wait-ForSerialPattern $consumedUp 10 "$testKey common queue release consumption") -or
                -not (Wait-ForSerialPattern $desktopUp 10 "$testKey focused desktop key-up")) {
                throw "The USB $testKey key-up did not reach the focused desktop consumer."
            }
            $state.usbDownTransitions++
            $state.usbUpTransitions++
            $state.usbDownConsumed++
            $state.usbUpConsumed++
            $state.usbDesktopDown++
            $state.usbDesktopUp++
        }

        Send-Key $true 'shift' 'input-send-event-shift-down'
        $keyDownSent = $true
        $activeKeyName = 'shift'
        Start-Sleep -Milliseconds 150
        $shiftPressCount = Get-SerialMatchCount '\[USB-HID\] report=0200040000000000'
        Send-Key $true 'a' 'input-send-event-shift-a-down'
        $activeKeyName = 'a'
        $shiftPressPattern = '\[USB-HID\] report=0200040000000000' + '0{112} slot=\d+ ep=\d+ cc=Success bytes=8 trb=0x[0-9A-Fa-f]{16} reports=\d+ pressed=\d+ released=\d+'
        if ($null -eq (Wait-ForNewSerialPattern $shiftPressPattern $shiftPressCount 20 'Shift+A xHCI report')) {
            throw 'Shift+A was accepted by QMP but the matching xHCI report was not observed.'
        }
        $shiftDownPattern = '\[INPUT-R12\] source=USB_HID_KEYBOARD device=0x[0-9A-Fa-f]{8} usage=0x04 logical=0x00000061 action=DOWN modifiers=0x02 text=0x41 queue=PUBLISHED'
        $shiftConsumedDown = '\[INPUT-R12\] queue=CONSUMED source=USB_HID_KEYBOARD usage=0x04 logical=0x00000061 modifiers=0x02 text=0x41 action=DOWN'
        $shiftDesktopDown = '\[INPUT-R12\] desktop=DELIVERED source=USB_HID_KEYBOARD window=0x(?!00000000)[0-9A-Fa-f]{8} usage=0x04 logical=0x00000061 action=DOWN'
        if (-not (Wait-ForSerialPattern $shiftDownPattern 10 'Shift+A decoded transition') -or
            -not (Wait-ForSerialPattern $shiftConsumedDown 10 'Shift+A common queue consumption') -or
            -not (Wait-ForSerialPattern $shiftDesktopDown 10 'Shift+A focused desktop delivery')) {
            throw 'Shift+A did not decode to a physical A key with uppercase text and Shift modifier.'
        }
        $state.shiftReportObserved = $true
        $state.shiftADownObserved = $true
        Start-Sleep -Milliseconds 200
        $shiftAReleaseCount = Get-SerialMatchCount '\[USB-HID\] report=0200000000000000'
        Send-Key $false 'a' 'input-send-event-shift-a-up'
        $activeKeyName = 'shift'
        $shiftAReleasePattern = '\[USB-HID\] report=0200000000000000' + '0{112} slot=\d+ ep=\d+ cc=Success bytes=8 trb=0x[0-9A-Fa-f]{16} reports=\d+ pressed=\d+ released=\d+'
        if ($null -eq (Wait-ForNewSerialPattern $shiftAReleasePattern $shiftAReleaseCount 20 'Shift+A explicit A release report')) {
            throw 'Shift+A A-up report was not observed.'
        }
        $shiftUpPattern = '\[INPUT-R12\] source=USB_HID_KEYBOARD device=0x[0-9A-Fa-f]{8} usage=0x04 logical=0x00000061 action=UP modifiers=0x02 text=0x00 queue=PUBLISHED'
        $shiftConsumedUp = '\[INPUT-R12\] queue=CONSUMED source=USB_HID_KEYBOARD usage=0x04 logical=0x00000061 modifiers=0x02 text=0x00 action=UP'
        $shiftDesktopUp = '\[INPUT-R12\] desktop=DELIVERED source=USB_HID_KEYBOARD window=0x(?!00000000)[0-9A-Fa-f]{8} usage=0x04 logical=0x00000061 action=UP'
        if (-not (Wait-ForSerialPattern $shiftUpPattern 10 'Shift+A A-up transition') -or
            -not (Wait-ForSerialPattern $shiftConsumedUp 10 'Shift+A A-up queue consumption') -or
            -not (Wait-ForSerialPattern $shiftDesktopUp 10 'Shift+A focused desktop release')) {
            throw 'Shift+A did not publish an A key-up while Shift remained held.'
        }
        $state.shiftAUpObserved = $true
        $shiftOnlyReleasePattern = '\[USB-HID\] report=0{128} slot=\d+ ep=\d+ cc=Success bytes=8 trb=0x[0-9A-Fa-f]{16} reports=\d+ pressed=\d+ released=\d+'
        $shiftOnlyReleaseCount = Get-SerialMatchCount $shiftOnlyReleasePattern
        Send-Key $false 'shift' 'input-send-event-shift-up'
        $keyDownSent = $false
        $activeKeyName = $null
        $state.shiftReleaseObserved = $null -ne (Wait-ForNewSerialPattern `
            $shiftOnlyReleasePattern $shiftOnlyReleaseCount 20 'explicit Shift release report')
        if (-not $state.shiftReleaseObserved) { throw 'The explicit Shift release report was not observed.' }
        $shiftModifierUp = '\[INPUT-R12\] source=USB_HID_KEYBOARD device=0x[0-9A-Fa-f]{8} usage=0xE1 logical=0x00000010 action=UP modifiers=0x00 text=0x00 queue=PUBLISHED'
        if (-not (Wait-ForSerialPattern $shiftModifierUp 10 'Shift modifier release transition')) {
            throw 'The Shift modifier release did not reach the common queue.'
        }
        $state.ps2ArbitratedObserved = Wait-ForSerialPattern `
            '\[INPUT-R12\] source=PS2_KEYBOARD logical=0x00000061 action=DOWN route=ARBITRATED' `
            3 'PS/2 source attribution'
        try {
            $null = Invoke-QmpCommand $writer $reader @{
                execute = 'screendump'
                arguments = @{ filename = $finalScreenshot; format = 'png' }
            } 'screendump-final'
            if (Test-Path -LiteralPath $finalScreenshot -PathType Leaf) {
                $state.finalScreenshotPath = $finalScreenshot
            }
        } catch { $state.screenshotError = $_.Exception.Message }
    }

    if ($Scenario -eq 'PanelLifecycle') {
        # QEMU's PS/2 mouse starts at the framebuffer center (1280x800 here).
        # Move into the title bar and drag it while the diagnostic overlay is
        # visible, then test legacy input and desktop access while hidden.
        Send-MouseDelta 260 -380 'panel-drag-to-titlebar'
        Start-Sleep -Milliseconds 250
        Send-MouseButton $true 'left' 'panel-drag-left-down'
        Send-MouseDelta 80 80 'panel-drag-move'
        Send-MouseButton $false 'left' 'panel-drag-left-up'
        $state.panelMoved = Wait-ForSerialPattern '\[INPUT3D-PANEL\] moved x=0x' 5 'diagnostic panel move'
        if (-not $state.panelMoved) { throw 'The diagnostic panel title bar did not move.' }
        $null = Invoke-QmpCommand $writer $reader @{
            execute = 'screendump'
            arguments = @{ filename = (Join-Path $runDir 'desktop-panel-moved.png'); format = 'png' }
        } 'screendump-panel-moved'

        Toggle-Input3dPanel 'panel-hide'
        $state.panelHidden = Wait-ForSerialPattern '\[INPUT3D-PANEL\] visible=0' 5 'diagnostic panel hide'
        if (-not $state.panelHidden) { throw 'Ctrl+Alt+F11 did not hide the diagnostic panel.' }

        Send-Key $true 'a' 'hidden-panel-ps2-a-down'
        Start-Sleep -Milliseconds 200
        Send-Key $false 'a' 'hidden-panel-ps2-a-up'
        $state.keyboardAfterHideObserved = Wait-ForSerialPattern `
            '\[INPUT3D-LEGACY\] keyboard source=PS2 action=DOWN key=0x00000061' `
            5 'legacy keyboard delivery while diagnostics are hidden'
        if (-not $state.keyboardAfterHideObserved) {
            throw 'Legacy keyboard delivery stopped while the panel was hidden.'
        }

        # After the drag, the pointer is near (980,100). Move to the taskbar's
        # Start button, then the Settings row in its right-hand system list.
        $mouseLineCount = Get-SerialMatchCount '\[INPUT3D-LEGACY\] mouse source=PS/2'
        Send-MouseDelta -940 680 'legacy-mouse-to-start-button'
        Start-Sleep -Milliseconds 250
        Send-MouseButton $true 'left' 'start-button-left-down'
        Send-MouseButton $false 'left' 'start-button-left-up'
        Start-Sleep -Milliseconds 300
        Send-MouseDelta 260 -66 'start-menu-settings-row'
        Start-Sleep -Milliseconds 200
        Send-MouseButton $true 'left' 'settings-row-left-down'
        Send-MouseButton $false 'left' 'settings-row-left-up'
        $state.legacyMouseObserved = $null -ne (Wait-ForNewSerialPattern `
            '\[INPUT3D-LEGACY\] mouse source=PS/2' $mouseLineCount 5 'legacy PS/2 mouse delivery')
        if (-not $state.legacyMouseObserved) { throw 'No legacy PS/2 mouse delivery was observed.' }
        $state.settingsAccessedWhileHidden = Wait-ForSerialPattern `
            '\[INPUT3D-DESKTOP\] control-panel visible=1' 5 'Settings access with diagnostics hidden'
        if (-not $state.settingsAccessedWhileHidden) {
            throw 'The Settings control panel did not open while diagnostics were hidden.'
        }
        $settingsScreenshot = Join-Path $runDir 'desktop-settings-hidden.png'
        $null = Invoke-QmpCommand $writer $reader @{
            execute = 'screendump'
            arguments = @{ filename = $settingsScreenshot; format = 'png' }
        } 'screendump-settings-hidden'
        if (Test-Path -LiteralPath $settingsScreenshot -PathType Leaf) {
            $state.settingsScreenshotPath = $settingsScreenshot
        }

        Toggle-Input3dPanel 'panel-reopen'
        $state.panelReopened = Wait-ForSerialPattern '\[INPUT3D-PANEL\] visible=1' 5 'diagnostic panel reopen'
        if (-not $state.panelReopened) { throw 'Ctrl+Alt+F11 did not reopen the diagnostic panel.' }
        Start-Sleep -Milliseconds 300
        $finalScreenshot = Join-Path $runDir 'desktop-panel-reopened.png'
        $null = Invoke-QmpCommand $writer $reader @{
            execute = 'screendump'
            arguments = @{ filename = $finalScreenshot; format = 'png' }
        } 'screendump-panel-reopened'
        if (Test-Path -LiteralPath $finalScreenshot -PathType Leaf) {
            $state.finalScreenshotPath = $finalScreenshot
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
        try { Send-Key $false $activeKeyName 'input-send-event-up-finally' } catch { }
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
        $ownReservationReleased = $null -ne $state.qacReservationId -and
            $postflight.Text -notmatch [regex]::Escape($state.qacReservationId)
        $state.postflightHealthy = $postflight.Healthy -and
            $postflight.Text -match 'Coordinator: Online' -and
            $postflight.Text -match 'QEMU processes:\s*\d+ \(0 foreign\)' -and
            $ownReservationReleased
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
if ($Scenario -eq 'KeyboardInput' -and
    (-not $state.pressReportObserved -or -not $state.releaseReportObserved -or
     -not $state.repeatedReportDeduplicated -or $state.usbDownTransitions -ne 2 -or
     $state.usbUpTransitions -ne 2 -or $state.usbDownConsumed -ne 2 -or
     $state.usbUpConsumed -ne 2 -or $state.usbDesktopDown -ne 2 -or
     $state.usbDesktopUp -ne 2 -or -not $state.shiftReportObserved -or
     -not $state.shiftADownObserved -or -not $state.shiftAUpObserved -or
     -not $state.shiftReleaseObserved)) {
    throw "USB A/B/Shift event delivery evidence is incomplete. See $runDir"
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
Write-Output "USB_TRANSITIONS=down:$($state.usbDownTransitions),up:$($state.usbUpTransitions)"
Write-Output "USB_QUEUE_CONSUMED=down:$($state.usbDownConsumed),up:$($state.usbUpConsumed)"
Write-Output "USB_DESKTOP_DELIVERED=down:$($state.usbDesktopDown),up:$($state.usbDesktopUp)"
Write-Output "FOCUSED_WINDOW_ID=0x$('{0:X8}' -f $state.focusedWindowId)"
Write-Output "REPEAT_DEDUPLICATED=$($state.repeatedReportDeduplicated)"
Write-Output "SHIFT_A=$($state.shiftADownObserved),UP=$($state.shiftAUpObserved),SHIFT_RELEASE=$($state.shiftReleaseObserved)"
Write-Output "PS2_INPUT=$($state.ps2InputObserved),PS2_ARBITRATED=$($state.ps2ArbitratedObserved)"
Write-Output "INITIAL_SCREENSHOT=$($state.initialScreenshotPath)"
Write-Output "FINAL_SCREENSHOT=$($state.finalScreenshotPath)"
Write-Output "FIRST_FAILURE=$($state.firstFailureLine)"
Write-Output "MANIFEST=$runManifestPath"
