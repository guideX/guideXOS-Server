param(
    [switch]$Build,
    [int]$TimeoutSeconds = 300,
    [ValidateSet("Deterministic", "PublicPilot", "All")]
    [string]$ScenarioGroup = "Deterministic",
    [switch]$IncludePublicPilot,
    [string]$CandidateBundlePath,
    [string]$CandidateRotationId,
    [switch]$CandidateReviewed,
    [string[]]$ScenarioFilter,
    [switch]$ReuseActiveBuild,
    [string]$ArtifactPath,
    [string]$BootloaderPath,
    [switch]$DisableSecureEntropy,
    [switch]$GuestDnsQualification,
    [switch]$Navhttps17Qualification,
    [switch]$Navhttps29Qualification,
    [switch]$Navhttps19NameConstraintsQualification
)

if ($Navhttps29Qualification) {
    $Navhttps17Qualification = $true
    if ($ScenarioFilter -and $ScenarioFilter.Count -gt 0 -and
        @($ScenarioFilter | Where-Object { $_ -ne 'production_validated' }).Count -gt 0) {
        throw 'NAVHTTPS29 guest qualification requires the controlled production_validated scenario.'
    }
    $ScenarioFilter = @('production_validated')
}

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$LogDir = Join-Path $Root "logs"
. (Join-Path $Root "scripts\process_environment.ps1")
Normalize-ProcessEnvironment
. (Join-Path $Root "scripts\qemu-secure-rng-args.ps1")
. (Join-Path $Root "scripts\navigator_smoke_repo_hygiene.ps1")
. (Join-Path $Root "scripts\navigator_https_qualification_contract.ps1")

$requiredHttpsCaseNames = @(
    'policy_validated',
    'policy_validated_redirect',
    'policy_validated_wrong_host',
    'policy_validated_downgrade'
)
$httpsQualificationRequested =
    ($ScenarioFilter -contains 'production_validated') -or
    (($ScenarioFilter.Count -eq 0) -and ($ScenarioGroup -ne 'PublicPilot'))
$navhttps19GuestScenarioNames = @(
    'production_navhttps19_original_violation',
    'production_navhttps19_unsupported_uri'
)
if ($Navhttps17Qualification) {
    $navhttps17AllowedScenarioNames = @('production_validated')
    if ($Navhttps19NameConstraintsQualification) {
        $navhttps17AllowedScenarioNames = $navhttps19GuestScenarioNames
    } elseif ($ScenarioFilter -contains 'production_name_constraints_allowed') {
        $navhttps17AllowedScenarioNames += 'production_name_constraints_allowed'
    }
    if ($ScenarioFilter -and $ScenarioFilter.Count -gt 0 -and
        @($ScenarioFilter | Where-Object { $navhttps17AllowedScenarioNames -notcontains $_ }).Count -gt 0) {
        throw 'NAVHTTPS17 clock-lease qualification supports the validated HTTPS control or the explicitly listed NAVHTTPS19 controlled certificate fixtures.'
    }
    if (-not $ScenarioFilter -or $ScenarioFilter.Count -eq 0) {
        $ScenarioFilter = if ($Navhttps19NameConstraintsQualification) {
            $navhttps19GuestScenarioNames
        } else {
            @('production_validated')
        }
    }
}
if ($Navhttps19NameConstraintsQualification) {
    if (-not $ScenarioFilter -or $ScenarioFilter.Count -eq 0) {
        $ScenarioFilter = $navhttps19GuestScenarioNames
    } elseif (@($ScenarioFilter | Where-Object { $navhttps19GuestScenarioNames -notcontains $_ }).Count -gt 0) {
        throw 'NAVHTTPS19 guest qualification accepts only production_navhttps19_original_violation and production_navhttps19_unsupported_uri.'
    }
} elseif ($ScenarioFilter -and @($ScenarioFilter | Where-Object { $navhttps19GuestScenarioNames -contains $_ }).Count -gt 0) {
    throw 'Use -Navhttps19NameConstraintsQualification for the original-host NAVHTTPS19 guest scenarios.'
}

function Write-NavigatorHttpsQualificationBlocked {
    param([Parameter(Mandatory = $true)][string]$Reason)

    $safeReason = ($Reason -replace '[\r\n]+', ' ' -replace '"', "'").Trim()
    $outcome = Get-NavigatorHttpsQualificationOutcome `
        -Attempted $true `
        -Output '' `
        -RequiredCaseNames $requiredHttpsCaseNames `
        -AssertionsPassed $false `
        -BlockedReason $safeReason
    Write-Host ("[NAVIGATOR-HTTPS-QUALIFICATION] outcome={0} required_executed={1} passed={2} failed={3} blocked={4} skipped={5} reason=`"{6}`"" -f `
        $outcome.Outcome, $outcome.Executed, $outcome.Passed, $outcome.Failed,
        $outcome.Blocked, $outcome.Skipped, $outcome.Reason)
    if ($GuestDnsQualification) {
        Write-Host '[NAVIGATOR-GUEST-DNS] test_a_outcome=BLOCKED required_executed=0 passed=0 failed=0 blocked=1'
        Write-Host '[NAVIGATOR-GUEST-DNS] test_b_outcome=BLOCKED required_executed=0 passed=0 failed=0 blocked=1'
    }
}

$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$downloadsState = Save-NavigatorSmokeDirectoryState -LiteralPath (Join-Path $Root "downloads")
$currentHead = (& git -C $Root rev-parse HEAD).Trim()
$buildId = "$stamp-$([Guid]::NewGuid().ToString('N').Substring(0, 8))"
if ($ReuseActiveBuild) {
    if ([string]::IsNullOrWhiteSpace($ArtifactPath)) {
        # Legacy ESP reuse remains selectable so it can fail with an actionable
        # prerequisite message instead of silently booting an unknown image.
        $artifactRoot = Join-Path $Root "ESP"
        $esp = $artifactRoot
    } else {
        $artifactCandidate = if ([System.IO.Path]::IsPathRooted($ArtifactPath)) {
            $ArtifactPath
        } else {
            Join-Path $Root $ArtifactPath
        }
        $artifactRoot = [System.IO.Path]::GetFullPath($artifactCandidate)
        if ([System.IO.Path]::GetFileName($artifactRoot) -eq 'ESP') {
            $esp = $artifactRoot
            $artifactRoot = Split-Path -Parent $artifactRoot
        } else {
            $esp = Join-Path $artifactRoot 'ESP'
        }
    }
} else {
    if ([string]::IsNullOrWhiteSpace($ArtifactPath)) {
        $artifactRoot = Join-Path $Root "out\navigator-https-qualification\$buildId"
    } else {
        $artifactBaseCandidate = if ([System.IO.Path]::IsPathRooted($ArtifactPath)) {
            $ArtifactPath
        } else {
            Join-Path $Root $ArtifactPath
        }
        $artifactBase = [System.IO.Path]::GetFullPath($artifactBaseCandidate)
        $artifactRoot = Join-Path $artifactBase $buildId
    }
    $esp = Join-Path $artifactRoot 'ESP'
}
$guardResult = & python -B (Join-Path $Root 'tools\build_output_guard.py') $artifactRoot
if ($LASTEXITCODE -ne 0 -or $guardResult -ne 'BUILD_OUTPUT_PATHS_OK') {
    throw "Navigator smoke artifact path failed repository validation: $artifactRoot"
}
$wallpaperPackDir = Join-Path $artifactRoot 'wallpaper-pack'
$kernelImage = Join-Path $esp 'kernel.elf'
$ramdiskImage = Join-Path $esp 'ramdisk.img'
$bootloader = Join-Path $esp 'EFI\BOOT\BOOTX64.EFI'
$qualificationManifestPath = Join-Path $artifactRoot 'navigator-https-qualification.json'
if (-not [string]::IsNullOrWhiteSpace($ArtifactPath) -and -not $ReuseActiveBuild) {
    $LogDir = Join-Path $artifactRoot 'logs'
}
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null

function Invoke-KernelBuildForSmoke {
    $make = $null
    foreach ($candidate in @('mingw32-make', 'gmake', 'make')) {
        $command = Get-Command $candidate -ErrorAction SilentlyContinue
        if ($command) {
            if ($candidate -ne 'make' -or (& $command.Source --version 2>&1 | Select-Object -First 1) -match 'GNU Make') {
                $make = $command.Source
                break
            }
        }
    }
    if (-not $make) { throw 'Navigator HTTPS smoke build blocked: GNU make for the AMD64 kernel is unavailable.' }

    New-Item -ItemType Directory -Force -Path $artifactRoot | Out-Null
    $kernelBuildOutput = Join-Path $artifactRoot 'kernel-build'
    $pathGuard = Join-Path $Root 'tools\build_output_guard.py'
    $guardResult = & python -B $pathGuard --build $kernelBuildOutput
    if ($LASTEXITCODE -ne 0 -or $guardResult -ne 'BUILD_OUTPUT_PATHS_OK') {
        throw "Navigator smoke build output failed repository path validation: $kernelBuildOutput"
    }
    $kernelBuildOutputForMake = $kernelBuildOutput.Replace('\', '/')
    $kernelBuildLog = Join-Path $artifactRoot 'kernel-build.log'
    $flags = '-DGXOS_NAVIGATOR_HTTP_SMOKE_ACTIVE -DGXOS_NAVIGATOR_TLS_CAPABILITY_CONTRACT_NEGATIVE_TEST_ACTIVE -DGXOS_KERNEL_TEXT_WRITE_GUARD'
    if ($GuestDnsQualification) { $flags += ' -DGXOS_NAVIGATOR_GUEST_DNS_QUALIFICATION_ACTIVE' }
    if ($Navhttps17Qualification) {
        $flags += ' -DGXOS_NAVHTTPS13_GUEST_QUALIFICATION_ACTIVE -DGXOS_NAVHTTPS15_GUEST_QUALIFICATION_ACTIVE -DGXOS_NAVHTTPS16_GUEST_QUALIFICATION_ACTIVE -DGXOS_NAVHTTPS17_GUEST_QUALIFICATION_ACTIVE'
    }
    if ($Navhttps29Qualification) {
        $flags += ' -DGXOS_NAVHTTPS29_GUEST_QUALIFICATION_ACTIVE'
    }
    if ($Navhttps19NameConstraintsQualification) {
        $flags += ' -DGXOS_NAVHTTPS19_GUEST_QUALIFICATION_ACTIVE'
    }
    if ($navhttps24CandidateScenarioSelected) {
        $flags += ' -DGXOS_NAVIGATOR_NAVHTTPS24_G5_CANDIDATE_QUALIFICATION_ACTIVE'
    }
    $oldBuildErrorActionPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        $makeArguments = @('-C', (Join-Path $Root 'kernel'), 'ARCH=amd64', "BUILD_DIR=$kernelBuildOutputForMake", "EXTRA_CFLAGS=$flags")
        if ($env:OS -eq 'Windows_NT') { $makeArguments += 'SHELL=cmd.exe' }
        & $make @makeArguments *> $kernelBuildLog
        $buildCode = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $oldBuildErrorActionPreference
    }
    Get-Content -LiteralPath $kernelBuildLog -ErrorAction SilentlyContinue | ForEach-Object { Write-Host $_ }
    if ($buildCode -ne 0) { throw "Navigator HTTPS smoke kernel build failed with exit code $buildCode. See $kernelBuildLog" }

    $builtKernel = Join-Path $artifactRoot 'kernel-build\bin\kernel.elf'
    if (-not (Test-Path -LiteralPath $builtKernel -PathType Leaf)) {
        throw "Navigator HTTPS smoke kernel build did not produce the expected isolated artifact: $builtKernel"
    }
    $bootloaderCandidate = if ([string]::IsNullOrWhiteSpace($BootloaderPath)) {
        Join-Path $Root 'ESP\EFI\BOOT\BOOTX64.EFI'
    } elseif ([System.IO.Path]::IsPathRooted($BootloaderPath)) {
        $BootloaderPath
    } else {
        Join-Path $Root $BootloaderPath
    }
    if (-not (Test-Path -LiteralPath $bootloaderCandidate -PathType Leaf)) {
        throw "Navigator HTTPS smoke build blocked: AMD64 UEFI loader is missing at $bootloaderCandidate."
    }
    $bootloaderSource = (Resolve-Path -LiteralPath $bootloaderCandidate).Path

    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $bootloader) | Out-Null
    Copy-Item -LiteralPath $bootloaderSource -Destination $bootloader
    Copy-Item -LiteralPath $builtKernel -Destination $kernelImage
    $bootloaderFile = Get-Item -LiteralPath $bootloader
    $bootloaderHash = (Get-FileHash -LiteralPath $bootloader -Algorithm SHA256).Hash.ToLowerInvariant()
    Write-Host ("[NAVIGATOR-STAGED-BOOTLOADER] path={0} bytes={1} sha256={2}" -f $bootloaderFile.FullName, $bootloaderFile.Length, $bootloaderHash)
    Write-Host "[NAVIGATOR-HTTPS-BUILD] id=$buildId kernel_build_dir=$kernelBuildOutput kernel=$kernelImage"
}

function Find-Qemu {
    $qemu = Get-Command "qemu-system-x86_64" -ErrorAction SilentlyContinue
    if ($qemu) { return $qemu.Source }
    foreach ($candidate in @(
        "C:\Program Files\qemu\qemu-system-x86_64.exe",
        "C:\Program Files (x86)\qemu\qemu-system-x86_64.exe",
        "$env:LOCALAPPDATA\Programs\qemu\qemu-system-x86_64.exe"
    )) {
        if (Test-Path $candidate) { return $candidate }
    }
    return $null
}

function Find-QacCli {
    $configured = [Environment]::GetEnvironmentVariable('GUIDEXOS_QAC_CLI', 'Process')
    if (-not [string]::IsNullOrWhiteSpace($configured)) {
        if (Test-Path -LiteralPath $configured -PathType Leaf) { return $configured }
        throw "GUIDEXOS_QAC_CLI does not name a file: $configured"
    }
    $qac = Get-Command 'qac.exe' -ErrorAction SilentlyContinue
    if ($qac) { return $qac.Source }
    $siblingCli = Join-Path $Root '..\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe'
    if (Test-Path -LiteralPath $siblingCli -PathType Leaf) { return (Resolve-Path -LiteralPath $siblingCli).Path }
    return $null
}

$qemu = Find-Qemu
if (-not $qemu) {
    if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason 'QEMU environment blocker: qemu-system-x86_64 was not found.' }
    throw "qemu-system-x86_64 not found."
}

$qemuObjectHelp = (& $qemu -object help 2>&1 | Out-String)
if ($LASTEXITCODE -ne 0 -or ($qemuObjectHelp -notmatch 'rng-builtin')) {
    if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason 'QEMU environment blocker: rng-builtin object is unavailable.' }
    throw "QEMU environment blocker: rng-builtin object is unavailable."
}
$qemuDeviceHelp = (& $qemu -device help | Out-String)
if ($LASTEXITCODE -ne 0 -or ($qemuDeviceHelp -notmatch 'virtio-rng-pci')) {
    if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason 'QEMU environment blocker: virtio-rng-pci device is unavailable.' }
    throw "QEMU environment blocker: virtio-rng-pci device is unavailable."
}

function Find-Python {
    foreach ($candidate in @(
        "C:\Users\guideX\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe",
        "$Root\.venv\Scripts\python.exe"
    )) {
        if (Test-Path $candidate) { return $candidate }
    }
    $python = Get-Command "python" -ErrorAction SilentlyContinue
    if ($python) { return $python.Source }
    $py = Get-Command "py" -ErrorAction SilentlyContinue
    if ($py) { return $py.Source }
    return $null
}

function Get-NavigatorKernelSmokePortOwners {
    param([int[]]$Ports)

    $connections = Get-NetTCPConnection -State Listen -ErrorAction SilentlyContinue |
        Where-Object { $_.LocalPort -in $Ports }
    if (-not $connections) { return @() }

    $owners = @()
    foreach ($connection in $connections) {
        $process = Get-CimInstance Win32_Process -Filter "ProcessId = $($connection.OwningProcess)" -ErrorAction SilentlyContinue
        $owners += [pscustomobject]@{
            LocalAddress = $connection.LocalAddress
            LocalPort = $connection.LocalPort
            OwningProcess = $connection.OwningProcess
            Name = if ($process) { $process.Name } else { $null }
            CommandLine = if ($process) { $process.CommandLine } else { $null }
        }
    }
    return $owners
}

function Clear-NavigatorKernelSmokePortConflicts {
    param([int[]]$Ports)

    $owners = Get-NavigatorKernelSmokePortOwners -Ports $Ports
    foreach ($owner in $owners) {
        $commandLine = $owner.CommandLine
        if ($commandLine -and $commandLine -match 'navigator_kernel_http_server\.py') {
            Stop-Process -Id $owner.OwningProcess -Force -ErrorAction SilentlyContinue
            continue
        }
        throw "Navigator kernel smoke port conflict on $($owner.LocalAddress):$($owner.LocalPort) owned by PID $($owner.OwningProcess) ($($owner.Name))."
    }

    Start-Sleep -Milliseconds 300
    $remaining = Get-NavigatorKernelSmokePortOwners -Ports $Ports
    if ($remaining) {
        $detail = ($remaining | ForEach-Object {
            "$($_.LocalAddress):$($_.LocalPort) pid=$($_.OwningProcess)"
        }) -join ", "
        throw "Navigator kernel smoke could not clear stale listeners: $detail"
    }
}

function Get-NavigatorKernelSmokeUdpPortOwners {
    param([Parameter(Mandatory = $true)][int]$Port)

    $endpoints = @(Get-NetUDPEndpoint -LocalPort $Port -ErrorAction SilentlyContinue)
    foreach ($endpoint in $endpoints) {
        $process = Get-CimInstance Win32_Process -Filter "ProcessId = $($endpoint.OwningProcess)" -ErrorAction SilentlyContinue
        [pscustomobject]@{
            LocalAddress = $endpoint.LocalAddress
            LocalPort = $endpoint.LocalPort
            OwningProcess = $endpoint.OwningProcess
            Name = if ($process) { $process.Name } else { $null }
            CommandLine = if ($process) { $process.CommandLine } else { $null }
        }
    }
}

$python = Find-Python
if (-not $python) {
    if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason 'Fixture environment blocker: Python is unavailable for the local HTTP/HTTPS fixture servers.' }
    throw "python not found; required for local Navigator HTTP smoke server."
}

$persistentFixtureGenerator = Join-Path $Root "scripts\generate-navigator-persistent-fixtures.py"
$persistentFixtureDir = Join-Path $artifactRoot "navigator-smoke\generated"
$oldTlsDiagnostics = [Environment]::GetEnvironmentVariable("GXOS_NAVIGATOR_TLS_DIAGNOSTICS", "Process")
$env:GXOS_NAVIGATOR_TLS_DIAGNOSTICS = "1"

$ovmf = "C:\Program Files\qemu\share\edk2-x86_64-code.fd"
if (-not (Test-Path $ovmf)) {
    if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason "QEMU environment blocker: OVMF image was not found at $ovmf." }
    throw "OVMF image not found: $ovmf"
}

$smokeCaFixture = Join-Path $Root "scripts\fixtures\navigator-smoke-root-ca-bundle.pem"
if (-not (Test-Path $smokeCaFixture)) {
    if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason "Fixture trust prerequisite missing: $smokeCaFixture" }
    throw "Navigator smoke CA fixture not found: $smokeCaFixture"
}
$validatedCaFixture = Join-Path $Root "scripts\fixtures\navigator-validated-root-ca-bundle.pem"
if (-not (Test-Path $validatedCaFixture)) {
    if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason "Fixture trust prerequisite missing: $validatedCaFixture" }
    throw "Navigator validated CA fixture not found: $validatedCaFixture"
}
$criticalNameConstraintsCaFixture = Join-Path $Root "scripts\fixtures\navigator-critical-name-constraints-root.pem"
if (-not (Test-Path $criticalNameConstraintsCaFixture)) {
    if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason "Fixture trust prerequisite missing: $criticalNameConstraintsCaFixture" }
    throw "Navigator critical Name Constraints CA fixture not found: $criticalNameConstraintsCaFixture"
}
$emptyCaFixture = Join-Path $Root "scripts\fixtures\navigator-empty-ca-bundle.pem"
if (-not (Test-Path $emptyCaFixture)) {
    if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason "TLS smoke prerequisite missing: $emptyCaFixture" }
    throw "Navigator empty CA fixture not found: $emptyCaFixture"
}
$malformedCaFixture = Join-Path $Root "scripts\fixtures\navigator-malformed-ca-bundle.pem"
if (-not (Test-Path $malformedCaFixture)) {
    if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason "TLS smoke prerequisite missing: $malformedCaFixture" }
    throw "Navigator malformed CA fixture not found: $malformedCaFixture"
}
$defaultHttpsCert = Join-Path $Root "scripts\fixtures\navigator-smoke-guidexos.test.crt"
$defaultHttpsKey = Join-Path $Root "scripts\fixtures\navigator-smoke-guidexos.test.key"
$untrustedHttpsCert = Join-Path $Root "scripts\fixtures\navigator-fault-untrusted-guidexos.test.crt"
$untrustedHttpsKey = Join-Path $Root "scripts\fixtures\navigator-fault-untrusted-guidexos.test.key"
$expiredHttpsCert = Join-Path $Root "scripts\fixtures\navigator-fault-expired-guidexos.test.crt"
$expiredHttpsKey = Join-Path $Root "scripts\fixtures\navigator-fault-expired-guidexos.test.key"
$policyDevHttpsCert = Join-Path $Root "scripts\fixtures\navigator-policy-dev.guidexos.test.crt"
$policyDevHttpsKey = Join-Path $Root "scripts\fixtures\navigator-policy-dev.guidexos.test.key"
$policyProdHttpsCert = Join-Path $Root "scripts\fixtures\navigator-policy-prod.guidexos.test.crt"
$policyProdHttpsKey = Join-Path $Root "scripts\fixtures\navigator-policy-prod.guidexos.test.key"
$publicPilotHttpsCert = Join-Path $Root "scripts\fixtures\navigator-public-pilot.guidexos.test.crt"
$publicPilotHttpsKey = Join-Path $Root "scripts\fixtures\navigator-public-pilot.guidexos.test.key"
$untrustedPolicyDevHttpsCert = Join-Path $Root "scripts\fixtures\navigator-fault-untrusted-dev.guidexos.test.crt"
$untrustedPolicyDevHttpsKey = Join-Path $Root "scripts\fixtures\navigator-fault-untrusted-dev.guidexos.test.key"
$untrustedPolicyProdHttpsCert = Join-Path $Root "scripts\fixtures\navigator-fault-untrusted-prod.guidexos.test.crt"
$untrustedPolicyProdHttpsKey = Join-Path $Root "scripts\fixtures\navigator-fault-untrusted-prod.guidexos.test.key"
$expiredPolicyProdHttpsCert = Join-Path $Root "scripts\fixtures\navigator-fault-expired-prod.guidexos.test.crt"
$expiredPolicyProdHttpsKey = Join-Path $Root "scripts\fixtures\navigator-fault-expired-prod.guidexos.test.key"
$futureHttpsCert = Join-Path $Root "scripts\fixtures\navigator-fault-future-guidexos.test.crt"
$futureHttpsKey = Join-Path $Root "scripts\fixtures\navigator-fault-future-guidexos.test.key"
$navhttps19GuestFixtureDir = Join-Path $artifactRoot 'navhttps19-name-constraints'
$navhttps19AllowedRoot = Join-Path $navhttps19GuestFixtureDir 'allowed-root.pem'
$navhttps19AllowedServerCert = Join-Path $navhttps19GuestFixtureDir 'allowed-server-chain.pem'
$navhttps19AllowedServerKey = Join-Path $navhttps19GuestFixtureDir 'allowed-server.key'
$navhttps19ViolationRoot = Join-Path $navhttps19GuestFixtureDir 'navhttps18-prohibited-root.pem'
$navhttps19ViolationServerCert = Join-Path $navhttps19GuestFixtureDir 'navhttps18-prohibited-server-chain.pem'
$navhttps19ViolationServerKey = Join-Path $navhttps19GuestFixtureDir 'navhttps18-prohibited-server.key'
$navhttps19UnsupportedRoot = Join-Path $navhttps19GuestFixtureDir 'unsupported-uri-root.pem'
$navhttps19UnsupportedServerCert = Join-Path $navhttps19GuestFixtureDir 'unsupported-uri-server-chain.pem'
$navhttps19UnsupportedServerKey = Join-Path $navhttps19GuestFixtureDir 'unsupported-uri-server.key'
$navhttps19GuestScenarioRequested = $Navhttps19NameConstraintsQualification -or
    ($ScenarioFilter -and @($ScenarioFilter | Where-Object { $_ -eq 'production_name_constraints_allowed' }).Count -gt 0)
