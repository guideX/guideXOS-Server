[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$IdeRoot,

    [Parameter(Mandatory = $true)]
    [string]$OutputRoot,

    [string]$ExpectedIdeCommit = 'c1acdb975984f4c0d0c7c3bbcb87d710debfc966',
    [string]$ExpectedSdkCommit = '1afb8f67d2cb6ad3ba05abc514269c8a0e67638f',
    [string]$ToolchainRoot = 'C:\Program Files\LLVM\bin'
)

$ErrorActionPreference = 'Stop'

function Get-GitValue {
    param(
        [Parameter(Mandatory = $true)][string]$Repository,
        [Parameter(Mandatory = $true)][string[]]$Arguments
    )

    $value = & git -C $Repository @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Git command failed in repository $Repository; arguments: $($Arguments -join ' ')"
    }
    return (($value | Out-String).Trim())
}

function Test-PathOverlap {
    param(
        [Parameter(Mandatory = $true)][string]$First,
        [Parameter(Mandatory = $true)][string]$Second
    )

    $firstPath = [IO.Path]::GetFullPath($First).TrimEnd('\', '/')
    $secondPath = [IO.Path]::GetFullPath($Second).TrimEnd('\', '/')
    $firstPrefix = $firstPath + [IO.Path]::DirectorySeparatorChar
    $secondPrefix = $secondPath + [IO.Path]::DirectorySeparatorChar
    return [string]::Equals($firstPath, $secondPath, [StringComparison]::OrdinalIgnoreCase) -or
        $firstPath.StartsWith($secondPrefix, [StringComparison]::OrdinalIgnoreCase) -or
        $secondPath.StartsWith($firstPrefix, [StringComparison]::OrdinalIgnoreCase)
}

function Invoke-LoggedPowerShell {
    param(
        [Parameter(Mandatory = $true)][string[]]$Arguments,
        [Parameter(Mandatory = $true)][string]$LogPath,
        [Parameter(Mandatory = $true)][string]$WorkingDirectory
    )

    Push-Location -LiteralPath $WorkingDirectory
    $previousErrorActionPreference = $ErrorActionPreference
    try {
        # Windows PowerShell 5.1 promotes native stderr to ErrorRecord objects.
        # Compiler warnings must stay in the log instead of aborting a valid build.
        $ErrorActionPreference = 'Continue'
        & $script:PowerShellExe @Arguments *> $LogPath
        $exitCode = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previousErrorActionPreference
        Pop-Location
    }
    if ($exitCode -ne 0) {
        Get-Content -LiteralPath $LogPath -Tail 80
        throw "PowerShell command failed with exit code $exitCode. Log: $LogPath"
    }
}

$ServerRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$IdeRoot = [IO.Path]::GetFullPath($IdeRoot)
$OutputRoot = [IO.Path]::GetFullPath($OutputRoot)
$ToolchainRoot = [IO.Path]::GetFullPath($ToolchainRoot)
$PowerShellCommand = Get-Command powershell.exe -ErrorAction Stop
$PowerShellExe = $PowerShellCommand.Source

if (-not (Test-Path -LiteralPath $IdeRoot -PathType Container)) {
    throw "IDE checkout does not exist: $IdeRoot"
}
if (-not (Test-Path -LiteralPath $ToolchainRoot -PathType Container)) {
    throw "LLVM toolchain directory does not exist: $ToolchainRoot"
}
if ($PSVersionTable.PSVersion.Major -ne 5 -or $PSVersionTable.PSVersion.Minor -ne 1) {
    throw 'Run this staging script with Windows PowerShell 5.1.'
}
if ((Test-PathOverlap -First $OutputRoot -Second $ServerRoot) -or
    (Test-PathOverlap -First $OutputRoot -Second $IdeRoot)) {
    throw 'OutputRoot must not overlap the Server or IDE checkout.'
}
if (Test-Path -LiteralPath $OutputRoot) {
    throw "OutputRoot already exists; choose a new isolated path: $OutputRoot"
}

$actualIdeCommit = Get-GitValue -Repository $IdeRoot -Arguments @('rev-parse', 'HEAD')
if ($actualIdeCommit -ne $ExpectedIdeCommit) {
    throw "IDE HEAD mismatch. Expected $ExpectedIdeCommit; found $actualIdeCommit."
}

$serverHead = Get-GitValue -Repository $ServerRoot -Arguments @('rev-parse', 'HEAD')
$expectedSdkTree = Get-GitValue -Repository $ServerRoot -Arguments @(
    'rev-parse',
    ('{0}:sdk/include' -f $ExpectedSdkCommit)
)
$currentSdkTree = Get-GitValue -Repository $ServerRoot -Arguments @('rev-parse', 'HEAD:sdk/include')
if ($currentSdkTree -ne $expectedSdkTree) {
    throw "The current Server SDK include tree does not match $ExpectedSdkCommit."
}

$clang = Join-Path $ToolchainRoot 'clang++.exe'
$linker = Join-Path $ToolchainRoot 'ld.lld.exe'
$objcopy = Join-Path $ToolchainRoot 'llvm-objcopy.exe'
foreach ($tool in @($clang, $linker, $objcopy)) {
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) {
        throw "Required tool is missing: $tool"
    }
}
if (-not (Get-Command g++.exe -ErrorAction SilentlyContinue) -and
    -not (Test-Path -LiteralPath 'C:\mingw64\bin\g++.exe' -PathType Leaf)) {
    throw 'MinGW g++ is required for the IDE hosted build checks.'
}

New-Item -ItemType Directory -Path $OutputRoot | Out-Null
$SdkStageRoot = Join-Path $OutputRoot 'server-sdk'
$SdkInclude = Join-Path $SdkStageRoot 'include'
New-Item -ItemType Directory -Path $SdkStageRoot | Out-Null
Copy-Item -LiteralPath (Join-Path $ServerRoot 'sdk\include') -Destination $SdkInclude -Recurse

$MinGWRoot = 'C:\mingw64\bin'
if ((Test-Path -LiteralPath $MinGWRoot -PathType Container) -and
    $env:PATH -notlike "*$MinGWRoot*") {
    $env:PATH = "$MinGWRoot;$env:PATH"
}
if ($env:PATH -notlike "*$ToolchainRoot*") {
    $env:PATH = "$ToolchainRoot;$env:PATH"
}

$SourceArchive = Join-Path $OutputRoot ("ide-source-{0}.zip" -f $ExpectedIdeCommit)
$archiveArguments = @(
    '-C', $IdeRoot, 'archive', '--format=zip',
    ("--output={0}" -f $SourceArchive),
    $ExpectedIdeCommit
)
& git @archiveArguments
if ($LASTEXITCODE -ne 0) {
    throw 'Could not export the pinned IDE commit.'
}

$runNames = @('run-a', 'run-b')
$packageArtifacts = @()
$packageAudits = @()
$clangVersion = ((& $clang '--version' 2>&1 | Select-Object -First 1) | Out-String).Trim()
$linkerVersion = ((& $linker '--version' 2>&1 | Select-Object -First 1) | Out-String).Trim()
$objcopyVersion = ((& $objcopy '--version' 2>&1 | Select-Object -Last 1) | Out-String).Trim()
$gxxCommand = Get-Command g++.exe -ErrorAction SilentlyContinue
$gxxPath = if ($gxxCommand) { $gxxCommand.Source } else { 'C:\mingw64\bin\g++.exe' }
$gxxVersion = ((& $gxxPath '--version' 2>&1 | Select-Object -First 1) | Out-String).Trim()

foreach ($runName in $runNames) {
    $runLabel = $runName.Substring($runName.Length - 1)
    $SourceRoot = Join-Path $OutputRoot ("source-{0}" -f $runLabel)
    $PackageServerRoot = Join-Path $OutputRoot $runName
    New-Item -ItemType Directory -Path $SourceRoot,$PackageServerRoot | Out-Null
    Expand-Archive -LiteralPath $SourceArchive -DestinationPath $SourceRoot

    foreach ($fixtureName in @('debugger-phase8', 'debugger-phase9', 'debugger-phase10')) {
        $fixtureScript = Join-Path $SourceRoot ("tests\fixtures\{0}\build.ps1" -f $fixtureName)
        $fixtureLog = Join-Path $OutputRoot ("{0}-{1}.log" -f $runName, $fixtureName)
        $fixtureArgs = @(
            '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $fixtureScript,
            '-SdkInclude', $SdkInclude,
            '-ToolchainRoot', $ToolchainRoot,
            '-Configuration', 'DebugSymbols'
        )
        if ($fixtureName -ne 'debugger-phase9') {
            $fixtureArgs += '-SkipReadElf'
        }
        Invoke-LoggedPowerShell -Arguments $fixtureArgs -LogPath $fixtureLog -WorkingDirectory $SourceRoot
    }

    foreach ($architecture in @('amd64', 'arm64')) {
        $buildLog = Join-Path $OutputRoot ("{0}-{1}.log" -f $runName, $architecture)
        $buildArgs = @(
            '-NoProfile', '-ExecutionPolicy', 'Bypass',
            '-File', (Join-Path $SourceRoot 'build.ps1'),
            '-ServerRoot', $PackageServerRoot,
            '-SdkInclude', $SdkInclude,
            '-Configuration', 'DebugSymbols',
            '-TargetArchitecture', $architecture
        )
        Invoke-LoggedPowerShell -Arguments $buildArgs -LogPath $buildLog -WorkingDirectory $SourceRoot
    }

    $PackageRoot = Join-Path $PackageServerRoot 'Apps\DeveloperStudio'
    $Validator = Join-Path $SourceRoot 'tests\validate-developer-studio-package.ps1'
    $auditLog = Join-Path $OutputRoot ("{0}-package-audit.log" -f $runName)
    $auditArgs = @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass',
        '-File', $Validator,
        '-ServerRoot', $PackageServerRoot,
        '-PackageRoot', $PackageRoot
    )
    Invoke-LoggedPowerShell -Arguments $auditArgs -LogPath $auditLog -WorkingDirectory $SourceRoot
    $packageAudits += [PSCustomObject]@{ run = $runName; result = 'PASS'; log = $auditLog }

    foreach ($relativePath in @(
        'app.json',
        'bin\amd64\developerstudio.elf',
        'bin\arm64\developerstudio.elf'
    )) {
        $artifactPath = Join-Path $PackageRoot $relativePath
        $artifact = Get-Item -LiteralPath $artifactPath
        $packageArtifacts += [PSCustomObject]@{
            run = $runName
            relativePath = $relativePath.Replace('\', '/')
            path = $artifactPath
            bytes = $artifact.Length
            sha256 = (Get-FileHash -LiteralPath $artifactPath -Algorithm SHA256).Hash
        }
    }
}

foreach ($relativePath in @(
    'app.json',
    'bin\amd64\developerstudio.elf',
    'bin\arm64\developerstudio.elf'
)) {
    $normalizedPath = $relativePath.Replace('\', '/')
    $first = @($packageArtifacts | Where-Object {
        $_.run -eq 'run-a' -and $_.relativePath -eq $normalizedPath
    })[0]
    $second = @($packageArtifacts | Where-Object {
        $_.run -eq 'run-b' -and $_.relativePath -eq $normalizedPath
    })[0]
    if ($first.sha256 -ne $second.sha256 -or $first.bytes -ne $second.bytes) {
        throw "Independent package runs differ for $relativePath."
    }
}

$manifestPath = Join-Path $OutputRoot 'PROD4-package-provenance.json'
$manifest = [ordered]@{
    schemaVersion = 1
    createdAtUtc = [DateTime]::UtcNow.ToString('o')
    outcome = 'PACKAGE_ONLY_GUEST_IMAGE_BLOCKED'
    source = [ordered]@{
        ideRoot = $IdeRoot
        ideCommit = $actualIdeCommit
        serverRoot = $ServerRoot
        serverHead = $serverHead
        sdkReferenceCommit = $ExpectedSdkCommit
        sdkTree = $currentSdkTree
    }
    build = [ordered]@{
        script = (Join-Path $IdeRoot 'build.ps1')
        configuration = 'DebugSymbols'
        architectures = @('amd64', 'arm64')
        powershell = $PSVersionTable.PSVersion.ToString()
        toolchain = [ordered]@{
            clang = $clangVersion
            lld = $linkerVersion
            objcopy = $objcopyVersion
            gxx = $gxxVersion
        }
        fixtureBuilds = @('debugger-phase8', 'debugger-phase9', 'debugger-phase10')
        packageAudits = $packageAudits
    }
    reproducibility = [ordered]@{
        independentRuns = @('run-a', 'run-b')
        result = 'PASS'
        artifacts = $packageArtifacts
    }
    guestImage = $null
    blocker = 'The available Server v0.5 build procedure does not define an authenticated /Apps/DeveloperStudio installation path or separate writable project-data volume.'
}
[IO.File]::WriteAllText(
    $manifestPath,
    ($manifest | ConvertTo-Json -Depth 12),
    (New-Object System.Text.UTF8Encoding($false))
)
$manifestHash = (Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash
Write-Host ("PROD4 package staging passed. OutputRoot={0}" -f $OutputRoot)
Write-Host ("PROD4 package provenance={0}" -f $manifestPath)
Write-Host ("PROD4 package provenance SHA256={0}" -f $manifestHash)
