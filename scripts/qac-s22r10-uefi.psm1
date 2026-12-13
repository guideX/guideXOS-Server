Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Get-QacS22R10FullPath {
    param([Parameter(Mandatory)][string]$Path)
    return [IO.Path]::GetFullPath($Path).TrimEnd([IO.Path]::DirectorySeparatorChar, [IO.Path]::AltDirectorySeparatorChar)
}

function Test-QacS22R10PathWithin {
    param([Parameter(Mandatory)][string]$Path, [Parameter(Mandatory)][string]$Root)
    $fullPath = Get-QacS22R10FullPath $Path
    $fullRoot = (Get-QacS22R10FullPath $Root) + [IO.Path]::DirectorySeparatorChar
    return $fullPath.StartsWith($fullRoot, [StringComparison]::OrdinalIgnoreCase)
}

function Assert-QacS22R10NoReparsePath {
    param([Parameter(Mandatory)][string]$Path)
    $fullPath = [IO.Path]::GetFullPath($Path)
    $root = [IO.Path]::GetPathRoot($fullPath)
    $current = $root
    foreach ($part in $fullPath.Substring($root.Length).Split([char[]]@('\','/'), [StringSplitOptions]::RemoveEmptyEntries)) {
        $current = Join-Path $current $part
        if (-not (Test-Path -LiteralPath $current)) { throw "Required path does not exist: $current" }
        $item = Get-Item -LiteralPath $current -Force -ErrorAction Stop
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse point in protected S22R22 path: $current" }
    }
}

function Get-QacS22R10ArtifactIdentity {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$Path,
        [Parameter(Mandatory)][ValidateSet('file','directory')][string]$Kind
    )

    $fullPath = Get-QacS22R10FullPath $Path
    if (-not (Test-Path -LiteralPath $fullPath)) { throw "Artifact does not exist: $fullPath" }
    $rootItem = Get-Item -LiteralPath $fullPath -Force -ErrorAction Stop
    if (($Kind -eq 'file' -and $rootItem.PSIsContainer) -or ($Kind -eq 'directory' -and -not $rootItem.PSIsContainer)) {
        throw "Artifact kind mismatch for '$fullPath'. Expected $Kind."
    }

    if ($Kind -eq 'file') { $fileItems = @($rootItem) }
    else { $fileItems = @(Get-ChildItem -LiteralPath $fullPath -File -Recurse -Force -ErrorAction Stop) }
    if ($fileItems.Count -eq 0) { throw "Artifact contains no files: $fullPath" }
    foreach ($item in $fileItems) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Artifact contains a reparse point: $($item.FullName)" }
    }

    $records = New-Object 'System.Collections.Generic.List[object]'
    [int64]$totalBytes = 0
    foreach ($item in $fileItems) {
        $relative = if ($Kind -eq 'file') { [IO.Path]::GetFileName($fullPath) } else { $item.FullName.Substring($fullPath.Length).TrimStart([char[]]@('\','/')) }
        $records.Add([PSCustomObject]@{
            Path = [string]$relative.Replace('\','/')
            SizeBytes = [int64]$item.Length
            Sha256 = (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256 -ErrorAction Stop).Hash.ToLowerInvariant()
        })
        $totalBytes += [int64]$item.Length
    }
    $recordArray = $records.ToArray()
    [Array]::Sort($recordArray, [System.Comparison[object]]{
        param($left, $right)
        [StringComparer]::OrdinalIgnoreCase.Compare([string]$left.Path, [string]$right.Path)
    })
    $identityText = ($recordArray | ForEach-Object { "{0}`t{1}`t{2}" -f $_.Path, $_.SizeBytes, $_.Sha256 }) -join "`n"
    $identitySha = if ($Kind -eq 'file') { [string]$recordArray[0].Sha256 } else {
        $sha = [Security.Cryptography.SHA256]::Create()
        try { [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($identityText))).Replace('-','').ToLowerInvariant() } finally { $sha.Dispose() }
    }
    return [PSCustomObject]@{ Path=$fullPath; Kind=$Kind; FileCount=$recordArray.Count; TotalBytes=$totalBytes; Sha256=$identitySha; Files=@($recordArray) }
}

function Get-QacS22R10ValidatedManifest {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$ManifestPath,
        [switch]$PublicPreviewIsoOnly,
        [switch]$PersistentDataVolume,
        [string]$ExpectedDataImagePath,
        [string]$ExpectedDataVolumeRoot,
        [string]$ExpectedDataImageSha256,
        [string]$ExpectedWorkflow
    )

    $manifest = Test-QacUefiArtifactManifest -ManifestPath $ManifestPath
    if ($PersistentDataVolume -and -not $PublicPreviewIsoOnly) { throw 'The persistent data-volume profile requires the restricted public-preview workflow.' }
    if ($ExpectedWorkflow) { $expectedWorkflow = $ExpectedWorkflow }
    elseif ($PersistentDataVolume) { $expectedWorkflow = 's22r22-persistent-data-volume-qac' }
    elseif ($PublicPreviewIsoOnly) { $expectedWorkflow = 's22r18-public-preview-iso-only-qac' }
    else { $expectedWorkflow = 's22r10-pacman-uefi-qac' }
    if ($manifest.project -ne 'guideXOSServer' -or $manifest.selectedWorkflow -ne $expectedWorkflow) {
        throw "Manifest project or workflow does not identify the expected QAC UEFI run '$expectedWorkflow'."
    }
    if ($manifest.completionStatus -ne 'complete' -or $manifest.schemaVersion -ne 1) { throw 'Manifest is incomplete or has an unsupported schema.' }

    $esp = @($manifest.artifacts | Where-Object { $_.name -eq 'esp' })
    $iso = @($manifest.artifacts | Where-Object { $_.name -eq 'release-iso' })
    $ovmf = @($manifest.artifacts | Where-Object { $_.name -eq 'ovmf-firmware' })
    if ($PublicPreviewIsoOnly) {
        if ($esp.Count -ne 0 -or $iso.Count -ne 1 -or $ovmf.Count -ne 1 -or @($manifest.artifacts).Count -ne 2) {
            throw 'Public-preview workspace artifacts must contain exactly one shared read-only ISO and one shared read-only OVMF image.'
        }
    } elseif ($esp.Count -ne 1 -or $iso.Count -ne 1 -or $ovmf.Count -ne 1 -or @($manifest.artifacts).Count -ne 3) {
        throw 'Manifest must contain exactly one private ESP, one shared ISO, and one shared OVMF image.'
    }
    if (-not $PublicPreviewIsoOnly -and
        ($esp[0].kind -ne 'directory' -or $esp[0].access -ne 'writable' -or $esp[0].disposition -ne 'copy')) {
        throw 'The QEMU writable FAT input must be a private copied ESP directory.'
    }

    $dataVolume = $null
    if ($PersistentDataVolume) {
        if ([string]::IsNullOrWhiteSpace($ExpectedDataImagePath) -or
            [string]::IsNullOrWhiteSpace($ExpectedDataVolumeRoot) -or
            $ExpectedDataImageSha256 -notmatch '^[A-Fa-f0-9]{64}$') {
            throw 'S22R22 requires an explicit persistent test-image path and expected current SHA-256.'
        }
        $storage = $manifest.launchContract.storage
        $guestDisks = @($storage.writableGuestDisks)
        if ($guestDisks.Count -ne 1 -or $storage.guestHostFilesystemIntegrations.Count -ne 0) {
            throw 'S22R22 requires exactly one dedicated writable test disk and no host filesystem integration.'
        }
        $dataVolume = $guestDisks[0]
        $expectedDataRoot = Get-QacS22R10FullPath $ExpectedDataVolumeRoot
        $expectedDataPath = Get-QacS22R10FullPath $ExpectedDataImagePath
        $manifestDataPath = Get-QacS22R10FullPath ([string]$dataVolume.path)
        if (-not (Get-QacS22R10FullPath ([string]$storage.dataVolumeRoot)).Equals($expectedDataRoot,[StringComparison]::OrdinalIgnoreCase) -or
            -not [string]::Equals((Split-Path -Parent $manifestDataPath),$expectedDataRoot,[StringComparison]::OrdinalIgnoreCase) -or
            -not $manifestDataPath.Equals($expectedDataPath,[StringComparison]::OrdinalIgnoreCase) -or
            [string]$dataVolume.role -cne 'dedicated-persistent-test-data-volume' -or
            [string]$dataVolume.access -cne 'writable' -or
            [string]$dataVolume.qemuFormat -cne 'raw' -or
            [string]$dataVolume.stableAtaSerial -cne 'GXOS-DATA-V1' -or
            -not [bool]$dataVolume.reuseAcrossReservations -or
            [bool]$dataVolume.notBootable -ne $true -or
            [string]$dataVolume.sha256BeforeLaunch -ine $ExpectedDataImageSha256) {
            throw 'S22R22 launch contract does not match the explicit persistent test-image identity.'
        }
        if ([IO.Path]::GetExtension($manifestDataPath) -ine '.img' -or
            -not (Test-Path -LiteralPath $manifestDataPath -PathType Leaf)) {
            throw 'S22R22 persistent guest storage must be an existing regular .img file.'
        }
        Assert-QacS22R10NoReparsePath -Path $expectedDataRoot
        Assert-QacS22R10NoReparsePath -Path $manifestDataPath
        $dataIdentity = Get-QacS22R10ArtifactIdentity -Path $manifestDataPath -Kind file
        if ($dataIdentity.Sha256 -ine $ExpectedDataImageSha256.ToLowerInvariant() -or
            $dataIdentity.TotalBytes -ne [int64]$dataVolume.bytes -or
            $dataIdentity.TotalBytes -lt 64MB -or $dataIdentity.TotalBytes -gt 2048MB -or
            ($dataIdentity.TotalBytes % 512) -ne 0) {
            throw 'S22R22 persistent data-image size or current identity changed before QAC admission.'
        }
        if ([IO.Path]::IsPathRooted([string]$dataVolume.path) -eq $false) {
            throw 'S22R22 persistent data-image path must be absolute.'
        }
    }
    foreach ($readOnlyArtifact in @($iso[0],$ovmf[0])) {
        if ($readOnlyArtifact.kind -ne 'file' -or $readOnlyArtifact.access -ne 'read-only' -or $readOnlyArtifact.disposition -ne 'share') {
            throw "Artifact '$($readOnlyArtifact.name)' must remain a verified shared read-only file."
        }
        if ([string]$readOnlyArtifact.privatePath -cne [string]$readOnlyArtifact.sourcePath) {
            throw "Shared read-only artifact '$($readOnlyArtifact.name)' path differs from its verified source."
        }
    }

    $workspace = Get-QacS22R10FullPath ([string]$manifest.workspacePath)
    $outputs = Get-QacS22R10FullPath (Join-Path $workspace ([string]$manifest.outputs.directory))
    if (-not (Test-QacS22R10PathWithin -Path $outputs -Root $workspace)) { throw 'Output directory escapes the private workspace.' }
    foreach ($relative in @($manifest.outputs.serialLog,$manifest.outputs.qemuDebugLog,$manifest.outputs.qmpTranscript,$manifest.outputs.screenshots)) {
        if ([IO.Path]::IsPathRooted([string]$relative) -or [string]$relative -match '(^|[\\/])\.\.([\\/]|$)') { throw "Output path escapes the private workspace: $relative" }
        $resolved = Get-QacS22R10FullPath (Join-Path $workspace ([string]$relative).Replace('/','\'))
        if (-not (Test-QacS22R10PathWithin -Path $resolved -Root $workspace)) { throw "Output path escapes the private workspace: $relative" }
        if (-not ([string]$relative -match '\.[A-Za-z0-9]+$')) {
            if (-not (Test-Path -LiteralPath $resolved -PathType Container)) { [void][IO.Directory]::CreateDirectory($resolved) }
            if (-not (Test-Path -LiteralPath $resolved -PathType Container)) { throw "Required per-run output directory is missing: $resolved" }
        } elseif (Test-Path -LiteralPath $resolved -PathType Container) {
            throw "Manifest output file path resolves to a directory: $resolved"
        }
    }

    if (-not $PublicPreviewIsoOnly) {
        $espSource = Get-QacS22R10ArtifactIdentity -Path ([string]$esp[0].sourcePath) -Kind directory
        $espPrivate = Get-QacS22R10ArtifactIdentity -Path ([string]$esp[0].privatePath) -Kind directory
        if ($espSource.Sha256 -ne [string]$esp[0].sourceSha256 -or $espPrivate.Sha256 -ne [string]$esp[0].privateSha256 -or $espPrivate.Sha256 -ne $espSource.Sha256) {
            throw 'Canonical and private ESP identities do not match the completed manifest.'
        }
    }
    foreach ($artifact in @($iso[0],$ovmf[0])) {
        $identity = Get-QacS22R10ArtifactIdentity -Path ([string]$artifact.privatePath) -Kind file
        if ($identity.Sha256 -ne [string]$artifact.sourceSha256 -or $identity.Sha256 -ne [string]$artifact.privateSha256) {
            throw "Shared artifact '$($artifact.name)' no longer matches the staged identity."
        }
    }

    if (-not $PublicPreviewIsoOnly) {
        $bootFile = Join-Path ([string]$esp[0].privatePath) 'EFI\BOOT\BOOTX64.EFI'
        if (-not (Test-Path -LiteralPath $bootFile -PathType Leaf)) { throw 'Private workspace is missing EFI/BOOT/BOOTX64.EFI.' }
    }
    return [PSCustomObject]@{ Manifest=$manifest; Esp=$(if ($PublicPreviewIsoOnly) { $null } else { $esp[0] }); Iso=$iso[0]; Ovmf=$ovmf[0]; DataVolume=$dataVolume; Workspace=$workspace; Outputs=$outputs; PublicPreviewIsoOnly=[bool]$PublicPreviewIsoOnly; PersistentDataVolume=[bool]$PersistentDataVolume }
}

function Get-QacS22R10QmpPortCandidate {
    [CmdletBinding()]
    param([int[]]$ExcludePort = @())
    for ($attempt = 0; $attempt -lt 128; $attempt++) {
        $listener = $null
        $port = 0
        try {
            # Let Windows choose a currently bindable ephemeral loopback port.
            # This avoids ports that are in use or excluded by the host TCP stack.
            $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
            $listener.Server.ExclusiveAddressUse = $true
            $listener.Start(1)
            $port = [int]([Net.IPEndPoint]$listener.LocalEndpoint).Port
        } catch [Net.Sockets.SocketException] {
            continue
        } finally {
            if ($listener) { $listener.Stop() }
        }
        if ($port -gt 0 -and $port -ne 65253 -and $port -notin $ExcludePort) { return $port }
    }
    throw 'Could not allocate a bindable loopback QMP candidate outside excluded ports.'
}

function New-QacS22R10QacArguments {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$QemuPath, [Parameter(Mandatory)][string[]]$QemuArguments)
    $arguments = [System.Collections.Generic.List[string]]::new()
    foreach ($argument in @('run','--project','guideXOSServer','--mode','acceptance','--',[IO.Path]::GetFullPath($QemuPath))) { $arguments.Add([string]$argument) }
    foreach ($argument in $QemuArguments) { $arguments.Add([string]$argument) }
    return $arguments.ToArray()
}

function Test-QacS22R10CoordinatorOnline {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$StatusOutput, [Parameter(Mandatory)][int]$ExitCode)
    return $ExitCode -eq 0 -and $StatusOutput -match '(?m)^Coordinator: Online\s*$' -and $StatusOutput -notmatch '(?i)Recovery:\s*Required'
}

function New-QacS22R10OperatorInputException {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$Message)
    $exception = [ArgumentException]::new($Message)
    $exception.Data['QacGuestOperatorInputError'] = $true
    return $exception
}

function Test-QacS22R10OperatorInputException {
    [CmdletBinding()]
    param([Parameter(Mandatory)][System.Exception]$Exception)
    return $null -ne $Exception.Data -and $Exception.Data.Contains('QacGuestOperatorInputError') -and [bool]$Exception.Data['QacGuestOperatorInputError']
}

function Test-QacS22R10ExpectedGuestShutdownAfterInputReleaseFailure {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$FailureMessage,
        [string[]]$QmpTranscriptLines = @(),
        [string[]]$ObservedSerialLines = @()
    )

    $qmpErrorPrefix = 'QMP command failed: '
    if (-not $FailureMessage.StartsWith($qmpErrorPrefix,[StringComparison]::Ordinal)) { return $false }
    try { $qmpError = $FailureMessage.Substring($qmpErrorPrefix.Length) | ConvertFrom-Json -ErrorAction Stop } catch { return $false }
    if ([string]$qmpError.class -cne 'GenericError' -or [string]$qmpError.desc -cne 'VM not running') { return $false }

    $guestShutdownObserved = $false
    foreach ($transcriptLine in $QmpTranscriptLines) {
        try { $record = $transcriptLine | ConvertFrom-Json -ErrorAction Stop } catch { continue }
        $directionProperty = $record.PSObject.Properties['direction']
        $lineProperty = $record.PSObject.Properties['line']
        if ($null -eq $directionProperty -or $null -eq $lineProperty -or [string]$directionProperty.Value -cne 'RX') { continue }
        try { $message = [string]$lineProperty.Value | ConvertFrom-Json -ErrorAction Stop } catch { continue }
        $eventProperty = $message.PSObject.Properties['event']
        $dataProperty = $message.PSObject.Properties['data']
        if ($null -eq $eventProperty -or $null -eq $dataProperty) { continue }
        $guestProperty = $dataProperty.Value.PSObject.Properties['guest']
        $reasonProperty = $dataProperty.Value.PSObject.Properties['reason']
        if ($null -ne $guestProperty -and $null -ne $reasonProperty -and
            [string]$eventProperty.Value -ceq 'SHUTDOWN' -and [bool]$guestProperty.Value -and
            [string]$reasonProperty.Value -ceq 'guest-shutdown') {
            $guestShutdownObserved = $true
            break
        }
    }
    if (-not $guestShutdownObserved) { return $false }

    $normalDesktopShutdownMarker = '^\[SHUTDOWN\] final reason=system-shutdown exitCode=0 caller=desktop expected=1 runtime=none app=none$'
    foreach ($serialLine in $ObservedSerialLines) {
        if ([string]$serialLine -cmatch $normalDesktopShutdownMarker) { return $true }
    }
    return $false
}