if ($navhttps19GuestScenarioRequested) {
    if ($ReuseActiveBuild) {
        throw 'NAVHTTPS19 guest certificate scenarios require a fresh isolated artifact directory.'
    }
    if (Test-Path -LiteralPath $navhttps19GuestFixtureDir) {
        throw "Refusing to overwrite existing NAVHTTPS19 guest fixture artifacts: $navhttps19GuestFixtureDir"
    }
    $navhttps19GuestFixtureGenerator = Join-Path $Root 'tests\navhttps19\generate_guest_fixtures.py'
    & $python $navhttps19GuestFixtureGenerator --output-dir $navhttps19GuestFixtureDir
    if ($LASTEXITCODE -ne 0) { throw 'NAVHTTPS19 controlled guest certificate fixture generation failed.' }
}
foreach ($path in @(
    $defaultHttpsCert, $defaultHttpsKey, $untrustedHttpsCert, $untrustedHttpsKey, $expiredHttpsCert, $expiredHttpsKey,
    $policyDevHttpsCert, $policyDevHttpsKey, $policyProdHttpsCert, $policyProdHttpsKey,
    $publicPilotHttpsCert, $publicPilotHttpsKey,
    $untrustedPolicyDevHttpsCert, $untrustedPolicyDevHttpsKey, $untrustedPolicyProdHttpsCert, $untrustedPolicyProdHttpsKey,
    $expiredPolicyProdHttpsCert, $expiredPolicyProdHttpsKey, $futureHttpsCert, $futureHttpsKey
)) {
    if (-not (Test-Path $path)) {
        if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason "HTTPS fixture prerequisite missing: $path" }
        throw "Navigator HTTPS smoke fixture not found: $path"
    }
}
Write-Host "Kernel smoke fixtures available:"
Write-Host "  smoke-only CA bundle: $smokeCaFixture"
Write-Host "  validated policy CA bundle: $validatedCaFixture"
Write-Host "  malformed CA bundle: $malformedCaFixture"
Write-Host "  empty CA bundle: $emptyCaFixture"

if ($ReuseActiveBuild) {
    Write-Host "Reusing selected HTTPS qualification artifact: $artifactRoot"
} else {
    New-Item -ItemType Directory -Force -Path $artifactRoot | Out-Null
    & $python $persistentFixtureGenerator --output-dir $persistentFixtureDir
    if ($LASTEXITCODE -ne 0) { throw "deterministic Navigator persistent fixture generation failed." }
}

$startup = Join-Path $esp "startup.nsh"
$createdStartup = $false
if (-not (Test-Path $startup)) {
    if ($ReuseActiveBuild) {
        throw "Reused HTTPS qualification artifact is missing startup.nsh: $startup"
    }
    New-Item -ItemType Directory -Force -Path $esp | Out-Null
    "FS0:\EFI\BOOT\BOOTX64.EFI" | Set-Content -Path $startup -Encoding ASCII
    $createdStartup = $true
}

$httpServer = Join-Path $Root "scripts\navigator_kernel_http_server.py"