function Test-QacS22R10QueuedCancellationNeeded {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$ReservationState, [Parameter(Mandatory)][bool]$CancellationRequested)
    return $CancellationRequested -and $ReservationState -in @('Waiting','Blocked')
}

function Set-QacS22R10Com2ManifestTransport {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)]$Manifest,
        [Parameter(Mandatory)][ValidateRange(49152,65535)][int]$Port
    )
    $transport = [ordered]@{
        backend = 'qemu-serial1-tcp'
        endpoint = ('127.0.0.1:{0}' -f $Port)
        guestDevice = 'COM2 / second 16550 UART'
        hostAccess = 'loopback only'
        qualifiedOperation = 'read-only GetStorageSnapshot request type 0004'
    }
    $Manifest | Add-Member -NotePropertyName 'com2Transport' -NotePropertyValue $transport -Force
    return $Manifest
}

function New-QacS22R10QemuArguments {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)]$ValidatedManifest,
        [Parameter(Mandatory)][string]$QemuPath,
        [Parameter(Mandatory)][ValidateRange(49152,65535)][int]$QmpPort,
        [AllowNull()][Nullable[int]]$Com2TcpPort = $null
    )

    if ($null -ne $Com2TcpPort -and ([int]$Com2TcpPort -lt 49152 -or [int]$Com2TcpPort -gt 65535)) {
        throw 'COM2 TCP port must be within the dynamic/private range 49152-65535.'
    }

    $manifest = $ValidatedManifest.Manifest
    $arguments = [System.Collections.Generic.List[string]]::new()
    $replace = [ordered]@{
        '{ovmfFirmware}' = [string]$ValidatedManifest.Ovmf.privatePath
        '{esp}' = $(if ($ValidatedManifest.Esp) { [string]$ValidatedManifest.Esp.privatePath } else { '' })
        '{iso}' = [string]$ValidatedManifest.Iso.privatePath
        '{dataVolume}' = $(if ($ValidatedManifest.DataVolume) { [string]$ValidatedManifest.DataVolume.path } else { '' })
        '{serialLog}' = (Get-QacS22R10FullPath (Join-Path $ValidatedManifest.Workspace ([string]$manifest.outputs.serialLog).Replace('/','\')))
        '{qemuDebugLog}' = (Get-QacS22R10FullPath (Join-Path $ValidatedManifest.Workspace ([string]$manifest.outputs.qemuDebugLog).Replace('/','\')))
        '{QAC3C3-allocated-port}' = [string]$QmpPort
        '{runId}' = [string]$manifest.runId
    }
    foreach ($templateArgument in @($manifest.launchContract.arguments)) {
        $argument = [string]$templateArgument
        foreach ($placeholder in $replace.Keys) { $argument = $argument.Replace([string]$placeholder,[string]$replace[$placeholder]) }
        if ($argument -match '\{[^}]+\}') { throw "Unresolved QEMU argument placeholder: $argument" }
        $arguments.Add($argument)
    }
    if ($null -ne $Com2TcpPort) {
        if ($ValidatedManifest.PublicPreviewIsoOnly) { throw 'The public-preview VM profile forbids guest-accessible COM2 host integration.' }
        if ([int]$Com2TcpPort -eq $QmpPort) { throw 'COM2 serial and QMP endpoints must use different loopback ports.' }
        if ([int]$Com2TcpPort -eq 65253) { throw 'The historical fixed QMP endpoint cannot be reused for COM2 serial.' }
        $arguments.Add('-serial')
        $arguments.Add(('tcp:127.0.0.1:{0},server=on,wait=off' -f [int]$Com2TcpPort))
    }
    if ($arguments -notcontains '-S') { $arguments.Add('-S') }
    $qmpArguments = @()
    for ($index = 0; $index -lt ($arguments.Count - 1); $index++) {
        if ($arguments[$index] -eq '-qmp') { $qmpArguments += $arguments[$index + 1] }
    }
    $expectedQmpArgument = 'tcp:127.0.0.1:{0},server=on,wait=off' -f $QmpPort
    if ($qmpArguments.Count -ne 1 -or $qmpArguments[0] -ne $expectedQmpArgument) { throw 'QEMU QMP argument is not bound to this run loopback candidate.' }
    if ($QmpPort -eq 65253 -or $qmpArguments[0] -match '65253') { throw 'The historical fixed QMP endpoint is forbidden.' }

    $joined = $arguments -join "`n"
    if ($ValidatedManifest.PublicPreviewIsoOnly) {
        if ($arguments -match '(?i)fat:rw:|virtio-9p|virtiofs|vhost-user|smb=|hostfwd=|(^|\s)-netdev(\s|$)|(^|\s)-nic(\s|$)|(^|\s)-virtfs(\s|$)|(^|\s)-fsdev(\s|$)') {
            throw 'Public-preview QEMU configuration contains writable storage, network exposure, or a host filesystem integration.'
        }
        $expectedDriveCount = if ($ValidatedManifest.PersistentDataVolume) { 3 } else { 2 }
        if (@($arguments | Where-Object { $_ -eq '-drive' }).Count -ne $expectedDriveCount) {
            if ($ValidatedManifest.PersistentDataVolume) {
                throw 'S22R22 QEMU configuration contains an unexpected number of block drives.'
            }
            throw 'Public-preview QEMU configuration must contain only read-only firmware and ISO drives.'
        }
        if ($ValidatedManifest.PersistentDataVolume) {
            $dataDrive = @($arguments | Where-Object { $_ -like 'if=none,id=userdata,file=*' })
            $dataDevice = @($arguments | Where-Object { $_ -ceq 'ide-hd,drive=userdata,serial=GXOS-DATA-V1' })
            $cdDevice = @($arguments | Where-Object { $_ -ceq 'ide-cd,drive=releasecdrom,bootindex=1' })
            $deviceCount = @($arguments | Where-Object { $_ -eq '-device' }).Count
            if ($dataDrive.Count -ne 1 -or
                $dataDrive[0] -cne "if=none,id=userdata,file=$($ValidatedManifest.DataVolume.path),format=raw,cache=writeback" -or
                $dataDevice.Count -ne 1 -or $cdDevice.Count -ne 1 -or $deviceCount -ne 2 -or
                $arguments -match '(?i)fat:rw:|virtio-9p|virtiofs|vhost-user|smb=|hostfwd=|(^|\s)-blockdev(\s|$)') {
                throw 'S22R22 QEMU configuration does not attach only the verified dedicated writable raw data image.'
            }
        }
        if ($joined -notmatch '(?i)-net\s+none' -or $joined -notmatch '(?i)-monitor\s+none') {
            throw 'Public-preview QEMU configuration must disable guest networking and the HMP monitor.'
        }
    } else {
        $writableFatArguments = @($arguments | Where-Object { $_ -match '(?i)fat:rw:' })
        if ($writableFatArguments.Count -ne 1 -or $writableFatArguments[0] -notlike "*fat:rw:$($ValidatedManifest.Esp.privatePath)*") {
            throw 'QEMU writable FAT argument does not select the manifest private ESP.'
        }
        if ($writableFatArguments[0].IndexOf([string]$ValidatedManifest.Esp.sourcePath,[StringComparison]::OrdinalIgnoreCase) -ge 0) {
            throw 'Canonical ESP path appears in the writable FAT argument.'
        }
    }
    if ($joined.IndexOf([string]$ValidatedManifest.Iso.privatePath,[StringComparison]::OrdinalIgnoreCase) -lt 0 -or $joined -notmatch '(?i)media=cdrom,readonly=on') {
        throw 'Expected read-only ISO selection is missing from QEMU arguments.'
    }
    if ($joined.IndexOf([string]$ValidatedManifest.Ovmf.privatePath,[StringComparison]::OrdinalIgnoreCase) -lt 0 -or $joined -notmatch '(?i)if=pflash,format=raw,readonly=on,file=') {
        throw 'Expected read-only OVMF selection is missing from QEMU arguments.'
    }
    foreach ($requiredPair in @(@('-machine','pc,accel=whpx'),@('-smp','2'),@('-m','2048M'),@('-vga','std'),@('-display','none'),@('-net','none'),@('-no-reboot'),@('-no-shutdown'),@('-monitor','none'))) {
        if (-not $arguments.Contains($requiredPair[0]) -or ($requiredPair.Count -gt 1 -and -not $arguments.Contains($requiredPair[1]))) {
            throw "Historical S22R10 QEMU configuration token is missing: $($requiredPair -join ' ')"
        }
    }
    return $arguments.ToArray()
}

function Test-QacS22R10DirectChildIdentity {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)]$ProcessRecord,
        [Parameter(Mandatory)][int]$ExpectedPid,
        [Parameter(Mandatory)][int]$ExpectedParentPid,
        [Parameter(Mandatory)][string]$ExpectedExecutable,
        [Parameter(Mandatory)][DateTimeOffset]$ExpectedStartUtc,
        [int]$StartToleranceSeconds = 3
    )
    if ([int]$ProcessRecord.ProcessId -ne $ExpectedPid -or [int]$ProcessRecord.ParentProcessId -ne $ExpectedParentPid) { return $false }
    if ([string]$ProcessRecord.ExecutablePath -ine [IO.Path]::GetFullPath($ExpectedExecutable)) { return $false }
    try {
        $creationDate = $ProcessRecord.CreationDate
        if ($creationDate -is [DateTimeOffset]) { $actualStart = $creationDate.UtcDateTime }
        elseif ($creationDate -is [DateTime]) { $actualStart = $creationDate.ToUniversalTime() }
        else { $actualStart = [Management.ManagementDateTimeConverter]::ToDateTime([string]$creationDate).ToUniversalTime() }
        $difference = [Math]::Abs(($actualStart - $ExpectedStartUtc.UtcDateTime).TotalSeconds)
        return $difference -le $StartToleranceSeconds
    } catch { return $false }
}

function Test-QacS22R10ReservationIdentity {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)]$Reservation,
        [Parameter(Mandatory)][string]$ExpectedReservationId,
        [Parameter(Mandatory)][string]$ExpectedProject,
        [Parameter(Mandatory)][string]$ExpectedMode,
        [Parameter(Mandatory)][string]$ExpectedState,
        [Parameter(Mandatory)][int]$ExpectedChildProcessId
    )
    $reportedChildPid = if ($null -ne $Reservation.processId) { [int]$Reservation.processId } else { [int]$Reservation.childProcessId }
    return ([string]$Reservation.id -ceq $ExpectedReservationId) -and
        ([string]$Reservation.project -ceq $ExpectedProject) -and
        ([string]$Reservation.mode -ceq $ExpectedMode) -and
        ([string]$Reservation.state -ceq $ExpectedState) -and
        ($reportedChildPid -eq $ExpectedChildProcessId)
}

function Test-QacS22R10ReleaseIdentity {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$ReportedReservationId,
        [Parameter(Mandatory)][int]$ReportedChildProcessId,
        [Parameter(Mandatory)][string]$ExpectedReservationId,
        [Parameter(Mandatory)][int]$ExpectedChildProcessId
    )
    return $ReportedReservationId.Equals($ExpectedReservationId, [StringComparison]::OrdinalIgnoreCase) -and
        $ReportedChildProcessId -gt 0 -and
        $ReportedChildProcessId -eq $ExpectedChildProcessId
}

function New-QacS22R10ScreendumpCommand {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$Path)
    $fullPath = Get-QacS22R10FullPath $Path
    return 'screendump "' + $fullPath.Replace('\','/') + '"'
}

function Test-QacS22R10QmpListenerOwner {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][AllowEmptyCollection()][object[]]$Connections,
        [Parameter(Mandatory)][int]$Port,
        [Parameter(Mandatory)][int]$ExpectedProcessId
    )
    $observation = Get-QacS22R10QmpListenerObservation -Connections $Connections -Port $Port -ExpectedProcessId $ExpectedProcessId
    return [bool]$observation.Owned
}

function Get-QacS22R10QmpListenerObservation {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][AllowEmptyCollection()][object[]]$Connections,
        [Parameter(Mandatory)][int]$Port,
        [Parameter(Mandatory)][int]$ExpectedProcessId,
        [AllowEmptyCollection()][object[]]$ScopedConnections = @(),
        [AllowEmptyCollection()][object[]]$UnfilteredScopedConnections = @(),
        [bool]$FallbackQueryUsed = $false,
        [string]$QueryError
    )
    $endpointRows = @($Connections | Where-Object { [int]$_.LocalPort -eq $Port })
    $scopedListeners = @($ScopedConnections | Where-Object { [string]$_.State -eq 'Listen' -and [int]$_.LocalPort -eq $Port })
    $unfilteredScopedRows = @($UnfilteredScopedConnections | Where-Object { [int]$_.LocalPort -eq $Port })
    $observedEndpoints = @($endpointRows | ForEach-Object {
        $address = [string]$_.LocalAddress
        $parsedAddress = $null
        $parsed = [Net.IPAddress]::TryParse($address, [ref]$parsedAddress)
        $addressFamily = if ($parsed) { [string]$parsedAddress.AddressFamily } else { 'Unknown' }
        $remoteAddress = if ($_.PSObject.Properties['RemoteAddress']) { [string]$_.RemoteAddress } else { '' }
        $remotePort = if ($_.PSObject.Properties['RemotePort']) { [int]$_.RemotePort } else { 0 }
        [PSCustomObject]@{
            State = if ($null -eq $_.State) { $null } else { [string]$_.State }
            LocalAddress = $address
            AddressFamily = $addressFamily
            LocalPort = [int]$_.LocalPort
            RemoteAddress = $remoteAddress
            RemotePort = $remotePort
            OwningProcess = [int]$_.OwningProcess
        }
    })
    $candidateListeners = @($endpointRows | Where-Object {
        $stateText = [string]$_.State
        $remoteAddress = if ($_.PSObject.Properties['RemoteAddress']) { [string]$_.RemoteAddress } else { '' }
        $remotePort = if ($_.PSObject.Properties['RemotePort']) { [int]$_.RemotePort } else { 0 }
        $stateText -eq 'Listen' -or ([string]::IsNullOrWhiteSpace($stateText) -and $remotePort -eq 0 -and $remoteAddress -in @('0.0.0.0','::'))
    })
    $one = if ($candidateListeners.Count -eq 1) { $candidateListeners[0] } else { $null }
    $parsedExpectedAddress = $null
    $addressParsed = $false
    $addressMatches = $false
    $addressFamily = 'Unknown'
    $ownerMatches = $false
    if ($null -ne $one) {
        $addressParsed = [Net.IPAddress]::TryParse([string]$one.LocalAddress, [ref]$parsedExpectedAddress)
        if ($addressParsed) {
            $addressFamily = [string]$parsedExpectedAddress.AddressFamily
            $addressMatches = $parsedExpectedAddress.AddressFamily -eq [Net.Sockets.AddressFamily]::InterNetwork -and $parsedExpectedAddress.Equals([Net.IPAddress]::Loopback)
        }
        $ownerMatches = [int]$one.OwningProcess -eq $ExpectedProcessId
    }
    $state = if ($endpointRows.Count -eq 0) { 'listener-absent' }
        elseif ($candidateListeners.Count -eq 0) { 'endpoint-present-nonlistener' }
        elseif ($candidateListeners.Count -gt 1) { 'listener-ambiguous' }
        elseif (-not $ownerMatches) { 'listener-wrong-owner' }
        elseif (-not $addressParsed) { 'listener-invalid-address' }
        elseif ($parsedExpectedAddress.AddressFamily -ne [Net.Sockets.AddressFamily]::InterNetwork) { 'listener-wrong-address-family' }
        elseif (-not $addressMatches) { 'listener-wrong-address' }
        elseif ([string]::IsNullOrWhiteSpace([string]$one.State)) { 'listener-state-unreported-owned-candidate' }
        else { 'listener-owned-by-child' }
    $discoveryState = if (-not $FallbackQueryUsed) { 'targeted-listen-state-and-local-port-query' }
        elseif ($unfilteredScopedRows.Count -gt 0) { 'targeted-listen-filter-empty-unfiltered-local-port-found-endpoint' }
        elseif ($endpointRows.Count -gt 0) { 'targeted-and-scoped-query-empty-broad-table-found-endpoint' }
        else { 'targeted-and-scoped-query-empty-broad-table-empty-for-port' }
    $observedEndpointRecords = @($observedEndpoints | ForEach-Object { [ordered]@{state=$_.State;localAddress=$_.LocalAddress;addressFamily=$_.AddressFamily;localPort=$_.LocalPort;remoteAddress=$_.RemoteAddress;remotePort=$_.RemotePort;owningProcessId=$_.OwningProcess} })
    $listenerOwned = $state -in @('listener-owned-by-child','listener-state-unreported-owned-candidate')
    return [PSCustomObject]@{
        Endpoint = "127.0.0.1:$Port"
        State = $state
        ListenerCount = $candidateListeners.Count
        ObservedEndpointCount = $endpointRows.Count
        Owned = $listenerOwned
        ConnectionEligible = $listenerOwned
        EndpointPresent = ($endpointRows.Count -gt 0)
        EndpointReady = ($state -eq 'listener-owned-by-child')
        ListenerStateReported = ($null -ne $one -and -not [string]::IsNullOrWhiteSpace([string]$one.State))
        ExpectedAddressFamily = 'InterNetwork'
        ObservedAddressFamily = $addressFamily
        OwnerMatches = $ownerMatches
        AddressMatches = $addressMatches
        DiscoveryState = $discoveryState
        ScopedListenerCount = $scopedListeners.Count
        UnfilteredScopedEndpointCount = $unfilteredScopedRows.Count
        QueryError = $QueryError
        ObservedEndpoints = $observedEndpointRecords
        ProcessAlive = $false
        ProcessIdentity = $null
        ProcessIdentityVerified = $false
        ActualCommandLine = $null
        Failure = $null
        DiscoveryQueryStatus = 'not-run'
        FallbackQueryUsed = $FallbackQueryUsed
    }
}