function Start-NavigatorKernelSmokeServers {
    param(
        [Parameter(Mandatory = $true)][string]$ScenarioName,
        [Parameter(Mandatory = $true)][string]$LocalTlsCert,
        [Parameter(Mandatory = $true)][string]$LocalTlsKey,
        [Parameter(Mandatory = $true)][string]$PolicyHost,
        [Parameter(Mandatory = $true)][string]$PolicyTlsCert,
        [Parameter(Mandatory = $true)][string]$PolicyTlsKey,
        [Parameter(Mandatory = $true)][string]$PublicPilotHost,
        [Parameter(Mandatory = $true)][string]$PublicPilotTlsCert,
        [Parameter(Mandatory = $true)][string]$PublicPilotTlsKey
    )

    Clear-NavigatorKernelSmokePortConflicts -Ports @(8080, 8443)

    $dnsPort = 55353
    $dnsBind = '127.0.0.1'
    $dnsOwners = @(Get-NavigatorKernelSmokeUdpPortOwners -Port $dnsPort)
    if ($dnsOwners.Count -gt 0) {
        $details = ($dnsOwners | ForEach-Object { "$($_.LocalAddress):$($_.LocalPort) pid=$($_.OwningProcess) ($($_.Name))" }) -join ', '
        throw "Controlled DNS fixture UDP port collision: $details. No process was stopped."
    }

    $httpLog = Join-Path $LogDir "navigator-kernel-http-$stamp-$ScenarioName.log"
    $httpErrLog = Join-Path $LogDir "navigator-kernel-http-$stamp-$ScenarioName.err.log"
    $httpsLog = Join-Path $LogDir "navigator-kernel-https-$stamp-$ScenarioName.log"
    $httpsErrLog = Join-Path $LogDir "navigator-kernel-https-$stamp-$ScenarioName.err.log"
    $dnsLog = Join-Path $LogDir "navigator-kernel-dns-$stamp-$ScenarioName.jsonl"
    $dnsErrLog = Join-Path $LogDir "navigator-kernel-dns-$stamp-$ScenarioName.err.log"
    $dnsStopFile = Join-Path $LogDir "navigator-kernel-dns-$stamp-$ScenarioName.stop"
    Remove-Item -LiteralPath $dnsStopFile -Force -ErrorAction SilentlyContinue
    $httpProc = $null
    $httpsProc = $null
    $dnsProc = $null
    $roughtimeProc = $null

    try {

    $httpArgs = @(
        "`"$httpServer`"", "--port", "8080", "--host", "0.0.0.0", "--root", "`"$Root`"",
        "--http-port", "8080", "--https-port", "8443",
        "--policy-host", $PolicyHost, "--policy-wrong-host", "wrong.guidexos.test",
        "--public-pilot-host", $PublicPilotHost
    )
    $httpProc = Start-Process -FilePath $python -ArgumentList $httpArgs -PassThru -WindowStyle Hidden -RedirectStandardOutput $httpLog -RedirectStandardError $httpErrLog
    $httpsArgs = @(
        "`"$httpServer`"", "--port", "8443", "--host", "0.0.0.0", "--root", "`"$Root`"",
        "--http-port", "8080", "--https-port", "8443",
        "--policy-host", $PolicyHost, "--policy-wrong-host", "wrong.guidexos.test",
        "--local-tls-cert", "`"$LocalTlsCert`"", "--local-tls-key", "`"$LocalTlsKey`"",
        "--policy-tls-cert", "`"$PolicyTlsCert`"", "--policy-tls-key", "`"$PolicyTlsKey`"",
        "--public-pilot-host", $PublicPilotHost,
        "--public-pilot-tls-cert", "`"$PublicPilotTlsCert`"", "--public-pilot-tls-key", "`"$PublicPilotTlsKey`""
    )
    $httpsProc = Start-Process -FilePath $python -ArgumentList $httpsArgs -PassThru -WindowStyle Hidden -RedirectStandardOutput $httpsLog -RedirectStandardError $httpsErrLog

    $dnsFixture = Join-Path $Root 'scripts\navigator_controlled_dns_fixture.py'
    $dnsArgs = @(
        "`"$dnsFixture`"", '--bind', $dnsBind, '--port', [string]$dnsPort,
        '--hostname', $PolicyHost, '--address', '10.0.2.2',
        '--stop-file', "`"$dnsStopFile`""
    )
    $dnsProc = Start-Process -FilePath $python -ArgumentList $dnsArgs -PassThru -WindowStyle Hidden -RedirectStandardOutput $dnsLog -RedirectStandardError $dnsErrLog

    $roughtimeLog = Join-Path $LogDir "navhttps17-roughtime-$stamp-$ScenarioName.log"
    $roughtimeErrLog = Join-Path $LogDir "navhttps17-roughtime-$stamp-$ScenarioName.err.log"
    if ($Navhttps17Qualification) {
        foreach ($fixturePort in @(5319, 5320, 5321)) {
            $owners = @(Get-NavigatorKernelSmokeUdpPortOwners -Port $fixturePort)
            if ($owners.Count -gt 0) {
                $details = ($owners | ForEach-Object { "$($_.LocalAddress):$($_.LocalPort) pid=$($_.OwningProcess) ($($_.Name))" }) -join ', '
                throw "NAVHTTPS17 Roughtime fixture UDP port $fixturePort is already owned: $details. No process was stopped."
            }
        }
        $multiSourceFixture = Join-Path $Root 'tests\roughtime_v1_multisource_guest_fixture.py'
        $roughtimeFixtureArguments = @('-B', "`"$multiSourceFixture`"", '--timeout', '120')
        if ($Navhttps29Qualification) { $roughtimeFixtureArguments += '--chained-measurement' }
        $roughtimeProc = Start-Process -FilePath $python `
            -ArgumentList $roughtimeFixtureArguments `
            -WorkingDirectory $Root -PassThru -WindowStyle Hidden `
            -RedirectStandardOutput $roughtimeLog -RedirectStandardError $roughtimeErrLog
    }

    # DHCP discovery is deliberately deferred until after input/main-loop
    # startup. Do not let the kernel reach its first TLS probe before the
    # localhost fixtures are actually listening; a fixed sleep made this
    # scenario timing-dependent.
    $serverDeadline = (Get-Date).AddSeconds(10)
    $httpReady = $false
    $httpsReady = $false
    $dnsReady = $false
    $roughtimeReady = -not $Navhttps17Qualification
    while ((Get-Date) -lt $serverDeadline -and (-not $httpReady -or -not $httpsReady -or -not $dnsReady -or -not $roughtimeReady)) {
        if ($httpProc.HasExited) {
            throw "local HTTP smoke server exited early; see $httpLog"
        }
        if ($httpsProc.HasExited) {
            throw "local HTTPS smoke server exited early; see $httpsLog"
        }
        if ($dnsProc.HasExited) {
            throw "controlled DNS fixture exited early; see $dnsLog and $dnsErrLog"
        }
        if ($roughtimeProc -and $roughtimeProc.HasExited) {
            throw "NAVHTTPS17 Roughtime fixture exited before QEMU admission; see $roughtimeLog and $roughtimeErrLog"
        }

        $ownedDnsEndpoints = @(Get-NavigatorKernelSmokeUdpPortOwners -Port $dnsPort)
        $foreignDnsEndpoints = @($ownedDnsEndpoints | Where-Object { $_.OwningProcess -ne $dnsProc.Id })
        if ($foreignDnsEndpoints.Count -gt 0) {
            $details = ($foreignDnsEndpoints | ForEach-Object { "$($_.LocalAddress):$($_.LocalPort) pid=$($_.OwningProcess)" }) -join ', '
            throw "Controlled DNS fixture UDP port ownership changed during startup: $details"
        }
        $ourDnsEndpoint = @($ownedDnsEndpoints | Where-Object {
            $_.OwningProcess -eq $dnsProc.Id -and $_.LocalAddress -eq $dnsBind
        }).Count -gt 0
        if ($ourDnsEndpoint -and (Test-Path -LiteralPath $dnsLog -PathType Leaf)) {
            foreach ($line in Get-Content -LiteralPath $dnsLog -ErrorAction SilentlyContinue) {
                try {
                    $dnsEntry = $line | ConvertFrom-Json -ErrorAction Stop
                    if ($dnsEntry.event -eq 'ready' -and [int]$dnsEntry.pid -eq $dnsProc.Id -and
                        [string]$dnsEntry.hostname -eq $PolicyHost -and
                        [string]$dnsEntry.address -eq '10.0.2.2') {
                        $dnsReady = $true
                        break
                    }
                } catch { }
            }
        }

        if ($roughtimeProc) {
            $roughtimeReady = $true
            foreach ($fixturePort in @(5319, 5320, 5321)) {
                $fixtureEndpoint = @(Get-NavigatorKernelSmokeUdpPortOwners -Port $fixturePort | Where-Object {
                    $_.OwningProcess -eq $roughtimeProc.Id
                })
                if ($fixtureEndpoint.Count -eq 0) { $roughtimeReady = $false }
            }
        }

        foreach ($probe in @(
                [pscustomobject]@{ Port = 8080; Ready = 'Http' },
                [pscustomobject]@{ Port = 8443; Ready = 'Https' })) {
            $client = New-Object System.Net.Sockets.TcpClient
            try {
                $connect = $client.BeginConnect('127.0.0.1', $probe.Port, $null, $null)
                if ($connect.AsyncWaitHandle.WaitOne(200)) {
                    $client.EndConnect($connect)
                    if ($probe.Ready -eq 'Http') { $httpReady = $true }
                    else { $httpsReady = $true }
                }
            } catch {
                # The bounded retry below handles the normal process-start
                # interval and leaves real fixture failures visible.
            } finally {
                $client.Close()
            }
        }
        if (-not $httpReady -or -not $httpsReady -or -not $dnsReady -or -not $roughtimeReady) {
            Start-Sleep -Milliseconds 100
        }
    }

    if (-not $httpReady) { throw "local HTTP smoke server did not listen on port 8080; see $httpLog" }
    if (-not $httpsReady) { throw "local HTTPS smoke server did not listen on port 8443; see $httpsLog" }
    if (-not $dnsReady) { throw "controlled DNS fixture did not own 127.0.0.1:55353 and report ready; see $dnsLog and $dnsErrLog" }
    if (-not $roughtimeReady) { throw "NAVHTTPS17 multi-source Roughtime fixture did not bind UDP ports 5319-5321; see $roughtimeLog and $roughtimeErrLog" }
    $staticMapping = if ($Navhttps19NameConstraintsQualification) { 'enabled_for_navhttps19_test_host' } else { 'disabled_for_controlled_host' }
    Write-Host "[NAVIGATOR-GUEST-DNS-CONFIG] qemu_backend=user guest=10.0.2.15 gateway=10.0.2.2 test_a_resolver=10.0.2.3:53 controlled_resolver=10.0.2.2:55353 host_fixture=127.0.0.1:55353 controlled_host=$PolicyHost controlled_a=10.0.2.2 static_mapping=$staticMapping"

    return [pscustomobject]@{
        HttpProcess = $httpProc
        HttpsProcess = $httpsProc
        HttpLog = $httpLog
        HttpsLog = $httpsLog
        DnsProcess = $dnsProc
        RoughtimeProcess = $roughtimeProc
        RoughtimeLog = $roughtimeLog
        RoughtimeErrorLog = $roughtimeErrLog
        Navhttps17Qualification = $Navhttps17Qualification
        DnsLog = $dnsLog
        DnsStopFile = $dnsStopFile
        DnsPort = $dnsPort
    }
    } catch {
        if ($dnsProc -and -not $dnsProc.HasExited) {
            Set-Content -LiteralPath $dnsStopFile -Value 'stop' -Encoding ASCII -ErrorAction SilentlyContinue
            try { $dnsProc.WaitForExit(2500) } catch { }
            if (-not $dnsProc.HasExited) { Stop-Process -Id $dnsProc.Id -Force -ErrorAction SilentlyContinue }
        }
        foreach ($ownedProc in @($httpProc, $httpsProc)) {
            if ($ownedProc -and -not $ownedProc.HasExited) {
                Stop-Process -Id $ownedProc.Id -Force -ErrorAction SilentlyContinue
            }
        }
        if ($roughtimeProc -and -not $roughtimeProc.HasExited) {
            Stop-Process -Id $roughtimeProc.Id -Force -ErrorAction SilentlyContinue
            try { $roughtimeProc.WaitForExit(2000) } catch { }
        }
        Remove-Item -LiteralPath $dnsStopFile -Force -ErrorAction SilentlyContinue
        throw
    }
}

function Stop-NavigatorKernelSmokeServers {
    param($Servers)

    if ($Servers -and $Servers.HttpProcess -and -not $Servers.HttpProcess.HasExited) {
        Stop-Process -Id $Servers.HttpProcess.Id -Force -ErrorAction SilentlyContinue
    }
    if ($Servers -and $Servers.HttpsProcess -and -not $Servers.HttpsProcess.HasExited) {
        Stop-Process -Id $Servers.HttpsProcess.Id -Force -ErrorAction SilentlyContinue
    }
    if ($Servers -and $Servers.DnsProcess) {
        if (-not $Servers.DnsProcess.HasExited) {
            Set-Content -LiteralPath $Servers.DnsStopFile -Value 'stop' -Encoding ASCII -ErrorAction SilentlyContinue
            try { $Servers.DnsProcess.WaitForExit(2500) } catch { }
        }
        if (-not $Servers.DnsProcess.HasExited) {
            Stop-Process -Id $Servers.DnsProcess.Id -Force -ErrorAction SilentlyContinue
            try { $Servers.DnsProcess.WaitForExit(2000) } catch { }
        }
        Remove-Item -LiteralPath $Servers.DnsStopFile -Force -ErrorAction SilentlyContinue
        $remainingDnsOwner = @(Get-NavigatorKernelSmokeUdpPortOwners -Port $Servers.DnsPort | Where-Object {
            $_.OwningProcess -eq $Servers.DnsProcess.Id
        })
        if ($remainingDnsOwner.Count -gt 0) {
            throw "Controlled DNS fixture process $($Servers.DnsProcess.Id) still owns UDP/$($Servers.DnsPort) after cleanup."
        }
    }
    if ($Servers -and $Servers.RoughtimeProcess -and -not $Servers.RoughtimeProcess.HasExited) {
        Stop-Process -Id $Servers.RoughtimeProcess.Id -Force -ErrorAction SilentlyContinue
        try { $Servers.RoughtimeProcess.WaitForExit(2000) } catch { }
    }
}

function Set-ProcessEnvValue {
    param(
        [Parameter(Mandatory = $true)][string]$Name,
        [AllowNull()][string]$Value
    )

    if ([string]::IsNullOrEmpty($Value)) {
        Remove-Item "Env:$Name" -ErrorAction SilentlyContinue
    } else {
        Set-Item "Env:$Name" $Value
    }
}

function Test-NavigatorSmokeEnvFlag {
    param([AllowNull()][string]$Value)

    if ([string]::IsNullOrWhiteSpace($Value)) { return $false }
    switch ($Value.Trim().ToLowerInvariant()) {
        "1" { return $true }
        "true" { return $true }
        "yes" { return $true }
        "on" { return $true }
        "enabled" { return $true }
        default { return $false }
    }
}

$navigatorSmokeEnvNames = @(
    "GXOS_NAVIGATOR_SMOKE_CA_FIXTURE",
    "GXOS_NAVIGATOR_HTTPS_POLICY",
    "GXOS_NAVIGATOR_HTTPS_FAULT_MODE",
    "GXOS_NAVIGATOR_USER_CA_BUNDLE_SOURCE",
    "GXOS_NAVIGATOR_PRODUCTION_CA_BUNDLE_SOURCE",
    "GXOS_NAVIGATOR_DISABLE_SHIPPED_PRODUCTION_CA",
    "GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_CA_BUNDLE_SOURCE",
    "GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_ROTATION_ID",
    "GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_PRODUCTION_READY",
    "GXOS_NAVIGATOR_USER_CA_MANIFEST_MODE",
    "GXOS_NAVIGATOR_PRODUCTION_CA_MANIFEST_MODE",
    "GXOS_NAVIGATOR_TRUST_PROFILE_MODE",
    "GXOS_NAVIGATOR_SMOKE_ENABLE_REAL_PUBLIC_HTTPS",
    "GXOS_NAVIGATOR_SMOKE_REQUIRE_REAL_PUBLIC_HTTPS",
    "GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_URL",
    "GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_TARGET",
    "GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_CA_BUNDLE_SOURCE",
    "GXOS_NAVIGATOR_PERSISTENT_NAVIGATION",
    "GXOS_NAVIGATOR_TLS_DIAGNOSTICS"
)
$navigatorSmokeEnvOriginal = @{}
foreach ($envName in $navigatorSmokeEnvNames) {
    $navigatorSmokeEnvOriginal[$envName] = [Environment]::GetEnvironmentVariable($envName, "Process")
}
$navigatorSmokeEnvOriginal["GXOS_NAVIGATOR_TLS_DIAGNOSTICS"] = $oldTlsDiagnostics

function Restore-NavigatorKernelSmokeEnvironment {
    foreach ($envName in $navigatorSmokeEnvNames) {
        Set-ProcessEnvValue -Name $envName -Value $navigatorSmokeEnvOriginal[$envName]
    }
}

function Resolve-NavigatorKernelSmokeOptionalPath {
    param([AllowNull()][string]$PathValue)

    if ([string]::IsNullOrWhiteSpace($PathValue)) {
        return $null
    }

    $candidate = $PathValue.Trim()
    if (-not [System.IO.Path]::IsPathRooted($candidate)) {
        $candidate = Join-Path $Root $candidate
    }
    return [System.IO.Path]::GetFullPath($candidate)
}

function Invoke-NavigatorKernelSmokeRamdiskStage {
    param(
        [Parameter(Mandatory = $true)][string]$ScenarioName,
        [AllowNull()][string]$HttpsPolicy,
        [AllowNull()][string]$HttpsFaultMode,
        [AllowNull()][string]$UserCaSource,
        [AllowNull()][string]$ProductionCaSource,
        [AllowNull()][string]$CandidateCaSource,
        [AllowNull()][string]$CandidateRotationId,
        [bool]$CandidateProductionReady = $false,
        [string]$UserManifestMode = "normal",
        [string]$ProductionManifestMode = "normal",
        [string]$TrustProfileMode = "normal",
        [bool]$UseSmokeFixture,
        [bool]$EnableRealPublicProbe = $false,
        [bool]$RequireRealPublicProbe = $false,
        [bool]$EnablePersistentNavigation = $false,
        [AllowNull()][string]$RealPublicProbeTarget = $null,
        [AllowNull()][string]$RealPublicProbeCaBundleSource = $null
    )

    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_SMOKE_CA_FIXTURE" -Value ($(if ($UseSmokeFixture) { "1" } else { $null }))
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_HTTPS_POLICY" -Value $HttpsPolicy
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_HTTPS_FAULT_MODE" -Value $HttpsFaultMode
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_USER_CA_BUNDLE_SOURCE" -Value $UserCaSource
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_PRODUCTION_CA_BUNDLE_SOURCE" -Value $ProductionCaSource
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_DISABLE_SHIPPED_PRODUCTION_CA" -Value $(if (-not $UseSmokeFixture -and [string]::IsNullOrWhiteSpace($ProductionCaSource) -and [string]::IsNullOrWhiteSpace($CandidateCaSource)) { "1" } else { $null })
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_CA_BUNDLE_SOURCE" -Value $CandidateCaSource
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_ROTATION_ID" -Value $CandidateRotationId
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_SHIPPED_ROOT_CANDIDATE_PRODUCTION_READY" -Value ($(if ($CandidateProductionReady) { "1" } else { $null }))
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_USER_CA_MANIFEST_MODE" -Value $UserManifestMode
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_PRODUCTION_CA_MANIFEST_MODE" -Value $ProductionManifestMode
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_TRUST_PROFILE_MODE" -Value $TrustProfileMode
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_SMOKE_ENABLE_REAL_PUBLIC_HTTPS" -Value ($(if ($EnableRealPublicProbe) { "1" } else { $null }))
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_SMOKE_REQUIRE_REAL_PUBLIC_HTTPS" -Value ($(if ($RequireRealPublicProbe) { "1" } else { $null }))
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_URL" -Value ($(if ($EnableRealPublicProbe) { $RealPublicProbeTarget } else { $null }))
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_TARGET" -Value ($(if ($EnableRealPublicProbe) { $RealPublicProbeTarget } else { $null }))
    # Do not rely on a caller's inherited CA-source environment here. The
    # active scenario must explicitly determine the bundle that is copied into
    # the final ramdisk, otherwise the earlier smoke-fixture build can leave a
    # production-looking host staging directory paired with an old guest image.
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_CA_BUNDLE_SOURCE" -Value ($(if ($EnableRealPublicProbe) { $RealPublicProbeCaBundleSource } else { $null }))
    Set-ProcessEnvValue -Name "GXOS_NAVIGATOR_PERSISTENT_NAVIGATION" -Value ($(if ($EnablePersistentNavigation) { "1" } else { $null }))

    Wait-NavigatorSmokeFileUnlock -LiteralPath $ramdiskImage
    $packScript = Join-Path $Root "scripts\generate-wallpaper-pack.ps1"
    $packOutput = @(& $packScript -InputDir (Join-Path $Root "assets\Backgrounds") `
        -OutputDir $wallpaperPackDir `
        -OutputImage $ramdiskImage *>&1)
    foreach ($line in $packOutput) {
        Write-Host $line
    }
    if ($LASTEXITCODE -ne 0) {
        throw "generate-wallpaper-pack.ps1 failed for the current smoke scenario."
    }

    $productionManifestPath = Join-Path $wallpaperPackDir "certs\ca-bundle.manifest"
    $userManifestPath = Join-Path $wallpaperPackDir "config\certs\ca-bundle.manifest"

    if ($ScenarioName -eq 'production_validated') {
        $productionBundlePath = Join-Path $wallpaperPackDir 'certs\ca-bundle.pem'
        $policyPath = Join-Path $wallpaperPackDir 'config\navigator\https-policy.txt'
        $productionManifest = Get-NavigatorKernelSmokeCaManifest -LiteralPath $productionManifestPath
        if (-not (Test-Path -LiteralPath $productionBundlePath -PathType Leaf)) {
            throw "production_validated staging missing required trust material: $productionBundlePath"
        }
        if (-not (Test-Path -LiteralPath $policyPath -PathType Leaf)) {
            throw "production_validated staging missing required HTTPS policy: $policyPath"
        }
        $sourceCaHash = (Get-FileHash -LiteralPath $validatedCaFixture -Algorithm SHA256).Hash.ToLowerInvariant()
        $stagedCaHash = (Get-FileHash -LiteralPath $productionBundlePath -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($sourceCaHash -ne $stagedCaHash -or $null -eq $productionManifest -or
            [string]$productionManifest.sha256 -ne $stagedCaHash -or
            [string]$productionManifest.bundle_type -ne 'production-source' -or
            [string]$productionManifest.production_ready -ne 'no' -or
            [string]$productionManifest.test_only -ne 'no') {
            throw 'production_validated trust staging mismatch: the selected controlled CA, manifest, or existing trust classification changed.'
        }
        if ((Get-Content -LiteralPath $policyPath -Raw) -notmatch '(?im)^\s*controlled-qualification\s*$') {
            throw "production_validated staging has an incompatible HTTPS policy: $policyPath"
        }
        $packText = ($packOutput | ForEach-Object { [string]$_ }) -join "`n"
        foreach ($requiredRamdiskPath in @(
                '/certs/ca-bundle.pem',
                '/certs/ca-bundle.manifest',
                '/config/navigator/https-policy.txt')) {
            if ($packText -notmatch ('(?i)added ' + [regex]::Escape($requiredRamdiskPath))) {
                throw "production_validated ramdisk image did not report the required guest file: $requiredRamdiskPath"
            }
        }
    }

    if ($EnableRealPublicProbe) {
        $navigatorConfigDir = Join-Path $Root "out\wallpaper-pack\config\navigator"
        $targetPath = Join-Path $navigatorConfigDir "real-public-https-probe-url.txt"
        $targetCompatPath = Join-Path $navigatorConfigDir "RPUBURL.TXT"
        $requiredPath = Join-Path $navigatorConfigDir "real-public-https-probe-required.txt"
        $requiredCompatPath = Join-Path $navigatorConfigDir "RPUBRQ.TXT"
        $policyPath = Join-Path $navigatorConfigDir "https-policy.txt"
        $manifest = Get-NavigatorKernelSmokeCaManifest -LiteralPath $productionManifestPath
        if ($null -eq $manifest -or
            [string]$manifest.bundle_type -ne "production-public-probe-merged" -or
            [string]$manifest.production_ready -ne "yes" -or
            [string]$manifest.test_only -ne "no") {
            throw "Public-pilot staging produced a guest CA manifest that is not production-ready. The final ramdisk was not allowed to run."
        }
        if (-not (Test-Path -LiteralPath $targetPath -PathType Leaf) -or
            -not (Test-Path -LiteralPath $targetCompatPath -PathType Leaf)) {
            throw "Public-pilot staging omitted the requested target metadata from the final ramdisk."
        }
        $stagedTarget = (Get-Content -LiteralPath $targetPath -Raw).Trim()
        $stagedCompatTarget = (Get-Content -LiteralPath $targetCompatPath -Raw).Trim()
        if ($stagedTarget -ne $RealPublicProbeTarget.Trim() -or $stagedCompatTarget -ne $RealPublicProbeTarget.Trim()) {
            throw "Public-pilot staging target mismatch: expected '$RealPublicProbeTarget', got '$stagedTarget' / '$stagedCompatTarget'."
        }
        if ($RequireRealPublicProbe) {
            if (-not (Test-Path -LiteralPath $requiredPath -PathType Leaf) -or
                -not (Test-Path -LiteralPath $requiredCompatPath -PathType Leaf)) {
                throw "Public-pilot staging omitted the required-probe marker from the final ramdisk."
            }
        } elseif ((Test-Path -LiteralPath $requiredPath -PathType Leaf) -or
            (Test-Path -LiteralPath $requiredCompatPath -PathType Leaf)) {
            throw "Public-pilot staging leaked a required-probe marker from a previous target."
        }
        if (-not (Test-Path -LiteralPath $policyPath -PathType Leaf)) {
            throw "Public-pilot staging omitted the HTTPS policy from the final ramdisk."
        }
        $stagedPolicy = Get-Content -LiteralPath $policyPath -Raw
        if ($stagedPolicy -notmatch '(?im)^\s*production-validated\s*$' -or
            $stagedPolicy -notmatch '(?im)^\s*public-https-pilot=enabled\s*$') {
            throw "Public-pilot staging policy does not enable production-validated public HTTPS for the requested run."
        }
        $stagedPackLines = @($packOutput | ForEach-Object { [string]$_ })
        foreach ($requiredRamdiskPath in @(
                "added /certs/CABUNDLE.MAN",
                "added /config/navigator/RPUBURL.TXT",
                "added /config/navigator/https-policy.txt")) {
            if (-not ($stagedPackLines -match [regex]::Escape($requiredRamdiskPath))) {
                throw "Public-pilot ramdisk image did not report the required guest file: $requiredRamdiskPath"
            }
        }
    }

    return [pscustomobject]@{
        ProductionManifestPath = $productionManifestPath
        ProductionManifest = Get-NavigatorKernelSmokeCaManifest -LiteralPath $productionManifestPath
        UserManifestPath = $userManifestPath
        UserManifest = Get-NavigatorKernelSmokeCaManifest -LiteralPath $userManifestPath
        CaBundlePath = Join-Path $wallpaperPackDir 'certs\ca-bundle.pem'
        HttpsPolicyPath = Join-Path $wallpaperPackDir 'config\navigator\https-policy.txt'
        PackOutput = @($packOutput | ForEach-Object { [string]$_ })
    }
}

function Invoke-NavigatorKernelSmokeQemuPass {
    param(
        [Parameter(Mandatory = $true)][string]$ScenarioName,
        [string]$RtcBase = "utc"
    )

    Enter-NavigatorQemuExclusiveAdmission
    try {
    $serialLog = Join-Path $LogDir "navigator-kernel-smoke-$stamp-$ScenarioName.serial.log"
    $output = ""
    for ($attempt = 1; $attempt -le 2; $attempt++) {
        if (Test-Path $serialLog) {
            Remove-Item -LiteralPath $serialLog -Force -ErrorAction SilentlyContinue
        }

        $args = @(
            "-machine", "pc",
            "-drive", "if=pflash,format=raw,readonly=on,file=`"$ovmf`"",
            "-drive", "file=fat:rw:`"$esp`",format=raw,if=ide,index=0",
            # The canonical AMD64 kernel image reserves more than 512 MiB of
            # virtual address space for static runtime storage. Keep this
            # smoke aligned with build.ps1/release QEMU's 1024 MiB setting so
            # OVMF can load the guest instead of failing with EFI_OUT_OF_RESOURCES.
            "-m", "1024M",
            "-vga", "std",
            "-display", "none",
            "-serial", "file:`"$serialLog`"",
            "-no-reboot",
            "-rtc", "base=$RtcBase,clock=host",
            "-netdev", "user,id=net0",
            "-device", "e1000,netdev=net0"
        )
        if ($DisableSecureEntropy) {
            # Test-only failure lane: do not expose CPU RNG instructions and
            # do not attach virtio-rng. Production code remains unchanged.
            $args = @('-cpu', 'max,rdseed=off,rdrand=off') + $args
            Write-Host "QEMU secure entropy disabled for fail-closed validation."
        } else {
            $args += Get-GxosQemuSecureRngArguments
        }
        Write-Host "QEMU RTC base=$RtcBase,clock=host"

        $stagedArtifacts = @(
            [pscustomobject]@{ Name = "bootloader"; Path = $bootloader },
            [pscustomobject]@{ Name = "kernel"; Path = $kernelImage },
            [pscustomobject]@{ Name = "ramdisk"; Path = $ramdiskImage }
        )
        foreach ($artifact in $stagedArtifacts) {
            if (-not (Test-Path -LiteralPath $artifact.Path -PathType Leaf)) {
                throw "QEMU staging artifact missing: $($artifact.Path)"
            }
            $artifactFile = Get-Item -LiteralPath $artifact.Path
            $artifactHash = (Get-FileHash -LiteralPath $artifact.Path -Algorithm SHA256).Hash.ToLowerInvariant()
            Write-Host ("[NAVIGATOR-STAGED-ARTIFACT] name={0} path={1} bytes={2} sha256={3}" -f `
                $artifact.Name, $artifactFile.FullName, $artifactFile.Length, $artifactHash)
        }

        $netDumpPath = [Environment]::GetEnvironmentVariable("GXOS_NAVIGATOR_QEMU_NET_DUMP", "Process")
        if (-not [string]::IsNullOrWhiteSpace($netDumpPath)) {
            $args += @("-object", "filter-dump,id=phase8h_dump,netdev=net0,file=`"$netDumpPath`"")
            Write-Host "QEMU packet capture enabled: $netDumpPath"
        }

        if ($qacAcceptanceRequired) {
            $qmpPort = Get-NavigatorQmpPort
            $qacStdoutLog = Join-Path $LogDir "navigator-kernel-smoke-$stamp-$ScenarioName-qac.stdout.log"
            $qacStderrLog = Join-Path $LogDir "navigator-kernel-smoke-$stamp-$ScenarioName-qac.stderr.log"
            # The legacy Start-Process argument strings quote file values for command-line parsing.
            # ProcessStartInfo.ArgumentList preserves each value as one argument, so remove only those wrappers.
            $qacQemuArguments = @($args | ForEach-Object { ([string]$_).Replace('"', '') })
            Write-Host "QAC acceptance QMP endpoint=127.0.0.1:$qmpPort; waiting for QAC admission and direct QEMU launch."
            $qacRun = Start-NavigatorQacManagedQemu -QemuPath $qemu -QemuArguments $qacQemuArguments -QmpPort $qmpPort -StdoutPath $qacStdoutLog -StderrPath $qacStderrLog
            try {
                while (-not $qacRun.Process.HasExited -and -not (Test-NavigatorQmpListener -Port $qmpPort)) {
                    Start-Sleep -Milliseconds 300
                }
                if (-not (Test-NavigatorQmpListener -Port $qmpPort) -and $qacRun.Process.HasExited) {
                    $qacExitCode = Complete-NavigatorQacManagedQemu -Run $qacRun -WaitSeconds 5
                    if ($qacExitCode -ne 0) { throw "QAC acceptance run exited $qacExitCode before QMP became ready. See $qacStderrLog" }
                    throw "QAC acceptance admission or QEMU launch ended before the managed QMP endpoint became ready. See $qacStderrLog"
                }

                $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
                while (-not $qacRun.Process.HasExited -and (Get-Date) -lt $deadline) {
                    Start-Sleep -Milliseconds 500
                    if (Test-Path $serialLog) {
                        $partial = Get-Content $serialLog -Raw
                        if ($null -eq $partial) { $partial = "" }
                        if ($partial.Contains("[NAVIGATOR-SMOKE] result=PASS") -or
                            $partial.Contains("[NAVIGATOR-SMOKE] result=FAIL")) {
                            break
                        }
                    }
                }

                if (-not $qacRun.Process.HasExited) {
                    try {
                        Stop-NavigatorQemuThroughQmp -Port $qmpPort -TimeoutSeconds 10
                    } catch {
                        if (-not $qacRun.Process.HasExited) {
                            throw "QMP graceful shutdown failed while QAC still owns QEMU; child was left running. $($_.Exception.Message)"
                        }
                    }
                    $qacExitCode = Complete-NavigatorQacManagedQemu -Run $qacRun -WaitSeconds 30
                } else {
                    $qacExitCode = Complete-NavigatorQacManagedQemu -Run $qacRun -WaitSeconds 5
                }
                if ($qacExitCode -ne 0) { throw "QAC acceptance run exited $qacExitCode. See $qacStderrLog" }
            } finally {
                Wait-NavigatorSmokeFileUnlock -LiteralPath $ramdiskImage
                Start-Sleep -Milliseconds 300
            }
        } else {
            $proc = Start-Process -FilePath $qemu -ArgumentList $args -PassThru -WindowStyle Hidden
            try {
                $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
                while (-not $proc.HasExited -and (Get-Date) -lt $deadline) {
                    Start-Sleep -Milliseconds 500
                    if (Test-Path $serialLog) {
                        $partial = Get-Content $serialLog -Raw
                        if ($null -eq $partial) { $partial = "" }
                        if ($partial.Contains("[NAVIGATOR-SMOKE] result=PASS") -or
                            $partial.Contains("[NAVIGATOR-SMOKE] result=FAIL")) {
                            break
                        }
                    }
                }
                if (-not $proc.HasExited) {
                    Stop-Process -Id $proc.Id -Force
                    Wait-Process -Id $proc.Id -Timeout 5 -ErrorAction SilentlyContinue
                }
            } finally {
                Wait-NavigatorSmokeFileUnlock -LiteralPath $ramdiskImage
                Start-Sleep -Milliseconds 300
            }
        }

        $output = if (Test-Path $serialLog) { Get-Content $serialLog -Raw } else { "" }
        if ($output.Contains("[NAVIGATOR-SMOKE] result=PASS") -or
            $output.Contains("[NAVIGATOR-SMOKE] result=FAIL")) {
            break
        }

        if ($attempt -lt 2) {
            Write-Host "Kernel Navigator smoke scenario '$ScenarioName' produced no terminal smoke marker; retrying once..."
        }
    }

    return [pscustomobject]@{
        Name = $ScenarioName
        SerialLog = $serialLog
        Output = $output
    }
    } finally {
        Exit-NavigatorQemuExclusiveAdmission
    }
}

function New-NavigatorOversizedCaBundleFixture {
    $fixturePath = Join-Path $LogDir "navigator-oversized-ca-bundle-$stamp.pem"
    $seed = Get-Content -Raw $validatedCaFixture
    $builder = New-Object System.Text.StringBuilder
    while ($builder.Length -le (540KB)) {
        [void]$builder.Append($seed)
    }
    [System.IO.File]::WriteAllText($fixturePath, $builder.ToString(), [System.Text.Encoding]::ASCII)
    return $fixturePath
}

function Get-NavigatorKernelSmokeCaManifest {
    param([AllowNull()][string]$LiteralPath)

    if ([string]::IsNullOrWhiteSpace($LiteralPath)) {
        return $null
    }
    if (-not (Test-Path -LiteralPath $LiteralPath -PathType Leaf)) {
        return $null
    }

    return (Get-Content -LiteralPath $LiteralPath -Raw | ConvertFrom-Json)
}

function Add-NavigatorKernelSmokeRealPublicProbeManifestLines {
    param(
        [Parameter(Mandatory = $true)][string]$SerialLogPath,
        [Parameter(Mandatory = $true)][string]$Output,
        [AllowNull()]$StageInfo
    )

    $manifest = if ($StageInfo) { $StageInfo.ProductionManifest } else { $null }
    $lines = @()
    if ($null -eq $manifest) {
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_manifest_present=no"
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_sha256=(not-available)"
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_type=(not-available)"
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_root_count=(not-available)"
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_production_ready=no"
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_test_only=(not-available)"
    } else {
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_manifest_present=yes"
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_sha256=$($manifest.sha256)"
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_type=$($manifest.bundle_type)"
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_root_count=$($manifest.root_count)"
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_production_ready=$($manifest.production_ready)"
        $lines += "[NAVIGATOR-SMOKE] https.case.real_public_probe.trust_bundle_test_only=$($manifest.test_only)"
    }

    Add-Content -LiteralPath $SerialLogPath -Value $lines
    $suffix = ($lines -join [Environment]::NewLine) + [Environment]::NewLine
    return $Output + $suffix
}

function Wait-NavigatorSmokeFileUnlock {
    param(
        [Parameter(Mandatory = $true)][string]$LiteralPath,
        [int]$TimeoutMilliseconds = 10000
    )

    if (-not (Test-Path -LiteralPath $LiteralPath)) {
        return
    }

    $deadline = (Get-Date).AddMilliseconds($TimeoutMilliseconds)
    do {
        try {
            $stream = [System.IO.File]::Open($LiteralPath,
                [System.IO.FileMode]::Open,
                [System.IO.FileAccess]::ReadWrite,
                [System.IO.FileShare]::None)
            $stream.Dispose()
            return
        } catch {
            Start-Sleep -Milliseconds 200
        }
    } while ((Get-Date) -lt $deadline)

    throw "Timed out waiting for file unlock: $LiteralPath"
}

function Test-NavigatorKernelSmokeOutput {
    param(
        [Parameter(Mandatory = $true)][string]$Output,
        [Parameter(Mandatory = $true)][string[]]$Contains,
    [AllowNull()][hashtable]$RegexChecks
    )

    # Serial output can interleave the periodic kernel heartbeat between two
    # Navigator puts. Remove only that bounded diagnostic record so checks
    # continue to validate the actual Navigator line content.
    $normalizedOutput = $Output -replace '\[KERNEL-HEARTBEAT\][^\r\n]*(?:\r?\n)?', ''
    $missing = @()
    foreach ($check in $Contains) {
        if (-not $normalizedOutput.Contains($check)) {
            $missing += $check
        }
    }
    if ($RegexChecks) {
        foreach ($pattern in $RegexChecks.Keys) {
            if (-not [regex]::IsMatch($normalizedOutput, $pattern)) {
                $missing += $RegexChecks[$pattern]
            }
        }
    }
    return $missing
}

function Test-NavigatorKernelSmokeTlsClientHelloEvidence {
    param(
        [Parameter(Mandatory = $true)][string]$HttpsLogPath
    )

    if (-not (Test-Path -LiteralPath $HttpsLogPath -PathType Leaf)) {
        return @("TLS clienthello evidence log is missing: $HttpsLogPath")
    }
    $output = Get-Content -LiteralPath $HttpsLogPath -Raw
    $missing = @()
    if (-not [regex]::IsMatch($output, 'TLS clienthello metadata .*real_suite_count=[1-9][0-9]* .*scsv_only=no .*canonical_offer=yes')) {
        $missing += "TLS clienthello must contain a real canonical suite offer and must not be SCSV-only."
    }
    if (-not [regex]::IsMatch($output, 'TLS handshake ok .*protocol=TLSv1\.2 .*fixture_suite_contract=yes')) {
        $missing += "TLS fixture handshake must negotiate TLS 1.2 with a canonical contract suite."
    }
    return $missing
}

function Merge-CheckMaps {
    param(
        [Parameter(Mandatory = $true)][hashtable]$Base,
        [AllowNull()][hashtable]$Extra
    )

    $merged = @{}
    foreach ($key in $Base.Keys) {
        $merged[$key] = $Base[$key]
    }
    if ($Extra) {
        foreach ($key in $Extra.Keys) {
            $merged[$key] = $Extra[$key]
        }
    }
    return $merged
}

function Test-NavigatorKernelSmokeProductionPolicy {
    param($Scenario)

    $policyText = [string]$Scenario.HttpsPolicy
    return $policyText -match '(?im)^\s*controlled-qualification\s*$'
}

function Test-NavigatorKernelSmokeRealPublicProbeOutput {
    param(
        [Parameter(Mandatory = $true)][string]$Output,
        [Parameter(Mandatory = $true)][string]$Target,
        [bool]$RequireSuccess
    )

    $missing = @()
    $targetHost = $null
    try {
        $targetHost = ([Uri]$Target).Host
    } catch {
        $targetHost = $null
    }
    foreach ($check in @(
        "[NAVIGATOR-SMOKE] https.case.real_public_probe.enabled=yes",
        "[NAVIGATOR-SMOKE] https.case.real_public_probe.required=$(if ($RequireSuccess) { 'yes' } else { 'no' })",
        "[NAVIGATOR-SMOKE] https.case.real_public_probe.target=$Target",
        "[NAVIGATOR-SMOKE] https.case.real_public_probe.public_ca_bundle_source=",
        "[NAVIGATOR-SMOKE] https.case.real_public_probe.public_ca_bytes=",
        "[NAVIGATOR-SMOKE] https.case.real_public_probe.public_ca_parsed_certs=",
        "[NAVIGATOR-SMOKE] https.case.real_public_probe.runtime_manifest_present=",
        "[NAVIGATOR-SMOKE] https.case.real_public_probe.runtime_manifest_hash_match=",
        "[NAVIGATOR-SMOKE] https.case.real_public_probe.runtime_manifest_bundle_type=",
        "[NAVIGATOR-SMOKE] https.case.real_public_probe.plaintext_fallback=no"
    )) {
        if (-not $Output.Contains($check)) {
            $missing += $check
        }
    }

    $resultMatch = [regex]::Match($Output, '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.result=(PASS|SKIP|FAIL)')
    if (-not $resultMatch.Success) {
        $probeStarted =
            $Output.Contains("[NAVIGATOR-SMOKE] https.case.real_public_probe.attempted=yes") -and
            (($targetHost -and $Output.Contains("[DNS] Cached: $targetHost ->")) -or
             $Output.Contains("[VFS] Opened: /config/navigator/RPUBURL.TXT"))
        if ($probeStarted -and -not $RequireSuccess) {
            return [pscustomobject]@{
                Missing = @()
                Result = "SKIP"
            }
        }
        $missing += "[NAVIGATOR-SMOKE] https.case.real_public_probe.result=<PASS|SKIP|FAIL>"
        return [pscustomobject]@{
            Missing = $missing
            Result = $null
        }
    }

    $result = $resultMatch.Groups[1].Value
    switch ($result) {
        "PASS" {
            $passPatterns = @(
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.attempted=yes',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.public_trust_ready=yes',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.trust_bundle_manifest_present=yes',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.trust_bundle_sha256=[0-9a-f]{64}',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.trust_bundle_type=production-public-probe-merged',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.trust_bundle_root_count=[1-9][0-9]*',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.trust_bundle_production_ready=yes',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.trust_bundle_test_only=no',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.runtime_manifest_present=yes',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.runtime_manifest_hash_match=yes',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.runtime_manifest_bundle_type=production-public-probe-merged',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.runtime_manifest_production_ready=yes',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.runtime_manifest_test_only=no',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.runtime_manifest_root_count=[1-9][0-9]*',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.runtime_manifest_sha256=[0-9a-f]{64}',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.transport_selection=PolicyValidatedTlsHttps',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.tls_status=Success',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.dns_result=PASS',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.tcp_result=PASS',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.tls_result=PASS',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.tls_validated=yes',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.certificate_validation_result=PASS',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.hostname_validated=yes',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.hostname_validation_result=PASS',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.verify_flags=0',
                '\[NAVIGATOR-SMOKE\] tls_prereq\.secure_rng_initialized=yes',
                '\[NAVIGATOR-SMOKE\] tls_prereq\.secure_rng_source=(?!none).+',
                '\[NAVIGATOR-SMOKE\] tls_prereq\.secure_rng_fill_requests=[1-9][0-9]*',
                '\[NAVIGATOR-SMOKE\] tls_prereq\.psa_rng_requests=[1-9][0-9]*',
                '\[NAVIGATOR-SMOKE\] tls_prereq\.psa_rng_successes=[1-9][0-9]*',
                '\[NAVIGATOR-SMOKE\] tls_prereq\.psa_rng_insufficient_entropy_failures=0',
                '\[NAVIGATOR-SMOKE\] tls_prereq\.psa_rng_hardware_failures=0',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.tls_tcp_connect_attempts=[1-9][0-9]*',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.source_type=https',
                '\[NAVIGATOR-8K\] handoff\.entry=yes',
                '\[NAVIGATOR-8K\] handoff\.result=accepted:html-document',
                '\[NAVIGATOR-8K\] body\.completion=complete',
                '\[NAVIGATOR-8K\] body\.buffer_valid=yes',
                '\[NAVIGATOR-8K\] body\.null_terminated=yes',
                '\[NAVIGATOR-8K\] parser\.invoked=yes',
                '\[NAVIGATOR-8K\] parser\.input_bytes=[1-9][0-9]*',
                '\[NAVIGATOR-8K\] parser\.completed=yes',
                '\[NAVIGATOR-8K\] document\.created=yes',
                '\[NAVIGATOR-8K\] document\.count=[1-9][0-9]*',
                '\[NAVIGATOR-8K\] document\.block_count=[1-9][0-9]*',
                '\[NAVIGATOR-8K\] layout\.block_count=[1-9][0-9]*',
                '\[NAVIGATOR-8K\] document\.title=(?!\(none\)).+',
                '\[NAVIGATOR-8K\] document\.visible_text=(?!\(none\)).+',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.header_cap_hit=(yes|no)',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.body_cap_hit=(yes|no)',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.downgrade_blocked=(yes|no)',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.tls_succeeded_before_content_failure=(yes|no)',
                '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.unsupported_reason=.*'
            )
            foreach ($pattern in $passPatterns) {
                if (-not [regex]::IsMatch($Output, $pattern)) {
                    $missing += $pattern
                }
            }
        }
        "SKIP" {
            if ($RequireSuccess) {
                $missing += "Real public HTTPS probe was required but reported SKIP."
            }
            if (-not [regex]::IsMatch($Output, '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.attempted=(yes|no)')) {
                $missing += "[NAVIGATOR-SMOKE] https.case.real_public_probe.attempted=<yes|no>"
            }
            if (-not [regex]::IsMatch($Output, '\[NAVIGATOR-SMOKE\] https\.case\.real_public_probe\.skip_reason=(?!\(none\)).+')) {
                $missing += "[NAVIGATOR-SMOKE] https.case.real_public_probe.skip_reason=<probe blocker>"
            }
        }
        "FAIL" {
            $missing += "Real public HTTPS probe reported FAIL."
        }
    }

    return [pscustomobject]@{
        Missing = $missing
        Result = $result
    }
}

function Get-NavigatorKernelSmokePolicyHost {
    param($Scenario)

    if ($Scenario.PolicyHost) {
        return [string]$Scenario.PolicyHost
    }
    if (Test-NavigatorKernelSmokeProductionPolicy -Scenario $Scenario) {
        return "prod.guidexos.test"
    }
    return "dev.guidexos.test"
}

function Get-NavigatorKernelSmokePolicyCertPair {
    param($Scenario)

    if ($Scenario.PolicyTlsCert -and $Scenario.PolicyTlsKey) {
        return @([string]$Scenario.PolicyTlsCert, [string]$Scenario.PolicyTlsKey)
    }

    $policyHost = Get-NavigatorKernelSmokePolicyHost -Scenario $Scenario
    if ($policyHost -eq "prod.guidexos.test") {
        if ($Scenario.HttpsFaultMode -eq "untrusted-root") {
            return @($untrustedPolicyProdHttpsCert, $untrustedPolicyProdHttpsKey)
        }
        if ($Scenario.HttpsFaultMode -eq "expired-cert") {
            return @($expiredPolicyProdHttpsCert, $expiredPolicyProdHttpsKey)
        }
        return @($policyProdHttpsCert, $policyProdHttpsKey)
    }

    if ($Scenario.HttpsFaultMode -eq "untrusted-root") {
        return @($untrustedPolicyDevHttpsCert, $untrustedPolicyDevHttpsKey)
    }
    return @($policyDevHttpsCert, $policyDevHttpsKey)
}

function Get-NavigatorKernelSmokePublicPilotHost {
    param($Scenario)

    if ($Scenario.PublicPilotHost) {
        return [string]$Scenario.PublicPilotHost
    }
    return "public-pilot.guidexos.test"
}

function Get-NavigatorKernelSmokePublicPilotCertPair {
    param($Scenario)

    return @($publicPilotHttpsCert, $publicPilotHttpsKey)
}

$realPublicProbeEnabled = Test-NavigatorSmokeEnvFlag ([Environment]::GetEnvironmentVariable("GXOS_NAVIGATOR_SMOKE_ENABLE_REAL_PUBLIC_HTTPS", "Process"))
$realPublicProbeRequired = Test-NavigatorSmokeEnvFlag ([Environment]::GetEnvironmentVariable("GXOS_NAVIGATOR_SMOKE_REQUIRE_REAL_PUBLIC_HTTPS", "Process"))
if ($realPublicProbeRequired) {
    $realPublicProbeEnabled = $true
}
$realPublicProbeTarget = [Environment]::GetEnvironmentVariable("GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_URL", "Process")
if ([string]::IsNullOrWhiteSpace($realPublicProbeTarget)) {
    $realPublicProbeTarget = [Environment]::GetEnvironmentVariable("GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_TARGET", "Process")
}
if ([string]::IsNullOrWhiteSpace($realPublicProbeTarget)) {
    $realPublicProbeTarget = "https://sha256.badssl.com/"
} else {
    $realPublicProbeTarget = $realPublicProbeTarget.Trim()
}
$realPublicProbeCaBundleSource = [Environment]::GetEnvironmentVariable("GXOS_NAVIGATOR_SMOKE_REAL_PUBLIC_HTTPS_CA_BUNDLE_SOURCE", "Process")
if (-not [string]::IsNullOrWhiteSpace($realPublicProbeCaBundleSource)) {
    $realPublicProbeCaBundleSource = $realPublicProbeCaBundleSource.Trim()
}

$commonChecks = @(
    "[NAVIGATOR-SMOKE] BEGIN",
    "[NAVIGATOR] throbber_animation=passive_elapsed_time",
    "[DESKTOP] cooperative_ui_pump=input+render",
    "[NAVIGATOR-SMOKE] registered=true",
    "[NAVIGATOR-SMOKE] runtime.mode=bare-metal/kernel",
    "[NAVIGATOR-SMOKE] launch.path=AppManager::registerApp -> NavigatorApp::create",
    "[NAVIGATOR-SMOKE] capability.http=enabled numeric IPv4 and hostname HTTP/1.1 GET/POST with redirects/chunked",
    "[NAVIGATOR-SMOKE] capability.http_transport=shared HttpByteStream policy layer (PlainTcpHttp + LocalAllowlistedTlsHttps + PolicyValidatedTlsHttps)",
    "[NAVIGATOR-SMOKE] capability.tls_policy_layer=shared HttpByteStream transport policy layer selects plain TCP HTTP, local allowlisted Mbed TLS, or explicit controlled qualification; public HTTPS remains disabled pending signature-verified release approval, plaintext fallback stays disabled, and policy defaults fail-closed",
    "[NAVIGATOR-SMOKE] tls_prereq.rng_quality=Secure",
    "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_status=Plausible",
    "[NAVIGATOR-SMOKE] tls_prereq.hostname_validation_available=yes",
    "[NAVIGATOR-SMOKE] tls_smoke.result=PASS",
    "[NAVIGATOR-SMOKE] tls_smoke.tls_backend=mbedtls",
    "[NAVIGATOR-SMOKE] tls_smoke.evidence_lane=kernel_local_fixture",
    "[NAVIGATOR-SMOKE] tls_smoke.tls_suite_contract=explicit_bounded",
    "[NAVIGATOR-SMOKE] tls_smoke.contract_negative.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.result=PASS",
    "[NAVIGATOR-SMOKE] tls_smoke.failure.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.local_scope_block.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.direct_unsupported.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.redirect_public_unsupported.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.policy_scope_redirect_block.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_decision.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_fixture.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_redirect.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_downgrade.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_html_200.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_parser_stack.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_text_200.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_404.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_500.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_download.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_gzip.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_gzip_chunked.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_br.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_deflate.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_redirect_relative.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_redirect_absolute.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_redirect_loop.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_large_body.result=PASS",
    "[NAVIGATOR-SMOKE] https.case.compat_large_headers.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.basic.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.request_headers.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.request_headers_redirect.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.relative_redirect.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.absolute_redirect.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.hostname_basic.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.hostname_redirect.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.redirect_loop.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.chunked.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.stream_split_content_length.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.stream_split_chunked.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.stream_connection_close.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.missing_404.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.gzip.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.gzip_chunked.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.deflate.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.negotiated_gzip.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.negotiated_deflate.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.negotiated_identity.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.negotiated_br.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.image_relative.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.image_jpeg.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.image_jpeg_chunked.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.image_jpeg_compressed.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.image_absolute.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.image_redirect.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.image_chunked.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.image_compressed.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.image_nonpng.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.hostname_image_relative.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.forms_post.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.forms_get.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.forms_post_redirect_303.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.forms_post_redirect_307.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.forms_post_redirect_hostname.result=PASS",
    "[NAVIGATOR-SMOKE] result=PASS",
    "[NAVIGATOR-SMOKE] END"
)

$manifestBlockedChecks = @(
    $commonChecks | Where-Object {
        $_ -ne "[NAVIGATOR-SMOKE] tls_smoke.result=PASS" -and
        $_ -ne "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.result=PASS" -and
        $_ -ne "[NAVIGATOR-SMOKE] result=PASS"
    }
) + @(
    "[NAVIGATOR-SMOKE] tls_smoke.result=FAIL",
    "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.result=FAIL",
    "[NAVIGATOR-SMOKE] result=FAIL"
)

$commonRegexChecks = @{
    '\[NAVIGATOR-SMOKE\] tls_prereq\.wall_clock_epoch=[1-9][0-9]+' = "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_epoch=<positive Unix seconds>"
    '\[NAVIGATOR-SMOKE\] tls_prereq\.wall_clock_utc=20[2-9][0-9]-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z' = "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_utc=<plausible UTC date>"
    '\[NAVIGATOR-SMOKE\] tls_prereq\.tls_backend_status=(ReadyForLocalHandshake|CaMissing|CaParseFailed)' = "[NAVIGATOR-SMOKE] tls_prereq.tls_backend_status=<expected backend status>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_html_200\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_html_200.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_text_200\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_text_200.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_404\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_404.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_500\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_500.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_download\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_download.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_gzip\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_gzip.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_gzip_chunked\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_gzip_chunked.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_br\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_br.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_deflate\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_deflate.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_redirect_relative\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_redirect_relative.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_redirect_absolute\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_redirect_absolute.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_redirect_loop\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_redirect_loop.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_large_body\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_large_body.enabled=<yes|no>"
    '\[NAVIGATOR-SMOKE\] https\.case\.compat_large_headers\.enabled=(yes|no)' = "[NAVIGATOR-SMOKE] https.case.compat_large_headers.enabled=<yes|no>"
}

$clockUnavailableRegexChecks = @{}
foreach ($check in $commonRegexChecks.GetEnumerator()) {
    if ($check.Key -notmatch 'wall_clock_(epoch|utc)|tls_backend_status') {
        $clockUnavailableRegexChecks[$check.Key] = $check.Value
    }
}

$localTlsSuccessRegexChecks = @{
    '\[NAVIGATOR-SMOKE\] tls_smoke\.protocol=TLSv1\.[23]' = "[NAVIGATOR-SMOKE] tls_smoke.protocol=<TLSv1.2 or TLSv1.3>"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.cipher_suite=.+' = "[NAVIGATOR-SMOKE] tls_smoke.cipher_suite=<non-empty cipher suite>"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.tls_suite_contract_count=4' = "[NAVIGATOR-SMOKE] tls_smoke.tls_suite_contract_count=4"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.tls_suite_contract_real_count=4' = "[NAVIGATOR-SMOKE] tls_smoke.tls_suite_contract_real_count=4"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.tls_suite_contract_installed=yes' = "[NAVIGATOR-SMOKE] tls_smoke.tls_suite_contract_installed=yes"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.tls_clienthello_real_suite_count=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] tls_smoke.tls_clienthello_real_suite_count=<positive>"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.tls_clienthello_scsv_only=no' = "[NAVIGATOR-SMOKE] tls_smoke.tls_clienthello_scsv_only=no"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.tls_clienthello_contract_match=yes' = "[NAVIGATOR-SMOKE] tls_smoke.tls_clienthello_contract_match=yes"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.tls_negotiated_suite=.+' = "[NAVIGATOR-SMOKE] tls_smoke.tls_negotiated_suite=<non-empty suite>"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.verify_flags=0' = "[NAVIGATOR-SMOKE] tls_smoke.verify_flags=0"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.failure\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] tls_smoke.failure.verify_flags=<positive mismatch flags>"
}

$localTlsSelectedBlockedRegexChecks = @{
    '\[NAVIGATOR-SMOKE\] tls_smoke\.verify_flags=0' = "[NAVIGATOR-SMOKE] tls_smoke.verify_flags=0"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.failure\.verify_flags=0' = "[NAVIGATOR-SMOKE] tls_smoke.failure.verify_flags=0"
}

# A missing production trust profile is expected to block the selected
# controlled-qualification policy and to make trust-dependent local TLS
# checks fail closed. Keep the overall Navigator failure visible while
# classifying the trust-policy assertions independently.
$missingTrustProfileChecks = @($commonChecks | Where-Object {
    $_ -ne "[NAVIGATOR-SMOKE] tls_smoke.result=PASS" -and
    $_ -ne "[NAVIGATOR-SMOKE] tls_smoke.failure.result=PASS" -and
    $_ -ne "[NAVIGATOR-SMOKE] result=PASS"
}) + @(
    "[NAVIGATOR-SMOKE] tls_smoke.result=FAIL",
    "[NAVIGATOR-SMOKE] tls_smoke.failure.result=FAIL",
    "[NAVIGATOR-SMOKE] tls_smoke.failure.error=Controlled TLS requires the selected fixture trust profile and a .guidexos.test host.",
    "[NAVIGATOR-SMOKE] result=FAIL",
    "[NAVIGATOR-SMOKE] https.case.policy_validated.plain_tcp_connect_attempts=0",
    "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_tcp_connect_attempts=0",
    "[NAVIGATOR-SMOKE] https.case.policy_validated.transport_selection=BlockedPolicy",
    "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_status=PolicyBlocked"
)
$missingTrustProfileRegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra @{
    '\[NAVIGATOR-SMOKE\] tls_smoke\.failure\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] tls_smoke.failure.verify_flags=<positive fail-closed certificate flags>"
}
$missingTrustProfileRegexChecks.Remove('\[NAVIGATOR-SMOKE\] tls_smoke\.failure\.verify_flags=0')

$localTlsExplicitPolicyTrustMismatchRegexChecks = @{
    '\[NAVIGATOR-SMOKE\] tls_smoke\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] tls_smoke.verify_flags=<positive failure flags>"
    '\[NAVIGATOR-SMOKE\] tls_smoke\.failure\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] tls_smoke.failure.verify_flags=<positive mismatch flags>"
    '\[NAVIGATOR-SMOKE\] https\.case\.redirect_allowlisted\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.verify_flags=<positive failure flags>"
}

$publicPilotDisabledChecks = @(
    "[NAVIGATOR-SMOKE] https.case.public_pilot_decision.enabled=no",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_fixture.enabled=no",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_redirect.enabled=no",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_downgrade.enabled=no"
)

$publicPilotEnabledChecks = @(
    "[NAVIGATOR-SMOKE] https.case.public_pilot_decision.enabled=yes",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_decision.transport_selection=PolicyValidatedTlsHttps",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_decision.reason=ProductionValidated arbitrary-origin HTTPS matched.",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_fixture.enabled=yes",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_fixture.http_status=200",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_fixture.tls_tcp_connect_attempts=1",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_fixture.verify_flags=0",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_fixture.sni_host=public-pilot.guidexos.test",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_fixture.transport_selection=PolicyValidatedTlsHttps",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_fixture.tls_status=Success",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_redirect.enabled=yes",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_redirect.http_status=200",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_redirect.redirect_count=1",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_redirect.plain_tcp_connect_attempts=1",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_redirect.tls_tcp_connect_attempts=1",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_redirect.transport_selection=PolicyValidatedTlsHttps",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_redirect.tls_status=Success",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_downgrade.enabled=yes",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_downgrade.redirect_count=1",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_downgrade.plain_tcp_connect_attempts=0",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_downgrade.tls_tcp_connect_attempts=1",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_downgrade.transport_selection=BlockedPolicy",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_downgrade.tls_status=PolicyBlocked",
    "[NAVIGATOR-SMOKE] https.case.public_pilot_downgrade.error=HTTPS downgrade redirect blocked",
    "[NAVIGATOR-SMOKE] http.case.real_public_https_png_resource.result=PASS",
    "[NAVIGATOR-SMOKE] http.case.real_public_https_jpeg_resource.result=PASS"
)

$realPublicProbeDisabledChecks = @(
    "[NAVIGATOR-SMOKE] https.case.real_public_probe.enabled=no",
    "[NAVIGATOR-SMOKE] https.case.real_public_probe.required=no",
    "[NAVIGATOR-SMOKE] https.case.real_public_probe.target=https://sha256.badssl.com/",
    "[NAVIGATOR-SMOKE] https.case.real_public_probe.attempted=no",
    "[NAVIGATOR-SMOKE] https.case.real_public_probe.skip_reason=Opt-in real public HTTPS probe is disabled.",
    "[NAVIGATOR-SMOKE] https.case.real_public_probe.plaintext_fallback=no",
    "[NAVIGATOR-SMOKE] https.case.real_public_probe.result=SKIP"
)

$oversizedCaFixture = New-NavigatorOversizedCaBundleFixture

$scenarioDefinitions = @(
    [pscustomobject]@{
        Name = "no_policy"
        HttpsPolicy = $null
        HttpsFaultMode = $null
        UseSmokeFixture = $true
        UserCaSource = $null
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_fixture=smoke-only",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=SmokeFixtureTrust",
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=None",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=LocalSmokeOnly",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_config_source=default-safe policy (no /config/navigator/https-policy.txt)",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_error=(none)",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_reason=Public HTTPS pilot is disabled while the smoke-only trust fixture is active.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_production_ready=no",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra (Merge-CheckMaps -Base $localTlsSuccessRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] tls_prereq\.root_ca_bytes=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] tls_prereq.root_ca_bytes=<positive bytes>"
            '\[NAVIGATOR-SMOKE\] vfs\.system_block_device=[0-9]+' = "[NAVIGATOR-SMOKE] vfs.system_block_device=<numeric block device>"
            '\[NAVIGATOR-SMOKE\] vfs\.certs_block_device=[0-9]+' = "[NAVIGATOR-SMOKE] vfs.certs_block_device=<numeric block device>"
            '\[NAVIGATOR-SMOKE\] vfs\.certs_file_read_bytes=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] vfs.certs_file_read_bytes=<positive bytes>"
        })
    },
    [pscustomobject]@{
        Name = "invalid_policy"
        HttpsPolicy = "definitely-invalid"
        HttpsFaultMode = $null
        UseSmokeFixture = $true
        UserCaSource = $null
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=None",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=LocalSmokeOnly",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_config_source=default-safe policy (no /config/navigator/https-policy.txt)",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_error=HTTPS policy config is invalid; falling back to the default-safe policy.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsSuccessRegexChecks
    },
    [pscustomobject]@{
        Name = "user_dev_missing_ca"
        HttpsPolicy = "user-trust-dev-mode"
        HttpsFaultMode = $null
        UseSmokeFixture = $true
        UserCaSource = $null
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/config/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_status=Missing",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=None",
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=None",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=UserTrustStoreDevMode",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_config_source=VFS config file /config/navigator/https-policy.txt",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=User/dev HTTPS policy requires /config/certs/ca-bundle.pem.",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsSelectedBlockedRegexChecks
    },
    [pscustomobject]@{
        Name = "user_dev_malformed_ca"
        HttpsPolicy = "user-trust-dev-mode"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $malformedCaFixture
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/config/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_status=Invalid",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_parse_status=NotAttempted",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_detail=Root CA bundle does not look like a PEM certificate bundle.",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=UserProvidedTrustStore",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=UserTrustStoreDevMode",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=Root CA bundle does not look like a PEM certificate bundle.",
            "[NAVIGATOR-SMOKE] tls_readiness=no"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsSelectedBlockedRegexChecks
    },
    [pscustomobject]@{
        Name = "user_dev_empty_ca"
        HttpsPolicy = "user-trust-dev-mode"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $emptyCaFixture
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/config/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_status=Invalid",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_detail=Root CA bundle is empty.",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=UserProvidedTrustStore",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=UserTrustStoreDevMode",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=Root CA bundle is empty.",
            "[NAVIGATOR-SMOKE] tls_readiness=no"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsSelectedBlockedRegexChecks
    },
    [pscustomobject]@{
        Name = "user_dev_oversized_ca"
        HttpsPolicy = "user-trust-dev-mode"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $oversizedCaFixture
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/config/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_status=TooLarge",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_detail=Root CA bundle exceeds the 512 KiB safety cap.",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=UserProvidedTrustStore",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=UserTrustStoreDevMode",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=Root CA bundle exceeds the 512 KiB safety cap.",
            "[NAVIGATOR-SMOKE] tls_readiness=no"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsSelectedBlockedRegexChecks
    },
    [pscustomobject]@{
        Name = "user_dev_policy"
        HttpsPolicy = "user-trust-dev-mode"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $validatedCaFixture
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/config/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_fixture=normal",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=UserProvidedTrustStore",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source_detail=User-provided trust store loaded from /config/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_path=/config/certs/ca-bundle.manifest",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_status=Loaded",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_present=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_bundle_type=user-dev",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_hash_match=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_production_ready=no",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_test_only=no",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_public_ready=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=None",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=UserTrustStoreDevMode",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=UserTrustStoreDevMode",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_config_source=VFS config file /config/navigator/https-policy.txt",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_error=(none)",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_reason=Public HTTPS pilot is unavailable in UserTrustStoreDevMode.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_production_ready=no",
            "[NAVIGATOR-SMOKE] tls_readiness=yes",
            "[NAVIGATOR-SMOKE] tls_readiness_blocker=(none)",
            "[NAVIGATOR-SMOKE] tls_smoke.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.fault_mode=None",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.transport_selection=PolicyValidatedTlsHttps",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_backend=mbedtls",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.evidence_lane=kernel_local_fixture",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_suite_contract=explicit_bounded",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_suite_contract_count=4",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_suite_contract_real_count=4",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_suite_contract_installed=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_clienthello_scsv_only=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_clienthello_contract_match=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.certificate_validated=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.hostname_validated=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.enabled=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.fault_mode=None",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.transport_selection=PolicyValidatedTlsHttps",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.enabled=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.enabled=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.fault_mode=None",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.final_url=http://10.0.2.2:8080/navigator-smoke/insecure-downgrade",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.redirect_count=1",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.plain_tcp_connect_attempts=0",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.tls_tcp_connect_attempts=1",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.transport_selection=BlockedPolicy",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.tls_status=PolicyBlocked",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.error=HTTPS downgrade redirect blocked",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra (Merge-CheckMaps -Base $localTlsExplicitPolicyTrustMismatchRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] tls_prereq\.root_ca_bytes=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] tls_prereq.root_ca_bytes=<positive bytes>"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.root_ca_manifest_sha256=[0-9a-f]{64}' = "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_sha256=<64 hex>"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.root_ca_computed_sha256=[0-9a-f]{64}' = "[NAVIGATOR-SMOKE] tls_prereq.root_ca_computed_sha256=<64 hex>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.protocol=TLSv1\.[23]' = "[NAVIGATOR-SMOKE] https.case.policy_validated.protocol=<TLSv1.2 or TLSv1.3>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.cipher_suite=.+' = "[NAVIGATOR-SMOKE] https.case.policy_validated.cipher_suite=<non-empty cipher suite>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.http_status=200' = "[NAVIGATOR-SMOKE] https.case.policy_validated.http_status=200"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.content_type=(text/html|text/plain)' = "[NAVIGATOR-SMOKE] https.case.policy_validated.content_type=<HTML or text>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.body_bytes=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated.body_bytes=<positive>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.parsed_blocks=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated.parsed_blocks=<positive>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.tls_clienthello_real_suite_count=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_clienthello_real_suite_count=<positive>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.tls_negotiated_suite=.+' = "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_negotiated_suite=<non-empty suite>"
        })
    },
    [pscustomobject]@{
        Name = "user_dev_manifest_hash_mismatch"
        HttpsPolicy = "user-trust-dev-mode"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $validatedCaFixture
        UserManifestMode = "hash-mismatch"
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $manifestBlockedChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/config/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=UserProvidedTrustStore",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_status=Loaded",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_present=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_hash_match=no",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_error=CA bundle manifest sha256 does not match the loaded PEM bytes.",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_readiness_blocker=CA bundle manifest sha256 does not match the loaded PEM bytes.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=UserTrustStoreDevMode",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=CA bundle manifest sha256 does not match the loaded PEM bytes.",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] tls_smoke.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=CertificateVerifyFailed"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsExplicitPolicyTrustMismatchRegexChecks
    },
    [pscustomobject]@{
        Name = "user_dev_untrusted_root"
        HttpsPolicy = "user-trust-dev-mode"
        HttpsFaultMode = "untrusted-root"
        UseSmokeFixture = $false
        UserCaSource = $validatedCaFixture
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=UntrustedRoot",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=UserTrustStoreDevMode",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_readiness=yes",
            "[NAVIGATOR-SMOKE] tls_smoke.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.fault_mode=UntrustedRoot",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.fault_mode=UntrustedRoot",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.fault_mode=UntrustedRoot",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra (Merge-CheckMaps -Base $localTlsExplicitPolicyTrustMismatchRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated.verify_flags=<positive failure flags>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated_redirect\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.verify_flags=<positive failure flags>"
        })
    },
    [pscustomobject]@{
        Name = "production_missing_ca_user_only"
        HttpsPolicy = "controlled-qualification"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $validatedCaFixture
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_status=Missing",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=None",
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=None",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=Controlled qualification requires a non-smoke bundle at /certs/ca-bundle.pem.",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsSelectedBlockedRegexChecks
    },
    [pscustomobject]@{
        Name = 'production_name_constraints_allowed'
        HttpsPolicy = 'controlled-qualification'
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $navhttps19AllowedRoot
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        PolicyHost = 'prod.guidexos.test'
        PolicyTlsCert = $navhttps19AllowedServerCert
        PolicyTlsKey = $navhttps19AllowedServerKey
        Checks = $commonChecks + @(
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_status=Loaded',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_parse_status=Parsed',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_pem_blocks=1',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_parsed_certs=1',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_status=Loaded',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_hash_match=yes',
            '[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=ProductionRootStore',
            '[NAVIGATOR-SMOKE] tls_prereq.trust_store_public_ready=no',
            '[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=ControlledQualification',
            '[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=yes',
            '[NAVIGATOR-SMOKE] tls_readiness=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.transport_selection=PolicyValidatedTlsHttps',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.tls_status=Success',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.http_status=200',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.certificate_validated=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.hostname_validated=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.verify_flags=0',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.body_bounded=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.expected_content=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS',
            '[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.plain_tcp_connect_attempts=0',
            '[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.result=PASS'
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] tls_prereq\.root_ca_bytes=[1-9][0-9]*' = '[NAVIGATOR-SMOKE] tls_prereq.root_ca_bytes=<positive bytes>'
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.body_bytes=[1-9][0-9]*' = '[NAVIGATOR-SMOKE] https.case.policy_validated.body_bytes=<positive bounded byte count>'
        }
    },
    [pscustomobject]@{
        Name = 'production_navhttps19_original_violation'
        HttpsPolicy = 'controlled-qualification'
        HttpsFaultMode = 'name-constraints'
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $navhttps19ViolationRoot
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        PolicyHost = 'www.outside.example'
        PolicyTlsCert = $navhttps19ViolationServerCert
        PolicyTlsKey = $navhttps19ViolationServerKey
        Checks = $commonChecks + @(
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_status=Loaded',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_parse_status=Parsed',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_pem_blocks=1',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_parsed_certs=1',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_status=Loaded',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_hash_match=yes',
            '[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=ProductionRootStore',
            '[NAVIGATOR-SMOKE] tls_prereq.trust_store_public_ready=no',
            '[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=ControlledQualification',
            '[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=yes',
            '[NAVIGATOR-SMOKE] tls_readiness=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.fault_mode=NameConstraints',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.dns_used=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.dns_hostname=www.outside.example',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.dns_resolution_source=controlled-smoke-gateway-map',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.transport_selection=PolicyValidatedTlsHttps',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.tls_status=CertificateVerifyFailed',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.verify_flags=1048576',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.plain_tcp_connect_attempts=0',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.tls_tcp_connect_attempts=1',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS',
            '[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.plain_tcp_connect_attempts=0',
            '[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.tls_status=CertificateVerifyFailed',
            '[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.result=PASS'
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.dns_resolved_ip=(?:[0-9]{1,3}\.){3}[0-9]{1,3}' = '[NAVIGATOR-SMOKE] https.case.policy_validated.dns_resolved_ip=<IPv4 address>'
        }
    },
    [pscustomobject]@{
        Name = 'production_navhttps19_unsupported_uri'
        HttpsPolicy = 'controlled-qualification'
        HttpsFaultMode = 'name-constraints'
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $navhttps19UnsupportedRoot
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        PolicyHost = 'www.outside.example'
        PolicyTlsCert = $navhttps19UnsupportedServerCert
        PolicyTlsKey = $navhttps19UnsupportedServerKey
        Checks = $commonChecks + @(
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_status=Loaded',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_parse_status=Parsed',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_pem_blocks=1',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_parsed_certs=1',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_status=Loaded',
            '[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_hash_match=yes',
            '[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=ProductionRootStore',
            '[NAVIGATOR-SMOKE] tls_prereq.trust_store_public_ready=no',
            '[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=ControlledQualification',
            '[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=yes',
            '[NAVIGATOR-SMOKE] tls_readiness=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.fault_mode=NameConstraints',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.dns_used=yes',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.dns_hostname=www.outside.example',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.dns_resolution_source=controlled-smoke-gateway-map',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.transport_selection=PolicyValidatedTlsHttps',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.tls_status=CertificateVerifyFailed',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.verify_flags=1048576',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.plain_tcp_connect_attempts=0',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.tls_tcp_connect_attempts=1',
            '[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS',
            '[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.plain_tcp_connect_attempts=0',
            '[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.tls_status=CertificateVerifyFailed',
            '[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.result=PASS'
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.dns_resolved_ip=(?:[0-9]{1,3}\.){3}[0-9]{1,3}' = '[NAVIGATOR-SMOKE] https.case.policy_validated.dns_resolved_ip=<IPv4 address>'
        }
    },
    [pscustomobject]@{
        Name = "production_validated"
        HttpsPolicy = "controlled-qualification"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_fixture=normal",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=ProductionRootStore",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source_detail=Production root store loaded from /certs/ca-bundle.pem.",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_path=/certs/ca-bundle.manifest",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_status=Loaded",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_present=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_bundle_type=production-source",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_hash_match=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_production_ready=no",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_test_only=no",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_public_ready=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=None",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_config_source=VFS config file /config/navigator/https-policy.txt",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_error=(none)",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_reason=Public HTTPS remains disabled until authenticated release approval and security prerequisites are available.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_production_ready=no",
            "[NAVIGATOR-SMOKE] tls_readiness=yes",
            "[NAVIGATOR-SMOKE] tls_readiness_blocker=(none)",
            "[NAVIGATOR-SMOKE] http.active_cases=enabled",
            "[NAVIGATOR-SMOKE] https.required_cases.total=4",
            "[NAVIGATOR-SMOKE] https.required_cases.executed=4",
            "[NAVIGATOR-SMOKE] https.required_cases.passed=4",
            "[NAVIGATOR-SMOKE] https.required_cases.failed=0",
            "[NAVIGATOR-SMOKE] https.required_cases.blocked=0",
            "[NAVIGATOR-SMOKE] https.required_cases.skipped=0",
            "[NAVIGATOR-SMOKE] tls_smoke.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tcp_connect_result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.dns_used=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.dns_hostname=prod.guidexos.test",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.dns_resolved_ip=10.0.2.2",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.dns_resolution_source=controlled-smoke-gateway-map",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.fault_mode=None",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.transport_selection=PolicyValidatedTlsHttps",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.http_status=200",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.certificate_validated=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.hostname_validated=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.verify_flags=0",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.body_bounded=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.expected_content=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.enabled=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.fault_mode=None",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.transport_selection=PolicyValidatedTlsHttps",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.enabled=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.attempted=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.tcp_connect=success",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.validation=failure",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.hostname_validation=failure",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.enabled=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.fault_mode=None",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.final_url=http://10.0.2.2:8080/navigator-smoke/insecure-downgrade",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.redirect_count=1",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.plain_tcp_connect_attempts=0",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.tls_tcp_connect_attempts=1",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.transport_selection=BlockedPolicy",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.tls_status=PolicyBlocked",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.error=HTTPS downgrade redirect blocked",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra (Merge-CheckMaps -Base $localTlsExplicitPolicyTrustMismatchRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] tls_prereq\.root_ca_bytes=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] tls_prereq.root_ca_bytes=<positive bytes>"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.root_ca_manifest_sha256=[0-9a-f]{64}' = "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_sha256=<64 hex>"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.root_ca_computed_sha256=[0-9a-f]{64}' = "[NAVIGATOR-SMOKE] tls_prereq.root_ca_computed_sha256=<64 hex>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.body_bytes=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated.body_bytes=<positive bounded byte count>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.parsed_blocks=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated.parsed_blocks=<positive block count>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.protocol=TLSv1\.[23]' = "[NAVIGATOR-SMOKE] https.case.policy_validated.protocol=<TLSv1.2 or TLSv1.3>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.cipher_suite=.+' = "[NAVIGATOR-SMOKE] https.case.policy_validated.cipher_suite=<non-empty cipher suite>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated_wrong_host\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated_wrong_host.verify_flags=<positive rejection flags>"
        })
    },
    [pscustomobject]@{
        Name = "production_missing_manifest"
        HttpsPolicy = "controlled-qualification"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        ProductionManifestMode = "missing"
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $manifestBlockedChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=ProductionRootStore",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_status=Missing",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_present=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=CA bundle manifest not found at /certs/ca-bundle.manifest.",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_readiness_blocker=CA bundle manifest not found at /certs/ca-bundle.manifest.",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] tls_smoke.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=CertificateVerifyFailed"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsExplicitPolicyTrustMismatchRegexChecks
    },
    [pscustomobject]@{
        Name = "production_manifest_test_only"
        HttpsPolicy = "controlled-qualification"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        ProductionManifestMode = "test-only"
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $manifestBlockedChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=ProductionRootStore",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_status=Loaded",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_present=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_test_only=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=CA bundle manifest is marked test_only=yes; broader validated HTTPS remains fail-closed.",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_readiness_blocker=CA bundle manifest is marked test_only=yes; broader validated HTTPS remains fail-closed.",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] tls_smoke.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=CertificateVerifyFailed"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsExplicitPolicyTrustMismatchRegexChecks
    },
    [pscustomobject]@{
        Name = "production_manifest_hash_mismatch"
        HttpsPolicy = "controlled-qualification"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        ProductionManifestMode = "hash-mismatch"
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $manifestBlockedChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=ProductionRootStore",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_status=Loaded",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_present=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_hash_match=no",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_error=CA bundle manifest sha256 does not match the loaded PEM bytes.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=CA bundle manifest sha256 does not match the loaded PEM bytes.",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_readiness_blocker=CA bundle manifest sha256 does not match the loaded PEM bytes.",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] tls_smoke.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=CertificateVerifyFailed"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsExplicitPolicyTrustMismatchRegexChecks
    },
    [pscustomobject]@{
        Name = "public_pilot_candidate_blocked"
        HttpsPolicy = "public-pilot-candidate"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        TrustProfileMode = "normal"
        PublicPilotEnabled = $false
        PersistentNavigation = $true
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_fixture=normal",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=ProductionRootStore",
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=None",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=PublicPilotCandidate",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_reason=Trust profile is a review candidate; approval state and production_ready labels do not authorize public HTTPS.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_production_ready=no",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsExplicitPolicyTrustMismatchRegexChecks
    },
    [pscustomobject]@{
        Name = "navhttps24_g5_candidate_qualification"
        HttpsPolicy = "public-pilot-candidate"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        TrustProfileMode = "normal"
        PublicPilotEnabled = $false
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=ShippedRootCandidate",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_bundle_type=shipped-root-candidate",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_rotation_id=navhttps24-digicert-g5",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_root_count=1",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_hash_match=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_public_ready=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=PublicPilotCandidate",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_production_ready=no",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVHTTPS24-GUEST] transport=offline test_context=disabled-candidate-qualification",
            "[NAVHTTPS24-GUEST] candidate_root_sha256=018e13f0772532cf809bd1b17281867283fc48c6e13be9c69812854a490c1b05",
            "[NAVHTTPS24-GUEST] manifest_sha256=9b13087e2e8d49f18f6e6f97ed7727feb5d863d37ffc52e269d5f2e60f685c27",
            "[NAVHTTPS24-GUEST] profile_class=candidate",
            "[NAVHTTPS24-GUEST] time_assurance_scope=offline-certificate-validity-test-only;not-clock-evidence-or-authorization",
            "[NAVHTTPS24-GUEST] identity_and_integrity=PASS",
            "[NAVHTTPS24-GUEST] public_authorization_boundary=PASS",
            "[NAVHTTPS24-GUEST] case=valid-exact-g5-anchor-correct-hostname result=PASS verify_result=00000000 verify_flags=0x00000000 anchor_sha256=018e13f0772532cf809bd1b17281867283fc48c6e13be9c69812854a490c1b05",
            "[NAVHTTPS24-GUEST] case=wrong-hostname result=PASS",
            "[NAVHTTPS24-GUEST] case=expired-public-leaf result=PASS",
            "[NAVHTTPS24-GUEST] case=future-dated-public-leaf result=PASS",
            "[NAVHTTPS24-GUEST] case=missing-intermediate result=PASS",
            "[NAVHTTPS24-GUEST] case=modified-leaf-signature-synthetic result=PASS",
            "[NAVHTTPS24-GUEST] case=invalid-intermediate-signature-synthetic result=PASS",
            "[NAVHTTPS24-GUEST] case=incorrect-g3-anchor-for-exact-g5-path result=PASS",
            "[NAVHTTPS24-GUEST] case=cross-signed-alternate-with-exact-g5-anchor result=PASS",
            "[NAVHTTPS24-GUEST] case=cross-signed-alternate-with-explicit-g3-anchor result=PASS",
            "[NAVHTTPS24-GUEST] candidate_enabled=no production_approved=no public_https_enabled=no general_public_browsing=no plaintext_fallback=no",
            "[NAVHTTPS24-GUEST] result=PASS cases=10/10",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsExplicitPolicyTrustMismatchRegexChecks
    },
    [pscustomobject]@{
        Name = "persistent_navigation_scheduler"
        HttpsPolicy = "public-pilot-candidate"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        PublicPilotEnabled = $false
        PersistentNavigation = $true
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] persistent_navigation.enabled=yes",
            "[NAVIGATOR-PERSISTENT] mode=single_boot_single_navigator_instance",
            "[NAVIGATOR-POINTER-8U] window_registration=PASS",
            "[NAVIGATOR-POINTER-8U] stage=phase8u_B_middle",
            "[NAVIGATOR-POINTER-8U] stage=phase8u_C_bottom",
            "[NAVIGATOR-POINTER-8U] stage=phase8u_B_return",
            "[NAVIGATOR-POINTER-8U] stage=phase8u_A_final",
            "[NAVIGATOR-POINTER-8U] stage=phase8u_reuse_B",
            "[NAVIGATOR-PERSISTENT] public.sequence=NASA,Wikipedia,example.com,NASA",
            "[NAVIGATOR-PERSISTENT] deterministic.result=PASS",
            "[NAVIGATOR-PERSISTENT] scroll_stage_result stage=phase8u_A_initial result=PASS",
            "[NAVIGATOR-PERSISTENT] phase8u_B_middle.admission=PASS",
            "[NAVIGATOR-PERSISTENT] scroll_stage_result stage=phase8u_B_middle result=PASS",
            "[NAVIGATOR-PERSISTENT] phase8u_C_bottom.eviction=PASS",
            "[NAVIGATOR-PERSISTENT] scroll_stage_result stage=phase8u_C_bottom result=PASS",
            "[NAVIGATOR-PERSISTENT] scroll_stage_result stage=phase8u_B_return result=PASS",
            "[NAVIGATOR-PERSISTENT] phase8u_A_final.readmission_paint=PASS",
            "[NAVIGATOR-PERSISTENT] scroll_stage_result stage=phase8u_A_final result=PASS",
            "[NAVIGATOR-PERSISTENT] phase8u_cycle.result=PASS",
            "[NAVIGATOR-PERSISTENT] phase8u_tiny_reset active_images=0 active_bytes=0 evictions=0 readmissions=0 passes=0 result=PASS",
            "[NAVIGATOR-PERSISTENT] scroll_stage_result stage=phase8u_reuse_A result=PASS",
            "[NAVIGATOR-PERSISTENT] scroll_stage_result stage=phase8u_reuse_B result=PASS",
            "[NAVIGATOR-PERSISTENT] phase8u_reuse.result=PASS",
            "[NAVIGATOR-PERSISTENT] public.result=SKIP policy_disabled",
            "[NAVIGATOR-PERSISTENT] result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsExplicitPolicyTrustMismatchRegexChecks
    },
    [pscustomobject]@{
        Name = "production_trust_profile_missing"
        HttpsPolicy = "controlled-qualification"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        TrustProfileMode = "missing"
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $missingTrustProfileChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=Trust profile metadata is missing.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_reason=Trust profile metadata is missing.",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS"
        )
        RegexChecks = $missingTrustProfileRegexChecks
    },
    [pscustomobject]@{
        Name = "production_trust_profile_unsupported_version"
        HttpsPolicy = "controlled-qualification"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        TrustProfileMode = "unsupported-version"
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=Trust profile is missing required metadata or uses an unsupported profile version/value.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_reason=Trust profile is missing required metadata or uses an unsupported profile version/value.",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsSelectedBlockedRegexChecks
    },
    [pscustomobject]@{
        Name = "production_critical_name_constraints"
        HttpsPolicy = "controlled-qualification"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $criticalNameConstraintsCaFixture
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_path=/certs/ca-bundle.pem",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=ProductionRootStore",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_status=Loaded",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_parse_status=ParseError",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_pem_blocks=1",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_parsed_certs=0",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_detail=CA bundle rejected because one or more certificates were unsupported or malformed; filtered trust parsing is disabled.",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_status=Loaded",
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_hash_match=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_policy=TrustStoreMalformed",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_source=ProductionRootStore",
            "[NAVIGATOR-SMOKE] tls_prereq.trust_store_public_ready=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=CA bundle rejected because one or more certificates were unsupported or malformed; filtered trust parsing is disabled.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_reason=CA bundle rejected because one or more certificates were unsupported or malformed; filtered trust parsing is disabled.",
            "[NAVIGATOR-SMOKE] tls_prereq.tls_backend_status=CaParseFailed",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] tls_smoke.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=CaParseFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS",
            "[NAVIGATOR-SMOKE] result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $clockUnavailableRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] tls_prereq\.wall_clock_epoch=[1-9][0-9]+' = "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_epoch=<positive Unix seconds>"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.wall_clock_utc=20[2-9][0-9]-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z' = "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_utc=<plausible UTC date>"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.tls_backend_status=CaParseFailed' = "[NAVIGATOR-SMOKE] tls_prereq.tls_backend_status=CaParseFailed"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.root_ca_bytes=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] tls_prereq.root_ca_bytes=<positive bytes>"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.root_ca_manifest_sha256=[0-9a-f]{64}' = "[NAVIGATOR-SMOKE] tls_prereq.root_ca_manifest_sha256=<64 hex>"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.root_ca_computed_sha256=[0-9a-f]{64}' = "[NAVIGATOR-SMOKE] tls_prereq.root_ca_computed_sha256=<64 hex>"
        }
    },
    [pscustomobject]@{
        Name = "public_candidate_missing_approval_evidence"
        HttpsPolicy = "public-pilot-candidate"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        TrustProfileMode = "missing-approval"
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=PublicPilotCandidate",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=Release-approved trust profile is missing approval evidence.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_reason=Release-approved trust profile is missing approval evidence.",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra $localTlsSelectedBlockedRegexChecks
    },
    [pscustomobject]@{
        Name = "production_untrusted_root"
        HttpsPolicy = "controlled-qualification"
        HttpsFaultMode = "untrusted-root"
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        TlsCert = $untrustedHttpsCert
        TlsKey = $untrustedHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=UntrustedRoot",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_readiness=yes",
            "[NAVIGATOR-SMOKE] tls_smoke.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.fault_mode=UntrustedRoot",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.fault_mode=UntrustedRoot",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.fault_mode=UntrustedRoot",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra (Merge-CheckMaps -Base $localTlsExplicitPolicyTrustMismatchRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated.verify_flags=<positive failure flags>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated_redirect\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.verify_flags=<positive failure flags>"
        })
    },
    [pscustomobject]@{
        Name = "production_expired_cert"
        HttpsPolicy = "controlled-qualification"
        HttpsFaultMode = "expired-cert"
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        TlsCert = $expiredHttpsCert
        TlsKey = $expiredHttpsKey
        Checks = $commonChecks + @(
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=ExpiredCertificate",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=yes",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_readiness=yes",
            "[NAVIGATOR-SMOKE] tls_smoke.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=yes",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.fault_mode=ExpiredCertificate",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.fault_mode=ExpiredCertificate",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.result=PASS",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.fault_mode=ExpiredCertificate",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.policy_validated_downgrade.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra (Merge-CheckMaps -Base $localTlsExplicitPolicyTrustMismatchRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated.verify_flags=<positive failure flags>"
            '\[NAVIGATOR-SMOKE\] https\.case\.policy_validated_redirect\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.policy_validated_redirect.verify_flags=<positive failure flags>"
        })
    },
    [pscustomobject]@{
        Name = "smoke_future_cert"
        HttpsPolicy = $null
        HttpsFaultMode = "future-cert"
        UseSmokeFixture = $true
        UserCaSource = $null
        ProductionCaSource = $null
        TlsCert = $futureHttpsCert
        TlsKey = $futureHttpsKey
        QemuRtcBase = "2026-06-30T12:00:00"
        Checks = @($manifestBlockedChecks | Where-Object {
            $_ -ne "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.result=FAIL"
        }) + @(
            "[NAVIGATOR-SMOKE] tls_prereq.root_ca_fixture=smoke-only",
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=FutureCertificate",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=CertificateVerifyFailed",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.result=PASS",
            "[NAVIGATOR-SMOKE] result=FAIL"
        )
        RegexChecks = Merge-CheckMaps -Base $commonRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] https\.case\.redirect_allowlisted\.verify_flags=[1-9][0-9]*' = "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.verify_flags=<positive certificate time failure flags>"
        }
    },
    [pscustomobject]@{
        Name = "smoke_unknown_clock"
        HttpsPolicy = $null
        HttpsFaultMode = $null
        UseSmokeFixture = $true
        UserCaSource = $null
        ProductionCaSource = $null
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        QemuRtcBase = "2000-01-01T00:00:00"
        Checks = @($manifestBlockedChecks | Where-Object {
            $_ -ne "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_status=Plausible"
        }) + @(
            "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_status=Invalid",
            "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_epoch=(unavailable)",
            "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_utc=(unavailable)",
            "[NAVIGATOR-SMOKE] tls_prereq.tls_backend_status=ClockCallbackUnavailable",
            "[NAVIGATOR-SMOKE] tls_prereq.https_smoke_fault_mode=None",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.tls_status=ClockUnavailable",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.protocol=(none)",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.cipher_suite=(none)",
            "[NAVIGATOR-SMOKE] https.case.redirect_allowlisted.result=FAIL"
        )
        RegexChecks = Merge-CheckMaps -Base $clockUnavailableRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] tls_prereq\.wall_clock_epoch=\(unavailable\)' = "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_epoch=(unavailable)"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.wall_clock_utc=\(unavailable\)' = "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_utc=(unavailable)"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.tls_backend_status=ClockCallbackUnavailable' = "[NAVIGATOR-SMOKE] tls_prereq.tls_backend_status=ClockCallbackUnavailable"
        }
    },
    [pscustomobject]@{
        Name = "production_clock_unavailable"
        HttpsPolicy = "controlled-qualification"
        HttpsFaultMode = $null
        UseSmokeFixture = $false
        UserCaSource = $null
        ProductionCaSource = $validatedCaFixture
        TlsCert = $defaultHttpsCert
        TlsKey = $defaultHttpsKey
        QemuRtcBase = "2000-01-01T00:00:00"
        Checks = @($manifestBlockedChecks | Where-Object {
            $_ -ne "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_status=Plausible"
        }) + @(
            "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_status=Invalid",
            "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_epoch=(unavailable)",
            "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_utc=(unavailable)",
            "[NAVIGATOR-SMOKE] tls_prereq.tls_backend_status=ClockCallbackUnavailable",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_selected_state=ControlledQualification",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_effective_state=Disabled",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_validated_navigation_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_public_pilot_requested=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_broad_public_enabled=no",
            "[NAVIGATOR-SMOKE] tls_prereq.https_policy_blocker=Wall clock callback is wired, but guideXOS does not currently report a plausible UTC time.",
            "[NAVIGATOR-SMOKE] tls_readiness=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.enabled=no",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.tls_tcp_connect_attempts=0",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.plain_tcp_connect_attempts=0",
            "[NAVIGATOR-SMOKE] https.case.policy_validated.result=PASS"
        )
        RegexChecks = Merge-CheckMaps -Base $clockUnavailableRegexChecks -Extra @{
            '\[NAVIGATOR-SMOKE\] tls_prereq\.wall_clock_epoch=\(unavailable\)' = "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_epoch=(unavailable)"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.wall_clock_utc=\(unavailable\)' = "[NAVIGATOR-SMOKE] tls_prereq.wall_clock_utc=(unavailable)"
            '\[NAVIGATOR-SMOKE\] tls_prereq\.tls_backend_status=ClockCallbackUnavailable' = "[NAVIGATOR-SMOKE] tls_prereq.tls_backend_status=ClockCallbackUnavailable"
        }
    }
)

$publicPilotScenarioNames = @(
    "production_public_pilot_enabled",
    "navhttps24_g5_candidate_qualification",
    "persistent_navigation_scheduler"
)

function Get-NavigatorKernelSmokeScenarioLane {
    param([Parameter(Mandatory = $true)]$Scenario)

    if ($publicPilotScenarioNames -contains [string]$Scenario.Name) {
        return "PublicPilot"
    }
    return "Deterministic"
}

function Test-NavigatorKernelSmokeScenarioMatchesGroup {
    param(
        [Parameter(Mandatory = $true)]$Scenario,
        [Parameter(Mandatory = $true)][string]$EffectiveScenarioGroup
    )

    $lane = Get-NavigatorKernelSmokeScenarioLane -Scenario $Scenario
    switch ($EffectiveScenarioGroup) {
        "All" { return $true }
        "PublicPilot" { return $lane -eq "PublicPilot" }
        default { return $lane -eq "Deterministic" }
    }
}

$effectiveScenarioGroup = if ($IncludePublicPilot) { "All" } else { $ScenarioGroup }
$selectedScenarios = @($scenarioDefinitions | Where-Object {
    Test-NavigatorKernelSmokeScenarioMatchesGroup -Scenario $_ -EffectiveScenarioGroup $effectiveScenarioGroup
})
if ($ScenarioFilter -and $ScenarioFilter.Count -gt 0) {
    $requestedScenarioNames = @()
    foreach ($scenarioName in $ScenarioFilter) {
        if (-not [string]::IsNullOrWhiteSpace($scenarioName)) {
            $requestedScenarioNames += $scenarioName.Trim()
        }
    }
    if ($requestedScenarioNames.Count -le 0) {
        throw "ScenarioFilter was provided but did not include any scenario names."
    }

    $selectedScenarios = @()
    $missingScenarioNames = @()
    foreach ($requestedScenarioName in $requestedScenarioNames) {
        $match = $scenarioDefinitions | Where-Object {
            [string]::Equals([string]$_.Name, $requestedScenarioName, [System.StringComparison]::OrdinalIgnoreCase)
        } | Select-Object -First 1
        if ($null -eq $match) {
            $missingScenarioNames += $requestedScenarioName
            continue
        }
        $selectedScenarios += $match
    }

    if ($missingScenarioNames.Count -gt 0) {
        throw "Unknown kernel smoke scenario filter(s): $($missingScenarioNames -join ', ')"
    }
} elseif ($selectedScenarios.Count -le 0) {
    throw "ScenarioGroup '$effectiveScenarioGroup' did not select any kernel smoke scenarios."
}
if ($GuestDnsQualification -and
    ($selectedScenarios.Count -ne 1 -or $selectedScenarios[0].Name -ne 'production_validated')) {
    throw 'Guest DNS qualification requires the single controlled production_validated scenario.'
}

if ((-not [string]::IsNullOrWhiteSpace($CandidateRotationId)) -and [string]::IsNullOrWhiteSpace($CandidateBundlePath)) {
    throw "CandidateRotationId requires CandidateBundlePath."
}
if ($CandidateReviewed -and [string]::IsNullOrWhiteSpace($CandidateBundlePath)) {
    throw "CandidateReviewed requires CandidateBundlePath."
}

$resolvedCandidateBundlePath = Resolve-NavigatorKernelSmokeOptionalPath -PathValue $CandidateBundlePath
$effectiveCandidateRotationId = $(if ([string]::IsNullOrWhiteSpace($CandidateRotationId)) { $null } else { $CandidateRotationId.Trim() })
if ($resolvedCandidateBundlePath) {
    $nonPublicPilotScenarios = @($selectedScenarios | Where-Object {
        (Get-NavigatorKernelSmokeScenarioLane -Scenario $_) -ne "PublicPilot"
    })
    if ($nonPublicPilotScenarios.Count -gt 0) {
        throw "CandidateBundlePath is only supported for the PublicPilot lane. Use -ScenarioGroup PublicPilot, -IncludePublicPilot with ScenarioFilter, or filter directly to public-pilot scenarios."
    }
}
$navhttps24CandidateScenarioSelected = @($selectedScenarios | Where-Object {
    [string]::Equals([string]$_.Name, 'navhttps24_g5_candidate_qualification', [System.StringComparison]::OrdinalIgnoreCase)
}).Count -gt 0
$qacAcceptanceRequired = $navhttps24CandidateScenarioSelected -or $Navhttps17Qualification -or $Navhttps19NameConstraintsQualification
if ($qacAcceptanceRequired) {
    $script:qacCliPath = Find-QacCli
    if (-not $script:qacCliPath) {
        Write-NavigatorHttpsQualificationBlocked -Reason 'QAC acceptance admission is required for guest qualification, but the QAC CLI was not found.'
        throw 'QAC acceptance admission is required for guest qualification; set GUIDEXOS_QAC_CLI or add qac.exe to PATH.'
    }
}
if ($navhttps24CandidateScenarioSelected) {
    if (-not $resolvedCandidateBundlePath -or $effectiveCandidateRotationId -ne 'navhttps24-digicert-g5' -or $CandidateReviewed) {
        throw 'NAVHTTPS24 requires the exact disabled DigiCert G5 candidate bundle and rotation id; CandidateReviewed is prohibited.'
    }
    if ($realPublicProbeEnabled -or $realPublicProbeRequired) {
        throw 'NAVHTTPS24 refuses any real public HTTPS probe flags; this scenario is offline-only.'
    }
    $expectedNavhttps24BundleSha256 = '05161ad2ac04a0df956ef803e127aa877cc5131e0a727ed8e5de43f02e8868c4'
    if ((Get-FileHash -LiteralPath $resolvedCandidateBundlePath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $expectedNavhttps24BundleSha256) {
        throw 'NAVHTTPS24 candidate bundle does not match the exact NAVHTTPS23 DigiCert G5 bundle bytes.'
    }
}

Write-Host "Kernel smoke scenario selection: group=$effectiveScenarioGroup count=$($selectedScenarios.Count)"

$qualificationCompileDefinitions = @(
    'GXOS_NAVIGATOR_HTTP_SMOKE_ACTIVE',
    'GXOS_NAVIGATOR_TLS_CAPABILITY_CONTRACT_NEGATIVE_TEST_ACTIVE',
    'GXOS_KERNEL_TEXT_WRITE_GUARD'
)
if ($GuestDnsQualification) {
    $qualificationCompileDefinitions += 'GXOS_NAVIGATOR_GUEST_DNS_QUALIFICATION_ACTIVE'
}
if ($Navhttps17Qualification) {
    $qualificationCompileDefinitions += @('GXOS_NAVHTTPS13_GUEST_QUALIFICATION_ACTIVE',
        'GXOS_NAVHTTPS15_GUEST_QUALIFICATION_ACTIVE', 'GXOS_NAVHTTPS16_GUEST_QUALIFICATION_ACTIVE',
        'GXOS_NAVHTTPS17_GUEST_QUALIFICATION_ACTIVE')
}
if ($Navhttps29Qualification) {
    $qualificationCompileDefinitions += 'GXOS_NAVHTTPS29_GUEST_QUALIFICATION_ACTIVE'
}
if ($navhttps24CandidateScenarioSelected) {
    $qualificationCompileDefinitions += 'GXOS_NAVIGATOR_NAVHTTPS24_G5_CANDIDATE_QUALIFICATION_ACTIVE'
}

if (-not $ReuseActiveBuild) {
    Write-Host "Building an isolated kernel after resolving and validating the selected smoke scenario..."
    Write-Host ("[NAVIGATOR-KERNEL-COMPILE-DEFINITIONS] {0}" -f ($qualificationCompileDefinitions -join ' '))
    try {
        Invoke-KernelBuildForSmoke
    } catch {
        if ($httpsQualificationRequested) { Write-NavigatorHttpsQualificationBlocked -Reason $_.Exception.Message }
        throw
    }
}

function Get-NavigatorHttpsSourceFingerprint {
    $relativePaths = @(
        'kernel/Makefile',
        'kernel/core/kernel_apps.cpp',
        'kernel/core/dns.cpp',
        'kernel/core/ipv4.cpp',
        'kernel/core/tcp.cpp',
        'guide_web_http.cpp',
        'gxos_tls_foundation.cpp',
        'gxos_tls_foundation.h',
        'guidexos/mbedtls_sources.mk',
        'guidexos/mbedtls_config.h',
        'scripts/smoke-navigator-kernel.ps1',
        'scripts/verify-navigator-dns-pcap.py',
        'scripts/navigator_controlled_dns_fixture.py',
        'scripts/test_navigator_controlled_dns_fixture.py',
        'scripts/navigator_kernel_http_server.py',
        'scripts/generate-wallpaper-pack.ps1',
        'scripts/build_navhttps24_candidate_manifest.py',
        'assets/certs/candidates/digicert-tls-ecc-p384-root-g5-navhttps24-qualification.json',
        'tests/fixtures/navhttps24/capture-manifest.json',
        'tests/fixtures/navhttps24/g5-self-signed-path.pem',
        'tests/fixtures/navhttps24/global-g3-cross-signed-path.pem',
        'tests/fixtures/navhttps24/leaf-only-chain.pem',
        'tests/fixtures/navhttps24/global-root-g3.pem',
        'tests/fixtures/navhttps23/expired_g5_chain.pem',
        'tests/fixtures/navhttps23/tampered_leaf_chain.pem',
        'tests/fixtures/navhttps23/tampered_issuing_ca_chain.pem',
        'scripts/fixtures/navigator-validated-root-ca-bundle.pem',
        'scripts/fixtures/navigator-policy-prod.guidexos.test.crt',
        'scripts/fixtures/navigator-policy-prod.guidexos.test.key'
    )
    $rows = foreach ($relativePath in $relativePaths) {
        $fullPath = Join-Path $Root ($relativePath -replace '/', '\')
        if (-not (Test-Path -LiteralPath $fullPath -PathType Leaf)) {
            throw "HTTPS qualification source identity is incomplete: $relativePath is missing."
        }
        $hash = (Get-FileHash -LiteralPath $fullPath -Algorithm SHA256).Hash.ToLowerInvariant()
        "$relativePath=$hash"
    }
    $bytes = [System.Text.Encoding]::UTF8.GetBytes(($rows -join "`n"))
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        return ([BitConverter]::ToString($sha.ComputeHash($bytes))).Replace('-', '').ToLowerInvariant()
    } finally {
        $sha.Dispose()
    }
}

function Get-NavigatorHttpsFileHash {
    param([Parameter(Mandatory = $true)][string]$LiteralPath)
    if (-not (Test-Path -LiteralPath $LiteralPath -PathType Leaf)) {
        throw "HTTPS qualification artifact is missing: $LiteralPath"
    }
    return (Get-FileHash -LiteralPath $LiteralPath -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Test-NavigatorHttpsActiveKernelMarker {
    param([Parameter(Mandatory = $true)][string]$LiteralPath)
    if (-not (Test-Path -LiteralPath $LiteralPath -PathType Leaf)) { return $false }
    $bytes = [System.IO.File]::ReadAllBytes($LiteralPath)
    return [System.Text.Encoding]::ASCII.GetString($bytes).Contains('http.active_cases=enabled')
}

function Write-NavigatorHttpsQualificationAttestation {
    param(
        [Parameter(Mandatory = $true)][string]$ScenarioName,
        [Parameter(Mandatory = $true)]$StageInfo
    )

    if (-not (Test-NavigatorHttpsActiveKernelMarker -LiteralPath $kernelImage)) {
        throw "Isolated kernel is incompatible: required active HTTP smoke marker is missing from $kernelImage"
    }
    $manifestPath = $StageInfo.ProductionManifestPath
    $manifest = $StageInfo.ProductionManifest
    $caPath = $StageInfo.CaBundlePath
    $policyPath = $StageInfo.HttpsPolicyPath
    $dnsQualificationSettings = $null
    if ($GuestDnsQualification) {
        $dnsQualificationSettings = [ordered]@{
            test_a_resolver = '10.0.2.3:53'
            controlled_fixture_bind = '127.0.0.1:55353'
            controlled_guest_resolver = '10.0.2.2:55353'
            controlled_hostname = 'prod.guidexos.test'
            controlled_a_record = '10.0.2.2'
            static_mapping_for_controlled_hostname = $false
        }
    }
    $attestation = [ordered]@{
        schema_version = 'guidexos.navigator.https-qualification-artifact.v1'
        build_id = $buildId
        source_head = $currentHead
        source_fingerprint_sha256 = Get-NavigatorHttpsSourceFingerprint
        scenario = $ScenarioName
        http_smoke_active = $true
        compile_definitions = $qualificationCompileDefinitions
        required_https_cases = $requiredHttpsCaseNames
        transport = [ordered]@{
            qemu_machine = 'pc'
            nic = 'e1000'
            network = 'user'
            tls_verification = 'enabled'
            hostname_validation = 'enabled'
            plaintext_fallback = 'disabled'
        }
        dns_qualification = $dnsQualificationSettings
        artifacts = [ordered]@{
            kernel_path = [System.IO.Path]::GetFullPath($kernelImage)
            kernel_sha256 = Get-NavigatorHttpsFileHash -LiteralPath $kernelImage
            bootloader_path = [System.IO.Path]::GetFullPath($bootloader)
            bootloader_sha256 = Get-NavigatorHttpsFileHash -LiteralPath $bootloader
            ramdisk_path = [System.IO.Path]::GetFullPath($ramdiskImage)
            ramdisk_sha256 = Get-NavigatorHttpsFileHash -LiteralPath $ramdiskImage
        }
        trust = [ordered]@{
            bundle_path = [System.IO.Path]::GetFullPath($caPath)
            bundle_sha256 = Get-NavigatorHttpsFileHash -LiteralPath $caPath
            manifest_path = [System.IO.Path]::GetFullPath($manifestPath)
            manifest_sha256 = Get-NavigatorHttpsFileHash -LiteralPath $manifestPath
            manifest_bundle_type = [string]$manifest.bundle_type
            manifest_production_ready = [string]$manifest.production_ready
            manifest_test_only = [string]$manifest.test_only
            root_count = [int]$manifest.root_count
            source_fixture_sha256 = Get-NavigatorHttpsFileHash -LiteralPath $validatedCaFixture
        }
        policy = [ordered]@{
            path = [System.IO.Path]::GetFullPath($policyPath)
            sha256 = Get-NavigatorHttpsFileHash -LiteralPath $policyPath
            content = (Get-Content -LiteralPath $policyPath -Raw).Trim()
        }
        ramdisk_staged_files = @($StageInfo.PackOutput | Where-Object { $_ -match '(?i)^\s*added /(?:certs/(?:ca-bundle\.pem|ca-bundle\.manifest)|config/navigator/https-policy\.txt)' })
    }
    $json = $attestation | ConvertTo-Json -Depth 8
    [System.IO.File]::WriteAllText(
        $qualificationManifestPath,
        $json + [Environment]::NewLine,
        [System.Text.UTF8Encoding]::new($false))
    Write-Host "[NAVIGATOR-HTTPS-ATTESTATION] path=$qualificationManifestPath kernel_sha256=$($attestation.artifacts.kernel_sha256) ramdisk_sha256=$($attestation.artifacts.ramdisk_sha256) ca_sha256=$($attestation.trust.bundle_sha256) policy_sha256=$($attestation.policy.sha256)"
}

function Assert-NavigatorHttpsQualificationAttestation {
    if (-not (Test-Path -LiteralPath $qualificationManifestPath -PathType Leaf)) {
        throw "Reused artifact rejected: missing HTTPS qualification attestation at $qualificationManifestPath; required prerequisite is a manifest-bearing active HTTP smoke build with verified trust configuration."
    }
    try {
        $attestation = Get-Content -LiteralPath $qualificationManifestPath -Raw | ConvertFrom-Json
    } catch {
        throw "Reused artifact rejected: HTTPS qualification attestation is unreadable or malformed at $qualificationManifestPath."
    }
    if ([string]$attestation.schema_version -ne 'guidexos.navigator.https-qualification-artifact.v1') {
        throw 'Reused artifact rejected: incompatible HTTPS qualification attestation schema.'
    }
    if ([string]$attestation.source_head -ne $currentHead -or
        [string]$attestation.source_fingerprint_sha256 -ne (Get-NavigatorHttpsSourceFingerprint)) {
        throw 'Reused artifact rejected: source HEAD or HTTP/TLS/network source fingerprint is stale.'
    }
    if ([string]$attestation.scenario -ne 'production_validated' -or
        $attestation.http_smoke_active -ne $true -or
        -not (Test-NavigatorHttpsActiveKernelMarker -LiteralPath $kernelImage)) {
        throw 'Reused artifact rejected: selected kernel does not attest the production_validated active HTTP smoke configuration.'
    }
    foreach ($flag in $qualificationCompileDefinitions) {
        if ($attestation.compile_definitions -notcontains $flag) {
            throw "Reused artifact rejected: required build configuration is absent: $flag"
        }
    }
    if ($GuestDnsQualification -and
        ($null -eq $attestation.dns_qualification -or
         [string]$attestation.dns_qualification.test_a_resolver -ne '10.0.2.3:53' -or
         [string]$attestation.dns_qualification.controlled_guest_resolver -ne '10.0.2.2:55353' -or
         [string]$attestation.dns_qualification.controlled_hostname -ne 'prod.guidexos.test' -or
         $attestation.dns_qualification.static_mapping_for_controlled_hostname -ne $false)) {
        throw 'Reused artifact rejected: controlled guest DNS fixture settings are absent or incompatible.'
    }
    if ([string]$attestation.transport.tls_verification -ne 'enabled' -or
        [string]$attestation.transport.hostname_validation -ne 'enabled' -or
        [string]$attestation.transport.plaintext_fallback -ne 'disabled') {
        throw 'Reused artifact rejected: TLS verification, hostname validation, or fail-closed transport policy is incompatible.'
    }

    $kernelHash = Get-NavigatorHttpsFileHash -LiteralPath $kernelImage
    $bootloaderHash = Get-NavigatorHttpsFileHash -LiteralPath $bootloader
    $ramdiskHash = Get-NavigatorHttpsFileHash -LiteralPath $ramdiskImage
    if ($kernelHash -ne [string]$attestation.artifacts.kernel_sha256 -or
        $bootloaderHash -ne [string]$attestation.artifacts.bootloader_sha256 -or
        $ramdiskHash -ne [string]$attestation.artifacts.ramdisk_sha256) {
        throw 'Reused artifact rejected: kernel, UEFI loader, or ramdisk hash differs from its qualification identity.'
    }

    $caPath = Join-Path $wallpaperPackDir 'certs\ca-bundle.pem'
    $caManifestPath = Join-Path $wallpaperPackDir 'certs\ca-bundle.manifest'
    $policyPath = Join-Path $wallpaperPackDir 'config\navigator\https-policy.txt'
    $caHash = Get-NavigatorHttpsFileHash -LiteralPath $caPath
    $fixtureHash = Get-NavigatorHttpsFileHash -LiteralPath $validatedCaFixture
    $caManifestHash = Get-NavigatorHttpsFileHash -LiteralPath $caManifestPath
    $manifest = Get-NavigatorKernelSmokeCaManifest -LiteralPath $caManifestPath
    $policy = if (Test-Path -LiteralPath $policyPath -PathType Leaf) { (Get-Content -LiteralPath $policyPath -Raw).Trim() } else { '' }
    if ($caHash -ne $fixtureHash -or
        $caHash -ne [string]$attestation.trust.bundle_sha256 -or
        $caManifestHash -ne [string]$attestation.trust.manifest_sha256 -or
        $null -eq $manifest -or
        [string]$manifest.sha256 -ne $caHash -or
        [string]$manifest.bundle_type -ne 'production-source' -or
        [string]$manifest.production_ready -ne 'no' -or
        [string]$manifest.test_only -ne 'no') {
        throw 'Reused artifact rejected: required controlled CA bundle or its compatible manifest is missing, stale, or mismatched.'
    }
    if ($policy -notmatch '(?im)^controlled-qualification$' -or
        $policy -match '(?im)^public-https-pilot\s*=\s*enabled$' -or
        $policy -ne [string]$attestation.policy.content -or
        (Get-NavigatorHttpsFileHash -LiteralPath $policyPath) -ne [string]$attestation.policy.sha256) {
        throw 'Reused artifact rejected: controlled-qualification policy is missing, stale, or incompatible.'
    }
    if ([int]$attestation.trust.root_count -ne 1 -or
        [string]$attestation.trust.source_fixture_sha256 -ne $fixtureHash) {
        throw 'Reused artifact rejected: controlled CA fixture identity does not match the attested test-only trust material.'
    }

    Write-Host "[NAVIGATOR-HTTPS-REUSE] accepted build_id=$($attestation.build_id) active_http=yes trust_sha256=$caHash kernel_sha256=$kernelHash ramdisk_sha256=$ramdiskHash"
}

function Get-NavigatorHttpsQualificationStageInfo {
    $manifestPath = Join-Path $wallpaperPackDir 'certs\ca-bundle.manifest'
    $attestation = Get-Content -LiteralPath $qualificationManifestPath -Raw | ConvertFrom-Json
    return [pscustomobject]@{
        ProductionManifestPath = $manifestPath
        ProductionManifest = Get-NavigatorKernelSmokeCaManifest -LiteralPath $manifestPath
        UserManifestPath = Join-Path $wallpaperPackDir 'config\certs\ca-bundle.manifest'
        UserManifest = Get-NavigatorKernelSmokeCaManifest -LiteralPath (Join-Path $wallpaperPackDir 'config\certs\ca-bundle.manifest')
        CaBundlePath = Join-Path $wallpaperPackDir 'certs\ca-bundle.pem'
        HttpsPolicyPath = Join-Path $wallpaperPackDir 'config\navigator\https-policy.txt'
        PackOutput = @($attestation.ramdisk_staged_files)
    }
}

function Enter-NavigatorQemuExclusiveAdmission {
    $qemuOwners = @(Get-CimInstance Win32_Process -ErrorAction SilentlyContinue | Where-Object {
        $_.Name -match '^qemu-system-.*\.exe$'
    })
    if ($qemuOwners.Count -gt 0) {
        $owners = ($qemuOwners | ForEach-Object { "PID=$($_.ProcessId) name=$($_.Name) command=$($_.CommandLine)" }) -join '; '
        throw "QEMU exclusive admission blocked by an existing guest owner: $owners"
    }

    $script:qemuAdmissionMutex = [System.Threading.Mutex]::new($false, 'Global\guideXOS_QAC_QEMU_EXCLUSIVE')
    try {
        $script:qemuAdmissionAcquired = $script:qemuAdmissionMutex.WaitOne(0)
    } catch [System.Threading.AbandonedMutexException] {
        $script:qemuAdmissionAcquired = $true
    }
    if (-not $script:qemuAdmissionAcquired) {
        throw 'QEMU exclusive admission blocked: another guideXOS qualification owns the QAC mutex.'
    }

    $qemuOwners = @(Get-CimInstance Win32_Process -ErrorAction SilentlyContinue | Where-Object {
        $_.Name -match '^qemu-system-.*\.exe$'
    })
    if ($qemuOwners.Count -gt 0) {
        $owners = ($qemuOwners | ForEach-Object { "PID=$($_.ProcessId) name=$($_.Name) command=$($_.CommandLine)" }) -join '; '
        $script:qemuAdmissionMutex.ReleaseMutex()
        $script:qemuAdmissionMutex.Dispose()
        $script:qemuAdmissionAcquired = $false
        throw "QEMU exclusive admission recheck found a guest owner; no guest was started: $owners"
    }
}

function Exit-NavigatorQemuExclusiveAdmission {
    if ($script:qemuAdmissionAcquired -and $script:qemuAdmissionMutex) {
        try { $script:qemuAdmissionMutex.ReleaseMutex() } catch { }
        $script:qemuAdmissionMutex.Dispose()
        $script:qemuAdmissionAcquired = $false
    }
}

function Get-NavigatorQmpPort {
    $listener = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback, 0)
    try {
        $listener.Start()
        return ([System.Net.IPEndPoint]$listener.LocalEndpoint).Port
    } finally {
        $listener.Stop()
    }
}

function Invoke-NavigatorQmpCommand {
    param(
        [Parameter(Mandatory = $true)][System.IO.StreamWriter]$Writer,
        [Parameter(Mandatory = $true)][System.IO.StreamReader]$Reader,
        [Parameter(Mandatory = $true)][string]$Command
    )

    $Writer.WriteLine((@{ execute = $Command } | ConvertTo-Json -Compress))
    while ($true) {
        $line = $Reader.ReadLine()
        if ([string]::IsNullOrWhiteSpace($line)) { continue }
        $message = $line | ConvertFrom-Json -ErrorAction Stop
        if ($message.PSObject.Properties.Name -contains 'event') { continue }
        if ($message.PSObject.Properties.Name -contains 'return') { return $message.return }
        if ($message.PSObject.Properties.Name -contains 'error') {
            throw "QMP '$Command' failed: $($message.error.desc)"
        }
    }
}

function Stop-NavigatorQemuThroughQmp {
    param(
        [Parameter(Mandatory = $true)][ValidateRange(1, 65535)][int]$Port,
        [int]$TimeoutSeconds = 10
    )

    $client = [System.Net.Sockets.TcpClient]::new()
    $timeoutMilliseconds = [Math]::Max(1000, $TimeoutSeconds * 1000)
    $client.ReceiveTimeout = $timeoutMilliseconds
    $client.SendTimeout = $timeoutMilliseconds
    try {
        $client.Connect('127.0.0.1', $Port)
        $stream = $client.GetStream()
        $stream.ReadTimeout = $timeoutMilliseconds
        $stream.WriteTimeout = $timeoutMilliseconds
        $encoding = New-Object System.Text.UTF8Encoding $false
        $reader = [System.IO.StreamReader]::new($stream, $encoding, $false, 1024, $true)
        $writer = [System.IO.StreamWriter]::new($stream, $encoding, 1024, $true)
        $writer.NewLine = "`n"
        $writer.AutoFlush = $true
        try {
            $greetingLine = $reader.ReadLine()
            if ([string]::IsNullOrWhiteSpace($greetingLine)) { throw 'QMP greeting was empty.' }
            $greeting = $greetingLine | ConvertFrom-Json -ErrorAction Stop
            if (-not ($greeting.PSObject.Properties.Name -contains 'QMP')) { throw 'QMP greeting was invalid.' }
            [void](Invoke-NavigatorQmpCommand -Writer $writer -Reader $reader -Command 'qmp_capabilities')
            [void](Invoke-NavigatorQmpCommand -Writer $writer -Reader $reader -Command 'quit')
        } finally {
            $writer.Dispose()
            $reader.Dispose()
            $stream.Dispose()
        }
    } finally {
        $client.Dispose()
    }
}

function Start-NavigatorQacManagedQemu {
    param(
        [Parameter(Mandatory = $true)][string]$QemuPath,
        [Parameter(Mandatory = $true)][string[]]$QemuArguments,
        [Parameter(Mandatory = $true)][ValidateRange(1, 65535)][int]$QmpPort,
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][string]$StderrPath
    )

    $startInfo = [System.Diagnostics.ProcessStartInfo]::new()
    $startInfo.FileName = (Resolve-Path -LiteralPath $script:qacCliPath).Path
    $startInfo.WorkingDirectory = (Resolve-Path -LiteralPath $Root).Path
    $startInfo.UseShellExecute = $false
    $startInfo.CreateNoWindow = $true
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    $arguments = @('run', '--project', 'guideXOSServer', '--mode', 'acceptance', '--', $QemuPath) + $QemuArguments + @('-qmp', "tcp:127.0.0.1:$QmpPort,server=on,wait=off")
    foreach ($argument in $arguments) {
        if ($null -eq $argument) { throw 'QAC managed QEMU arguments cannot contain null entries.' }
        [void]$startInfo.ArgumentList.Add([string]$argument)
    }

    $process = [System.Diagnostics.Process]::new()
    $process.StartInfo = $startInfo
    if (-not $process.Start()) { throw 'QAC CLI process did not start.' }
    $stdoutTask = $process.StandardOutput.ReadToEndAsync()
    $stderrTask = $process.StandardError.ReadToEndAsync()
    return [pscustomobject]@{
        Process = $process
        StdoutTask = $stdoutTask
        StderrTask = $stderrTask
        StdoutPath = $StdoutPath
        StderrPath = $StderrPath
        Completed = $false
    }
}

function Complete-NavigatorQacManagedQemu {
    param(
        [Parameter(Mandatory = $true)]$Run,
        [ValidateRange(1, 300)][int]$WaitSeconds = 30
    )

    if ($Run.Completed) { return $Run.Process.ExitCode }
    if (-not $Run.Process.WaitForExit($WaitSeconds * 1000)) {
        throw "QAC still owns its QEMU child after the graceful shutdown wait; process=$($Run.Process.Id). The child was not terminated."
    }
    $stdout = $Run.StdoutTask.GetAwaiter().GetResult()
    $stderr = $Run.StderrTask.GetAwaiter().GetResult()
    [System.IO.File]::WriteAllText($Run.StdoutPath, $stdout, (New-Object System.Text.UTF8Encoding($false)))
    [System.IO.File]::WriteAllText($Run.StderrPath, $stderr, (New-Object System.Text.UTF8Encoding($false)))
    $Run.Completed = $true
    Write-Host "QAC acceptance stdout: $($Run.StdoutPath)"
    Write-Host "QAC acceptance stderr: $($Run.StderrPath)"
    return $Run.Process.ExitCode
}

function Test-NavigatorQmpListener {
    param([Parameter(Mandatory = $true)][ValidateRange(1, 65535)][int]$Port)

    $client = [System.Net.Sockets.TcpClient]::new()
    $connect = $null
    try {
        $connect = $client.BeginConnect('127.0.0.1', $Port, $null, $null)
        if (-not $connect.AsyncWaitHandle.WaitOne(250)) { return $false }
        $client.EndConnect($connect)
        return $true
    } catch {
        return $false
    } finally {
        if ($null -ne $connect) { $connect.AsyncWaitHandle.Dispose() }
        $client.Dispose()
    }
}

if ($ReuseActiveBuild) {
    try {
        if ($selectedScenarios.Count -ne 1 -or $selectedScenarios[0].Name -ne 'production_validated') {
            throw 'Reused HTTPS qualification artifacts are accepted only for the single production_validated scenario.'
        }
        Assert-NavigatorHttpsQualificationAttestation
    } catch {
        if ($httpsQualificationRequested) {
            Write-NavigatorHttpsQualificationBlocked -Reason $_.Exception.Message
        }
        throw
    }
}

foreach ($scenario in $selectedScenarios) {
    # Only an explicitly selected public-pilot scenario may run the local
    # public-pilot fixture. Deterministic production-policy fixtures without a
    # production-ready manifest must remain blocked before TLS.
    $publicHttpsFixtureEnabled =
        ($scenario.PSObject.Properties.Match("PublicPilotEnabled").Count -gt 0 -and $scenario.PublicPilotEnabled)
    if ($publicHttpsFixtureEnabled) {
        $scenario.Checks = @($scenario.Checks + $publicPilotEnabledChecks)
        if (-not $realPublicProbeEnabled) {
            $scenario.Checks = @($scenario.Checks + $realPublicProbeDisabledChecks)
        }
        continue
    }
    $scenario.Checks = @($scenario.Checks + $publicPilotDisabledChecks + $realPublicProbeDisabledChecks)
}

$scenarioFailures = @()
$activeServers = $null
$guestDnsPcapPath = Join-Path $artifactRoot 'guest-dns-wire.pcap'
$oldQemuNetDumpPath = [Environment]::GetEnvironmentVariable('GXOS_NAVIGATOR_QEMU_NET_DUMP', 'Process')
if ($GuestDnsQualification) {
    [Environment]::SetEnvironmentVariable('GXOS_NAVIGATOR_QEMU_NET_DUMP', $guestDnsPcapPath, 'Process')
}

try {
    foreach ($scenario in $selectedScenarios) {
        $qualificationOutcomeReported = $false
        try {
            Write-Host "Running kernel smoke scenario '$($scenario.Name)'..."
        $enableRealPublicProbeForScenario =
            $realPublicProbeEnabled -and
            $scenario.PSObject.Properties.Match("PublicPilotEnabled").Count -gt 0 -and
            $scenario.PublicPilotEnabled
        $scenarioCandidateCaSource = $(if ($scenario.PSObject.Properties.Match("CandidateCaSource").Count -gt 0) { $scenario.CandidateCaSource } else { $null })
        $scenarioCandidateRotationId = $(if ($scenario.PSObject.Properties.Match("CandidateRotationId").Count -gt 0) { $scenario.CandidateRotationId } else { $null })
        $scenarioCandidateProductionReady = $(if ($scenario.PSObject.Properties.Match("CandidateProductionReady").Count -gt 0) { [bool]$scenario.CandidateProductionReady } else { $false })
        $effectiveCandidateCaSource = $(if ($resolvedCandidateBundlePath) { $resolvedCandidateBundlePath } else { $scenarioCandidateCaSource })
        $effectiveCandidateRotationIdForScenario = $(if ($effectiveCandidateRotationId) { $effectiveCandidateRotationId } else { $scenarioCandidateRotationId })
        $effectiveCandidateProductionReadyForScenario = $(if ($resolvedCandidateBundlePath) { [bool]$CandidateReviewed } else { $scenarioCandidateProductionReady })
        $effectiveProductionCaSource = $(if ($effectiveCandidateCaSource) { $null } else { $scenario.ProductionCaSource })
        if ($ReuseActiveBuild) {
            $stageInfo = Get-NavigatorHttpsQualificationStageInfo
        } else {
            $stageInfo = Invoke-NavigatorKernelSmokeRamdiskStage -ScenarioName $scenario.Name `
                -HttpsPolicy $scenario.HttpsPolicy `
                -HttpsFaultMode $scenario.HttpsFaultMode `
                -UserCaSource $scenario.UserCaSource `
                -ProductionCaSource $effectiveProductionCaSource `
                -CandidateCaSource $effectiveCandidateCaSource `
                -CandidateRotationId $effectiveCandidateRotationIdForScenario `
                -CandidateProductionReady:$effectiveCandidateProductionReadyForScenario `
                -UserManifestMode $(if ($scenario.UserManifestMode) { [string]$scenario.UserManifestMode } else { "normal" }) `
                -ProductionManifestMode $(if ($scenario.ProductionManifestMode) { [string]$scenario.ProductionManifestMode } else { "normal" }) `
                -TrustProfileMode $(if ($scenario.TrustProfileMode) { [string]$scenario.TrustProfileMode } else { "normal" }) `
                -UseSmokeFixture $scenario.UseSmokeFixture `
                -EnablePersistentNavigation:($scenario.PSObject.Properties.Match("PersistentNavigation").Count -gt 0 -and $scenario.PersistentNavigation) `
                -EnableRealPublicProbe:$enableRealPublicProbeForScenario `
                -RequireRealPublicProbe:($enableRealPublicProbeForScenario -and $realPublicProbeRequired) `
                -RealPublicProbeTarget $(if ($enableRealPublicProbeForScenario) { $realPublicProbeTarget } else { $null }) `
                -RealPublicProbeCaBundleSource $(if ($enableRealPublicProbeForScenario) { $realPublicProbeCaBundleSource } else { $null })
            if ($scenario.Name -eq 'production_validated') {
                Write-NavigatorHttpsQualificationAttestation -ScenarioName $scenario.Name -StageInfo $stageInfo
            }
        }

        try {
            if ($scenario.PSObject.Properties.Match("PersistentNavigation").Count -gt 0 -and $scenario.PersistentNavigation) {
                $persistentFixtureEspDir = Join-Path $esp "navigator-smoke\generated"
                New-Item -ItemType Directory -Force -Path $persistentFixtureEspDir | Out-Null
                Copy-Item -Path (Join-Path $persistentFixtureDir "*") -Destination $persistentFixtureEspDir -Recurse -Force
                Write-Host "  staged deterministic persistent Navigator fixtures into ESP FAT root"
            }
            $policyHost = Get-NavigatorKernelSmokePolicyHost -Scenario $scenario
            $policyCertPair = Get-NavigatorKernelSmokePolicyCertPair -Scenario $scenario
            $publicPilotHost = Get-NavigatorKernelSmokePublicPilotHost -Scenario $scenario
            $publicPilotCertPair = Get-NavigatorKernelSmokePublicPilotCertPair -Scenario $scenario
            $activeServers = Start-NavigatorKernelSmokeServers `
                -ScenarioName $scenario.Name `
                -LocalTlsCert $scenario.TlsCert `
                -LocalTlsKey $scenario.TlsKey `
                -PolicyHost $policyHost `
                -PolicyTlsCert $policyCertPair[0] `
                -PolicyTlsKey $policyCertPair[1] `
                -PublicPilotHost $publicPilotHost `
                -PublicPilotTlsCert $publicPilotCertPair[0] `
                -PublicPilotTlsKey $publicPilotCertPair[1]
            $qemuRtcBase = if ($scenario.PSObject.Properties.Match("QemuRtcBase").Count -gt 0) {
                [string]$scenario.QemuRtcBase
            } else {
                "utc"
            }
            $run = Invoke-NavigatorKernelSmokeQemuPass -ScenarioName $scenario.Name -RtcBase $qemuRtcBase
            $runOutput = $run.Output
            if ($enableRealPublicProbeForScenario) {
                $runOutput = Add-NavigatorKernelSmokeRealPublicProbeManifestLines `
                    -SerialLogPath $run.SerialLog `
                    -Output $runOutput `
                    -StageInfo $stageInfo
            }

            Write-Host $runOutput
            $scenarioChecks = @($scenario.Checks)
            if ($Navhttps17Qualification -and $scenario.Name -eq 'production_validated') {
                $scenarioChecks += @(
                    '[NAVHTTPS13-GUEST-A] hook_result=PASS',
                    '[NAVHTTPS13-GUEST-B] result=success',
                    '[NAVHTTPS15-GUEST] result=PASS',
                    '[NAVHTTPS16-GUEST] acceptance=accepted-fixture-only',
                    '[NAVHTTPS16-GUEST] advance=PASS',
                    '[NAVHTTPS17-GUEST] missing_evidence=PASS',
                    '[NAVHTTPS17-GUEST] tls_time_lease=PASS',
                    '[NAVHTTPS17-GUEST] result=PASS',
                    '[NAVHTTPS17-GUEST] post_tls_invalidation=PASS',
                    '[NAVIGATOR-SMOKE] https.case.policy_validated.time_assurance_required=yes',
                    '[NAVIGATOR-SMOKE] https.case.policy_validated.time_assurance_accepted=yes',
                    '[NAVIGATOR-SMOKE] https.case.policy_validated.time_assurance_failed=no',
                    '[NAVIGATOR-SMOKE] https.case.policy_validated.time_source_policy_identity=5377',
                    '[NAVIGATOR-SMOKE] https.case.policy_validated.time_trust_scope_identity=5889'
                )
                if ($Navhttps29Qualification) {
                    $scenarioChecks += @(
                        '[NAVHTTPS29-GUEST-A] result=PASS',
                        '[NAVHTTPS29-GUEST-B] duplicate_operator=PASS requests=0',
                        '[NAVHTTPS29-GUEST-C] result=PASS'
                    )
                }
                if (-not (Test-Path -LiteralPath $activeServers.RoughtimeLog -PathType Leaf)) {
                    throw 'NAVHTTPS17 guest evidence acquisition fixture evidence is missing.'
                }
                if ($activeServers.RoughtimeProcess -and -not $activeServers.RoughtimeProcess.HasExited) {
                    [void]$activeServers.RoughtimeProcess.WaitForExit(5000)
                }
                $roughtimeOutput = Get-Content -LiteralPath $activeServers.RoughtimeLog -Raw
                if (($activeServers.RoughtimeProcess -and
                        (-not $activeServers.RoughtimeProcess.HasExited -or
                         $activeServers.RoughtimeProcess.ExitCode -ne 0)) -or
                    -not $roughtimeOutput.Contains('result=PASS operators=3 simulated_independence=yes') -or
                    ($Navhttps29Qualification -and
                        -not $roughtimeOutput.Contains('NAVHTTPS29_TEST_ONLY result=PASS chained_exchange_capacity=6'))) {
                    throw "NAVHTTPS17 multi-source fixture did not complete its signed acquisition exchanges successfully: $($activeServers.RoughtimeLog)"
                }
            } elseif ($Navhttps17Qualification) {
                $scenarioChecks += @(
                    '[NAVHTTPS13-GUEST-A] hook_result=PASS',
                    '[NAVHTTPS13-GUEST-B] result=success',
                    '[NAVHTTPS15-GUEST] result=PASS',
                    '[NAVHTTPS16-GUEST] acceptance=accepted-fixture-only',
                    '[NAVHTTPS16-GUEST] advance=PASS',
                    '[NAVHTTPS17-GUEST] missing_evidence=PASS',
                    '[NAVHTTPS17-GUEST] tls_time_lease=PASS',
                    '[NAVHTTPS17-GUEST] result=PASS',
                    '[NAVHTTPS17-GUEST] post_tls_invalidation=PASS',
                    '[NAVIGATOR-SMOKE] https.case.policy_validated.time_assurance_required=yes',
                    '[NAVIGATOR-SMOKE] https.case.policy_validated.time_assurance_accepted=yes',
                    '[NAVIGATOR-SMOKE] https.case.policy_validated.time_assurance_failed=no',
                    '[NAVIGATOR-SMOKE] https.case.policy_validated.time_source_policy_identity=5377',
                    '[NAVIGATOR-SMOKE] https.case.policy_validated.time_trust_scope_identity=5889'
                )
                if (-not (Test-Path -LiteralPath $activeServers.RoughtimeLog -PathType Leaf)) {
                    throw 'NAVHTTPS17 guest evidence acquisition fixture evidence is missing.'
                }
                if ($activeServers.RoughtimeProcess -and -not $activeServers.RoughtimeProcess.HasExited) {
                    [void]$activeServers.RoughtimeProcess.WaitForExit(5000)
                }
                $roughtimeOutput = Get-Content -LiteralPath $activeServers.RoughtimeLog -Raw
                if (($activeServers.RoughtimeProcess -and
                        (-not $activeServers.RoughtimeProcess.HasExited -or
                         $activeServers.RoughtimeProcess.ExitCode -ne 0)) -or
                    -not $roughtimeOutput.Contains('result=PASS operators=3 simulated_independence=yes')) {
                    throw "NAVHTTPS17 multi-source fixture did not complete its signed acquisition exchanges successfully: $($activeServers.RoughtimeLog)"
                }
            }
            if ($GuestDnsQualification -and $scenario.Name -eq 'production_validated') {
                $scenarioChecks = @($scenarioChecks | Where-Object {
                    $_ -ne '[NAVIGATOR-SMOKE] https.case.policy_validated.dns_resolution_source=controlled-smoke-gateway-map'
                })
                $scenarioChecks += '[NAVIGATOR-SMOKE] https.case.policy_validated.dns_resolution_source=kernel-dns-udp'
            }
            if ($enableRealPublicProbeForScenario) {
                $scenarioChecks = @($scenarioChecks | Where-Object { $_ -ne "[NAVIGATOR-SMOKE] result=PASS" })
            }
            $missing = Test-NavigatorKernelSmokeOutput -Output $runOutput -Contains $scenarioChecks -RegexChecks $scenario.RegexChecks
            if ($scenario.Name -in @('production_navhttps19_original_violation', 'production_navhttps19_unsupported_uri')) {
                $httpsFixtureLog = if (Test-Path -LiteralPath $activeServers.HttpsLog -PathType Leaf) {
                    Get-Content -LiteralPath $activeServers.HttpsLog -Raw
                } else { '' }
                if ($httpsFixtureLog -match '"GET /navigator-policy/ok\.html HTTP/1\.1" 200') {
                    $missing += 'Rejected Name Constraints chain unexpectedly delivered the controlled HTTPS response.'
                }
            }
            if ($GuestDnsQualification -and $scenario.Name -eq 'production_validated') {
                $dnsFields = @{}
                foreach ($match in [regex]::Matches($runOutput, '(?m)^\[NAVIGATOR-SMOKE\] guest_dns\.([a-z_]+)=([^\r\n]+)')) {
                    $dnsFields[$match.Groups[1].Value] = $match.Groups[2].Value.Trim()
                }
                $testAMissing = @()
                $testAExpectedFields = [ordered]@{
                    enabled = 'yes'
                    hostname = 'example.com'
                    resolution_source = 'kernel-dns-udp'
                    cache_flushed = 'yes'
                    server = '10.0.2.3'
                    destination_port = '53'
                    reply_source = '10.0.2.3:53'
                    reply_source_validated = 'yes'
                    dns_result = 'PASS'
                    tcp_handoff = 'attempted'
                    test_a_outcome = 'PASS'
                }
                foreach ($key in $testAExpectedFields.Keys) {
                    if ($dnsFields[$key] -ne $testAExpectedFields[$key]) {
                        $testAMissing += "Test A evidence mismatch: $key expected '$($testAExpectedFields[$key])', got '$($dnsFields[$key])'."
                    }
                }
                if (($dnsFields['tcp_connect_result'] -notin @('PASS', 'FAIL')) -or
                    ($dnsFields['external_network_status'] -notin @('available', 'unavailable')) -or
                    (($dnsFields['tcp_connect_result'] -eq 'PASS') -ne ($dnsFields['external_network_status'] -eq 'available'))) {
                    $testAMissing += 'Test A did not report external TCP availability separately from guest DNS resolution.'
                }
                if ($dnsFields['resolved_ip'] -notmatch '^(?:[0-9]{1,3}\.){3}[0-9]{1,3}$' -or
                    $dnsFields['tcp_target'] -ne "$($dnsFields['resolved_ip']):443" -or
                    $dnsFields['query_id'] -notmatch '^[1-9][0-9]*$' -or
                    $dnsFields['source_port'] -notmatch '^(?:4915[2-9]|49[2-9][0-9]|[5-9][0-9]{3}|[1-6][0-9]{4}|6553[0-5])$' -or
                    [int]$dnsFields['query_bytes'] -le 0 -or [int]$dnsFields['reply_bytes'] -le 0 -or
                    [int]$dnsFields['send_attempts'] -le 0 -or [int]$dnsFields['answer_count'] -le 0) {
                    $testAMissing += 'Test A did not record a transmitted DNS A query, valid reply, parsed IPv4 address, and TCP handoff target.'
                }
                if (-not (Test-Path -LiteralPath $guestDnsPcapPath -PathType Leaf)) {
                    $testAMissing += "Guest DNS packet capture is missing: $guestDnsPcapPath"
                } else {
                    $pcapEvidence = & $python (Join-Path $Root 'scripts\verify-navigator-dns-pcap.py') `
                        --pcap $guestDnsPcapPath --hostname $dnsFields['hostname'] `
                        --address $dnsFields['resolved_ip'] --query-id $dnsFields['query_id'] `
                        --resolver '10.0.2.3' --resolver-port 53 2>&1
                    $pcapCode = $LASTEXITCODE
                    $pcapEvidence | ForEach-Object { Write-Host $_ }
                    if ($pcapCode -ne 0) {
                        $testAMissing += "Test A independent guest DNS packet verification failed (exit $pcapCode)."
                    }
                }

                $testAExecuted = $runOutput.Contains('[NAVIGATOR-SMOKE] guest_dns.enabled=yes')
                $testAOutcome = if (-not $testAExecuted) { 'NOT_RUN' } elseif ($testAMissing.Count -eq 0) { 'PASS' } else { 'FAIL' }
                $tcpExternalStatus = if ($dnsFields['tcp_connect_result'] -eq 'PASS') { 'available' } else { 'unavailable' }
                Write-Host ("[NAVIGATOR-GUEST-DNS] test_a_outcome={0} required_executed={1} passed={2} failed={3} external_network={4} tcp_connect_result={5}" -f `
                    $testAOutcome, [int]$testAExecuted, [int]($testAOutcome -eq 'PASS'), [int]($testAOutcome -eq 'FAIL'),
                    $dnsFields['external_network_status'], $dnsFields['tcp_connect_result'])
                if ($testAOutcome -ne 'PASS') { $missing += $testAMissing }

                $policyDnsFields = @{}
                foreach ($match in [regex]::Matches($runOutput, '(?m)^\[NAVIGATOR-SMOKE\] https\.case\.policy_validated\.([a-z_]+)=([^\r\n]+)')) {
                    $policyDnsFields[$match.Groups[1].Value] = $match.Groups[2].Value.Trim()
                }
                $testBMissing = @()
                $testBExpectedFields = [ordered]@{
                    dns_used = 'yes'
                    dns_hostname = 'prod.guidexos.test'
                    dns_resolved_ip = '10.0.2.2'
                    dns_resolution_source = 'kernel-dns-udp'
                    dns_result = 'PASS'
                    dns_server = '10.0.2.2'
                    dns_destination_port = '55353'
                    dns_reply_source = '10.0.2.2:55353'
                    dns_reply_source_validated = 'yes'
                    tcp_connect_result = 'PASS'
                    tcp_target = '10.0.2.2:8443'
                    certificate_validated = 'yes'
                    hostname_validated = 'yes'
                    body_bounded = 'yes'
                    expected_content = 'yes'
                }
                foreach ($key in $testBExpectedFields.Keys) {
                    if ($policyDnsFields[$key] -ne $testBExpectedFields[$key]) {
                        $testBMissing += "Test B evidence mismatch: $key expected '$($testBExpectedFields[$key])', got '$($policyDnsFields[$key])'."
                    }
                }
                if ($policyDnsFields['dns_query_id'] -notmatch '^[1-9][0-9]*$' -or
                    $policyDnsFields['dns_query_bytes'] -notmatch '^[1-9][0-9]*$' -or
                    $policyDnsFields['dns_reply_bytes'] -notmatch '^[1-9][0-9]*$' -or
                    $policyDnsFields['dns_accepted_replies'] -notmatch '^[1-9][0-9]*$' -or
                    $policyDnsFields['dns_answer_count'] -notmatch '^[1-9][0-9]*$' -or
                    $policyDnsFields['parsed_blocks'] -notmatch '^[1-9][0-9]*$') {
                    $testBMissing += 'Test B did not record a non-empty controlled DNS response and Navigator document delivery.'
                }
                if (-not (Test-Path -LiteralPath $guestDnsPcapPath -PathType Leaf)) {
                    $testBMissing += "Guest DNS packet capture is missing: $guestDnsPcapPath"
                } else {
                    $policyPcapEvidence = & $python (Join-Path $Root 'scripts\verify-navigator-dns-pcap.py') `
                        --pcap $guestDnsPcapPath --hostname 'prod.guidexos.test' `
                        --address '10.0.2.2' --query-id $policyDnsFields['dns_query_id'] `
                        --resolver '10.0.2.2' --resolver-port 55353 2>&1
                    $policyPcapCode = $LASTEXITCODE
                    $policyPcapEvidence | ForEach-Object { Write-Host $_ }
                    if ($policyPcapCode -ne 0) {
                        $testBMissing += "Test B independent guest DNS packet verification failed (exit $policyPcapCode)."
                    }
                }
                $dnsFixtureRows = @()
                if (Test-Path -LiteralPath $activeServers.DnsLog -PathType Leaf) {
                    foreach ($line in Get-Content -LiteralPath $activeServers.DnsLog) {
                        try { $dnsFixtureRows += $line | ConvertFrom-Json -ErrorAction Stop } catch { }
                    }
                }
                $dnsQueryId = [int]$policyDnsFields['dns_query_id']
                $fixtureQuery = @($dnsFixtureRows | Where-Object {
                    $_.event -eq 'query' -and $_.qname -eq 'prod.guidexos.test' -and
                    $_.qtype -eq 1 -and $_.id -eq $dnsQueryId
                })
                $fixtureResponse = @($dnsFixtureRows | Where-Object {
                    $_.event -eq 'response' -and $_.qname -eq 'prod.guidexos.test' -and
                    $_.id -eq $dnsQueryId -and $_.rcode -eq 0 -and $_.answer -eq '10.0.2.2'
                })
                if ($fixtureQuery.Count -eq 0 -or $fixtureResponse.Count -eq 0) {
                    $testBMissing += 'Controlled DNS fixture log lacks the matching request/response and 10.0.2.2 answer.'
                }
                $testBExecuted = $runOutput.Contains('[NAVIGATOR-SMOKE] https.case.policy_validated.requested_url=')
                $testBOutcome = if (-not $testBExecuted) { 'NOT_RUN' } elseif ($testBMissing.Count -eq 0) { 'PASS' } else { 'FAIL' }
                Write-Host ("[NAVIGATOR-GUEST-DNS] test_b_outcome={0} required_executed={1} passed={2} failed={3} static_mapping=disabled_for_controlled_host dns_query_id={4}" -f `
                    $testBOutcome, [int]$testBExecuted, [int]($testBOutcome -eq 'PASS'), [int]($testBOutcome -eq 'FAIL'),
                    $policyDnsFields['dns_query_id'])
                if ($testBOutcome -ne 'PASS') { $missing += $testBMissing }
            }
            if ($scenario.Name -eq "production_validated" -and
                $runOutput.Contains("[NAVIGATOR-SMOKE] tls_smoke.local_ready=yes")) {
                $missing += Test-NavigatorKernelSmokeTlsClientHelloEvidence -HttpsLogPath $activeServers.HttpsLog
            }
            if ($scenario.Name -eq 'production_validated') {
                $httpsFixtureLog = if (Test-Path -LiteralPath $activeServers.HttpsLog -PathType Leaf) {
                    Get-Content -LiteralPath $activeServers.HttpsLog -Raw
                } else { '' }
                if ($httpsFixtureLog -notmatch '"GET /navigator-policy/ok\.html HTTP/1\.1" 200') {
                    $missing += 'Controlled HTTPS fixture did not log the expected HTTP/1.1 request and 200 response.'
                }
                if ($httpsFixtureLog -notmatch '"GET /navigator-policy/redirect-downgrade HTTP/1\.1" 302') {
                    $missing += 'Controlled HTTPS fixture did not log the expected downgrade redirect request.'
                }
                $qualificationOutcome = Get-NavigatorHttpsQualificationOutcome `
                    -Attempted $true `
                    -Output $runOutput `
                    -RequiredCaseNames $requiredHttpsCaseNames `
                    -AssertionsPassed ($missing.Count -eq 0)
                $qualificationOutcomeReported = $true
                Write-Host ("[NAVIGATOR-HTTPS-QUALIFICATION] outcome={0} required_executed={1} passed={2} failed={3} blocked={4} skipped={5} reason=`"{6}`"" -f `
                    $qualificationOutcome.Outcome, $qualificationOutcome.Executed, $qualificationOutcome.Passed,
                    $qualificationOutcome.Failed, $qualificationOutcome.Blocked, $qualificationOutcome.Skipped,
                    $qualificationOutcome.Reason)
                if ($qualificationOutcome.Outcome -ne 'PASS') {
                    $missing += "Required HTTPS qualification outcome was $($qualificationOutcome.Outcome): $($qualificationOutcome.Reason)"
                }
            }
            if ($enableRealPublicProbeForScenario) {
                $probeCheck = Test-NavigatorKernelSmokeRealPublicProbeOutput `
                    -Output $runOutput `
                    -Target $realPublicProbeTarget `
                    -RequireSuccess:$realPublicProbeRequired
                $missing += $probeCheck.Missing
                if ($probeCheck.Result) {
                    Write-Host "Real public HTTPS probe result for '$($scenario.Name)': $($probeCheck.Result)"
                }
            }
            if ($missing.Count -eq 0) {
                Write-Host "Kernel Navigator smoke scenario '$($scenario.Name)' PASS. Serial log: $($run.SerialLog)"
            } else {
                Write-Host "Kernel Navigator smoke scenario '$($scenario.Name)' FAIL. Serial log: $($run.SerialLog)" -ForegroundColor Red
                foreach ($item in $missing) {
                    Write-Host "Missing [$($scenario.Name)]: $item" -ForegroundColor Red
                }
                $scenarioFailures += [pscustomobject]@{
                    Name = $scenario.Name
                    SerialLog = $run.SerialLog
                    Missing = $missing
                }
            }
        } finally {
            Stop-NavigatorKernelSmokeServers -Servers $activeServers
            $activeServers = $null
        }
        } catch {
            if ($scenario.Name -eq 'production_validated' -and -not $qualificationOutcomeReported) {
                Write-NavigatorHttpsQualificationBlocked -Reason $_.Exception.Message
            }
            throw
        }
    }
} finally {
    Stop-NavigatorKernelSmokeServers -Servers $activeServers
    Restore-NavigatorKernelSmokeEnvironment
    Restore-NavigatorSmokeDirectoryState -State $downloadsState
    [Environment]::SetEnvironmentVariable('GXOS_NAVIGATOR_QEMU_NET_DUMP', $oldQemuNetDumpPath, 'Process')
    if (Test-Path $oversizedCaFixture) {
        Remove-Item -LiteralPath $oversizedCaFixture -Force -ErrorAction SilentlyContinue
    }
}

if (@($selectedScenarios | Where-Object { $_.Name -eq 'production_validated' }).Count -eq 0) {
    $notRunOutcome = Get-NavigatorHttpsQualificationOutcome `
        -Attempted $false `
        -Output '' `
        -RequiredCaseNames $requiredHttpsCaseNames `
        -AssertionsPassed $false
    Write-Host ("[NAVIGATOR-HTTPS-QUALIFICATION] outcome={0} required_executed={1} passed={2} failed={3} blocked={4} skipped={5} reason=`"{6}`"" -f `
        $notRunOutcome.Outcome, $notRunOutcome.Executed, $notRunOutcome.Passed, $notRunOutcome.Failed,
        $notRunOutcome.Blocked, $notRunOutcome.Skipped, $notRunOutcome.Reason)
}

if ($scenarioFailures.Count -eq 0) {
    Write-Host "Kernel Navigator smoke PASS across all scenarios."
    exit 0
}

Write-Host "Kernel Navigator smoke FAIL." -ForegroundColor Red
foreach ($failure in $scenarioFailures) {
    Write-Host "Scenario '$($failure.Name)' failed. Serial log: $($failure.SerialLog)" -ForegroundColor Red
}
exit 1