function Test-QacS22R10ContinuationAuthorization {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][bool]$QacOwnerAlive,
        [Parameter(Mandatory)][bool]$ReservationValid,
        [Parameter(Mandatory)][bool]$ListenerOwned,
        [Parameter(Mandatory)][bool]$QmpNegotiated,
        [Parameter(Mandatory)][string]$QmpStatus
    )
    return $QacOwnerAlive -and $ReservationValid -and $ListenerOwned -and $QmpNegotiated -and $QmpStatus -in @('prelaunch','paused')
}

function Stop-QacS22R10OwnedChild {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)]$Reservation,
        [Parameter(Mandatory)][string]$ExpectedReservationId,
        [Parameter(Mandatory)][string]$ExpectedProject,
        [Parameter(Mandatory)][string]$ExpectedMode,
        [Parameter(Mandatory)][int]$ExpectedParentProcessId,
        [Parameter(Mandatory)][string]$ExpectedExecutable,
        [Parameter(Mandatory)][DateTimeOffset]$ExpectedStartUtc,
        [Parameter(Mandatory)][int]$ExpectedChildProcessId,
        [int]$StartToleranceSeconds = 3,
        [ValidateRange(1,30)][int]$WaitTimeoutSeconds = 5
    )
    $processRecord = Get-CimInstance Win32_Process -Filter "ProcessId=$ExpectedChildProcessId" -ErrorAction SilentlyContinue
    if (Test-QacS22R10ReservationIdentity -Reservation $Reservation -ExpectedReservationId $ExpectedReservationId -ExpectedProject $ExpectedProject -ExpectedMode $ExpectedMode -ExpectedState 'Released' -ExpectedChildProcessId $ExpectedChildProcessId) {
        if (-not $processRecord) { return [PSCustomObject]@{AlreadyExited=$true;ProcessId=$ExpectedChildProcessId;ExitVerified=$true;ReservationAlreadyReleased=$true} }
        throw 'Refusing QEMU cleanup because QAC reports release while the registered child is still present.'
    }
    if (-not (Test-QacS22R10ReservationIdentity -Reservation $Reservation -ExpectedReservationId $ExpectedReservationId -ExpectedProject $ExpectedProject -ExpectedMode $ExpectedMode -ExpectedState 'Running' -ExpectedChildProcessId $ExpectedChildProcessId)) {
        throw 'Refusing QEMU cleanup because the exact active QAC reservation and child are not verified.'
    }
    if (-not $processRecord) { return [PSCustomObject]@{AlreadyExited=$true;ProcessId=$ExpectedChildProcessId;ExitVerified=$true} }
    if (-not (Test-QacS22R10DirectChildIdentity -ProcessRecord $processRecord -ExpectedPid $ExpectedChildProcessId -ExpectedParentPid $ExpectedParentProcessId -ExpectedExecutable $ExpectedExecutable -ExpectedStartUtc $ExpectedStartUtc -StartToleranceSeconds $StartToleranceSeconds)) {
        throw 'Refusing QEMU cleanup because the live process PID, parent, executable, or start identity does not match the registered QAC child.'
    }
    $process = [Diagnostics.Process]::GetProcessById($ExpectedChildProcessId)
    try {
        $handleStartUtc = [DateTimeOffset]::new($process.StartTime.ToUniversalTime())
        if ([Math]::Abs(($handleStartUtc - $ExpectedStartUtc).TotalSeconds) -gt $StartToleranceSeconds) {
            throw 'Refusing QEMU cleanup because the process handle start time does not match the registered child.'
        }
        if (-not $process.HasExited) { $process.Kill() }
        $exited = $process.WaitForExit($WaitTimeoutSeconds * 1000)
        if (-not $exited) { throw "The exact QAC child PID $ExpectedChildProcessId did not exit within $WaitTimeoutSeconds seconds after cleanup." }
        return [PSCustomObject]@{AlreadyExited=$false;ProcessId=$ExpectedChildProcessId;ExitVerified=$true;ExitCode=$process.ExitCode}
    } finally {
        $process.Dispose()
    }
}

function Test-QacS22R10RetryablePortCollision {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$Output,
        [Parameter(Mandatory)][bool]$ChildExitVerified,
        [Parameter(Mandatory)][bool]$ReservationReleased,
        [Parameter(Mandatory)][bool]$GuestProgressObserved
    )
    $collision = $Output -match '(?i)(address already in use|only one usage of each socket address|WSAEADDRINUSE|error\s*10048)'
    return $collision -and $ChildExitVerified -and $ReservationReleased -and -not $GuestProgressObserved
}

function Test-QacS22R10MarkerWithinDeadline {
    [CmdletBinding()]
    param([Parameter(Mandatory)][DateTimeOffset]$ObservedAtUtc, [Parameter(Mandatory)][DateTimeOffset]$DeadlineUtc)
    return $ObservedAtUtc -le $DeadlineUtc
}

function Get-QacS22R10GuestResult {
    [CmdletBinding()]
    param([Parameter(Mandatory)][AllowEmptyCollection()][string[]]$ObservedSerialLines)
    $lines = $ObservedSerialLines -join "`n"
    if ($lines -match '(?i)discovery result=NO_APPS_DIRECTORY') { return [PSCustomObject]@{ Result='FAIL'; Reason='Guest App Model rediscovery reported NO_APPS_DIRECTORY.' } }
    if ($lines -match '(?i)\[PACMAN-SMOKE\]\s+result=PASS') { return [PSCustomObject]@{ Result='PASS'; Reason='Existing PacMan guest PASS marker observed live.' } }
    if ($lines -match '(?i)\[PACMAN-SMOKE\]\s+result=FAIL') { return [PSCustomObject]@{ Result='FAIL'; Reason='Existing PacMan guest FAIL marker observed live.' } }
    return [PSCustomObject]@{ Result='INCOMPLETE'; Reason='No existing PacMan gameplay PASS/FAIL marker was observed.' }
}

function Get-QacS22R10Com2GuestResult {
    [CmdletBinding()]
    param([Parameter(Mandatory)][AllowEmptyCollection()][string[]]$ObservedSerialLines)
    $lines = $ObservedSerialLines -join "`n"
    if ($lines -notmatch '\[SYSBRIDGE\] initialized transport=uart-com2 protocol=1') {
        return [PSCustomObject]@{ Result='INCOMPLETE'; Reason='COM2 service initialization marker was not observed.' }
    }
    $requests = [regex]::Matches($lines, '(?m)^\[SYSBRIDGE\] request received type=0004 id=([0-9A-F]{8})\s*$')
    if ($requests.Count -ne 1) {
        return [PSCustomObject]@{ Result='INCOMPLETE'; Reason='Exactly one GetStorageSnapshot COM2 request was not observed.' }
    }
    $requestId = $requests[0].Groups[1].Value
    $storage = [regex]::Matches($lines, '(?m)^\[STORAGESNAP\] generation=([0-9A-F]{16}) disks=([0-9A-F]{8}) volumes=([0-9A-F]{8}) truncated=([0-9A-F]{2}).*$')
    if ($storage.Count -ne 1 -or $storage[0].Groups[1].Value -eq '0000000000000000' -or $storage[0].Groups[2].Value -eq '00000000') {
        return [PSCustomObject]@{ Result='FAIL'; Reason='The kernel storage-provider snapshot marker was absent, empty, or invalid.' }
    }
    if ($lines -notmatch '\[SYSBRIDGE\] authorized service=read_only_snapshot') {
        return [PSCustomObject]@{ Result='FAIL'; Reason='The read-only storage request was not authorized and dispatched.' }
    }
    $responses = [regex]::Matches($lines, '(?m)^\[SYSBRIDGE\] response sent id=([0-9A-F]{8}) status=([0-9A-F]{4}) result=([^\s]+)\s*$')
    $matching = @($responses | Where-Object { $_.Groups[1].Value -eq $requestId })
    if ($matching.Count -ne 1) {
        return [PSCustomObject]@{ Result='INCOMPLETE'; Reason='The COM2 request has no unique matching response-delivery marker.' }
    }
    if ($matching[0].Groups[2].Value -ne '0000' -or $matching[0].Groups[3].Value -ne 'ok') {
        return [PSCustomObject]@{ Result='FAIL'; Reason='The COM2 storage response did not report status Ok and successful UART delivery.' }
    }
    return [PSCustomObject]@{ Result='PASS'; Reason=('COM2 GetStorageSnapshot request {0} reached the kernel storage provider and returned a non-empty snapshot.' -f $requestId) }
}

function Test-QacS22R10CleanupEligible {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$ReservationState,
        [Parameter(Mandatory)][bool]$ChildWasLaunched,
        [Parameter(Mandatory)][bool]$ChildExitVerified,
        [Parameter(Mandatory)][bool]$ReservationReleaseVerified
    )
    if ($ChildWasLaunched) { return $ChildExitVerified -and $ReservationReleaseVerified -and $ReservationState -eq 'Released' }
    return $ReservationState -in @('Cancelled','Expired','Failed','Released') -and $ReservationReleaseVerified
}

function Complete-QacS22R10ProcessOutputDrain {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][Diagnostics.Process]$Process,
        [Parameter(Mandatory)][ref]$StdoutTask,
        [Parameter(Mandatory)][ref]$StderrTask,
        [ValidateRange(1,30)][int]$DrainTimeoutSeconds = 5
    )

    if (-not $Process.HasExited) { throw 'QAC output can only be drained to EOF after the process exits.' }
    $deadline = [DateTimeOffset]::UtcNow.AddSeconds($DrainTimeoutSeconds)
    $records = [System.Collections.Generic.List[object]]::new()
    while (($null -ne $StdoutTask.Value -or $null -ne $StderrTask.Value) -and [DateTimeOffset]::UtcNow -lt $deadline) {
        foreach ($streamName in @('stdout','stderr')) {
            $taskRef = if ($streamName -eq 'stdout') { $StdoutTask } else { $StderrTask }
            while ($null -ne $taskRef.Value -and $taskRef.Value.IsCompleted) {
                $line = $taskRef.Value.GetAwaiter().GetResult()
                if ($null -eq $line) {
                    $taskRef.Value = $null
                    break
                }
                [void]$records.Add([PSCustomObject]@{Stream=$streamName;Line=$line})
                if ($streamName -eq 'stdout') { $taskRef.Value = $Process.StandardOutput.ReadLineAsync() }
                else { $taskRef.Value = $Process.StandardError.ReadLineAsync() }
            }
        }
        if ($null -ne $StdoutTask.Value -or $null -ne $StderrTask.Value) { Start-Sleep -Milliseconds 10 }
    }
    if ($null -ne $StdoutTask.Value -or $null -ne $StderrTask.Value) {
        throw "Timed out after $DrainTimeoutSeconds seconds waiting for QAC CLI output streams to close."
    }
    return $records.ToArray()
}

function Get-QacS22R10QmpResponse {
    [CmdletBinding()]
    param([Parameter(Mandatory)]$Response, [Parameter(Mandatory)][int]$ExpectedId)
    $properties = @($Response.PSObject.Properties.Name)
    if ($properties -notcontains 'id') {
        if ($properties -contains 'error') { throw "Uncorrelated QMP error: $($Response.error | ConvertTo-Json -Compress -Depth 8)" }
        throw 'QMP response did not contain a command ID.'
    }
    if ([int]$Response.id -ne $ExpectedId) { throw "QMP response ID mismatch: expected $ExpectedId." }
    if ($Response.PSObject.Properties.Name -contains 'error') { throw "QMP command failed: $($Response.error | ConvertTo-Json -Compress -Depth 8)" }
    if (-not ($Response.PSObject.Properties.Name -contains 'return')) { throw 'QMP response did not contain return or error.' }
    return $Response.return
}

function Write-QacS22R10QmpRecord {
    param([Parameter(Mandatory)][string]$TranscriptPath, [Parameter(Mandatory)][string]$Direction, [Parameter(Mandatory)][string]$Line)
    $entry = [ordered]@{ timestampUtc=[DateTimeOffset]::UtcNow.ToString('O'); direction=$Direction; line=$Line }
    [IO.File]::AppendAllText($TranscriptPath, (ConvertTo-Json -InputObject $entry -Compress -Depth 8) + "`n", (New-Object Text.UTF8Encoding($false)))
}

function Read-QacS22R10QmpMessage {
    param([Parameter(Mandatory)]$Client)
    try { $line = $Client.Reader.ReadLine() } catch [IO.IOException] { throw 'QMP read timed out or failed.' }
    if ([string]::IsNullOrWhiteSpace($line)) { throw 'QMP connection closed before a response.' }
    Write-QacS22R10QmpRecord -TranscriptPath $Client.TranscriptPath -Direction 'RX' -Line $line
    try { return ($line | ConvertFrom-Json -ErrorAction Stop) } catch { throw "Malformed QMP JSON: $line" }
}

function Open-QacS22R10QmpClient {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][ValidateRange(49152,65535)][int]$Port,
        [Parameter(Mandatory)][string]$TranscriptPath,
        [int]$ConnectTimeoutMilliseconds = 5000,
        [int]$ReadTimeoutMilliseconds = 5000
    )
    if (-not (Test-Path -LiteralPath (Split-Path -Parent $TranscriptPath) -PathType Container)) { throw 'QMP transcript directory does not exist.' }
    $tcp = [Net.Sockets.TcpClient]::new()
    try {
        $connect = $tcp.ConnectAsync([Net.IPAddress]::Loopback, $Port)
        if (-not $connect.Wait($ConnectTimeoutMilliseconds)) { throw 'QMP connection timed out.' }
        if ($connect.IsFaulted) { throw $connect.Exception.GetBaseException() }
        $stream = $tcp.GetStream()
        $stream.ReadTimeout = $ReadTimeoutMilliseconds
        $stream.WriteTimeout = $ReadTimeoutMilliseconds
        $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::UTF8, $false, 4096, $true)
        $writer = [IO.StreamWriter]::new($stream, [Text.UTF8Encoding]::new($false), 4096, $true)
        $writer.NewLine = "`n"
        $writer.AutoFlush = $true
        $client = [PSCustomObject]@{ Tcp=$tcp; Stream=$stream; Reader=$reader; Writer=$writer; TranscriptPath=$TranscriptPath; NextId=1 }
        $greetingLine = $reader.ReadLine()
        if ([string]::IsNullOrWhiteSpace($greetingLine)) { throw 'QMP server closed before sending its greeting.' }
        Write-QacS22R10QmpRecord -TranscriptPath $TranscriptPath -Direction 'RX' -Line $greetingLine
        try { $greeting = $greetingLine | ConvertFrom-Json -ErrorAction Stop } catch { throw 'QMP greeting is malformed.' }
        if (-not ($greeting.PSObject.Properties.Name -contains 'QMP')) { throw 'Endpoint did not send a QMP greeting.' }
        $client | Add-Member -NotePropertyName Greeting -NotePropertyValue $greeting
        return $client
    } catch {
        $tcp.Dispose()
        throw
    }
}

function Invoke-QacS22R10Qmp {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)]$Client,
        [Parameter(Mandatory)][string]$Execute,
        [hashtable]$Arguments,
        [int]$TimeoutMilliseconds = 5000
    )
    $id = [int]$Client.NextId
    $Client.NextId = $id + 1
    $request = [ordered]@{ execute=$Execute }
    if ($null -ne $Arguments) { $request.arguments = $Arguments }
    $request.id = $id
    $json = ConvertTo-Json -InputObject $request -Compress -Depth 12
    Write-QacS22R10QmpRecord -TranscriptPath $Client.TranscriptPath -Direction 'TX' -Line $json
    $Client.Stream.ReadTimeout = $TimeoutMilliseconds
    $Client.Stream.WriteTimeout = $TimeoutMilliseconds
    $Client.Writer.WriteLine($json)
    while ($true) {
        $response = Read-QacS22R10QmpMessage -Client $Client
        if (-not ($response.PSObject.Properties.Name -contains 'id')) {
            if ($response.PSObject.Properties.Name -contains 'error') { throw "Uncorrelated QMP error: $($response.error | ConvertTo-Json -Compress -Depth 8)" }
            continue
        }
        return Get-QacS22R10QmpResponse -Response $response -ExpectedId $id
    }
}

function Initialize-QacS22R10QmpClient {
    [CmdletBinding()]
    param([Parameter(Mandatory)]$Client, [Parameter(Mandatory)][string]$ExpectedName)
    [void](Invoke-QacS22R10Qmp -Client $Client -Execute 'qmp_capabilities')
    $name = Invoke-QacS22R10Qmp -Client $Client -Execute 'query-name'
    if ([string]$name.name -cne $ExpectedName) { throw "QMP instance name mismatch: expected '$ExpectedName', received '$($name.name)'." }
    $status = Invoke-QacS22R10Qmp -Client $Client -Execute 'query-status'
    return [PSCustomObject]@{ Name=[string]$name.name; Status=[string]$status.status; Running=[bool]$status.running }
}

function Close-QacS22R10QmpClient {
    param($Client)
    if ($null -eq $Client) { return }
    try { $Client.Reader.Dispose() } catch { }
    try { $Client.Writer.Dispose() } catch { }
    try { $Client.Tcp.Dispose() } catch { }
}

Export-ModuleMember -Function Get-QacS22R10FullPath, Get-QacS22R10ArtifactIdentity, Get-QacS22R10ValidatedManifest, Get-QacS22R10QmpPortCandidate, New-QacS22R10QacArguments, Test-QacS22R10CoordinatorOnline, New-QacS22R10OperatorInputException, Test-QacS22R10OperatorInputException, Test-QacS22R10ExpectedGuestShutdownAfterInputReleaseFailure, Test-QacS22R10QueuedCancellationNeeded, Set-QacS22R10Com2ManifestTransport, New-QacS22R10QemuArguments, Test-QacS22R10DirectChildIdentity, Test-QacS22R10ReservationIdentity, Test-QacS22R10ReleaseIdentity, New-QacS22R10ScreendumpCommand, Test-QacS22R10QmpListenerOwner, Get-QacS22R10QmpListenerObservation, Test-QacS22R10ContinuationAuthorization, Stop-QacS22R10OwnedChild, Test-QacS22R10RetryablePortCollision, Test-QacS22R10MarkerWithinDeadline, Get-QacS22R10GuestResult, Get-QacS22R10Com2GuestResult, Test-QacS22R10CleanupEligible, Complete-QacS22R10ProcessOutputDrain, Open-QacS22R10QmpClient, Invoke-QacS22R10Qmp, Initialize-QacS22R10QmpClient, Close-QacS22R10QmpClient
