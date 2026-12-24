#
# guideXOS Complete Build Script
#
# Builds: Bootloader + Kernel + Sets up ESP
# Usage: .\build-uefi.ps1 [-Clean] [-SkipKernel] [-RunQemu]
#
# Copyright (c) 2024 guideX
#

param(
    [switch]$Clean,
    [switch]$SkipKernel,
    [switch]$RunQemu,
    [switch]$FsTest,
    [switch]$Fat32Only,
    [switch]$Ext4Only,
    [switch]$Debug,
    [switch]$WaitGdb,
    [string]$Memory = "1024M",
    [string]$Arch = "amd64",
    [ValidateSet('Development', 'ServerV03PacManOnly', 'ServerV03PublicPreviewPacManOnly')]
    [string]$ReleaseProfile = 'Development'
)

$ErrorActionPreference = "Stop"
$PowerShellUtilityModule = Join-Path $PSHOME 'Modules\Microsoft.PowerShell.Utility\Microsoft.PowerShell.Utility.psd1'
Import-Module -Name $PowerShellUtilityModule -ErrorAction Stop

Write-Host "====================================" -ForegroundColor Cyan
Write-Host "  guideXOS Complete Build System" -ForegroundColor Cyan
Write-Host "====================================" -ForegroundColor Cyan
Write-Host "  Build identity: GXOS-LARGE-FILE-PASTE-TRACE-V1" -ForegroundColor Cyan
Write-Host "  Build probe ID: GXOS-LFPASTE-20260726-02" -ForegroundColor Cyan
Write-Host ""

$RootDir = $PSScriptRoot
Import-Module -Name (Join-Path $RootDir 'scripts\release-build-integrity.psm1') -Force
Import-Module -Name (Join-Path $RootDir 'scripts\native-elf-stack-gate.psm1') -Force
Import-Module -Name (Join-Path $RootDir 'scripts\native-elf-admission.psm1') -Force
$ReleaseProfileContract = Get-ReleaseProfileContract -Profile $ReleaseProfile
Write-Host "Release profile: $ReleaseProfile (Native ELF packages: $($ReleaseProfileContract.PackageNames -join ', '))" -ForegroundColor Cyan
$DeveloperStudioSignedOffIdentity = Get-DeveloperStudioSignedOffIdentity
$ProcessEnvironmentScript = Join-Path $RootDir "scripts\process_environment.ps1"
. $ProcessEnvironmentScript
Normalize-ProcessEnvironment
. (Join-Path $RootDir "scripts\qemu-secure-rng-args.ps1")
. (Join-Path $RootDir "scripts\build-native-command.ps1")
$KernelDir = Join-Path $RootDir "kernel"
$BootloaderDir = Join-Path $RootDir "guideXOSBootLoader"
$DiskDir = Join-Path $RootDir "disks"
$KernelBuildSkipped = $false
$WallpaperRuntimeImageBuilt = $false
$SkipWallpaperRuntimeImageBuild = $ReleaseProfile -eq 'Development' -and $env:GXOS_SKIP_WALLPAPER_RUNTIME_IMAGE_BUILD -eq "1"
$BuildId = if ([string]::IsNullOrWhiteSpace($env:GXOS_RELEASE_BUILD_ID)) {
    [Guid]::NewGuid().ToString('D')
} else {
    try { [Guid]::Parse($env:GXOS_RELEASE_BUILD_ID).ToString('D') } catch { throw "ERROR: GXOS_RELEASE_BUILD_ID is not a valid GUID." }
}
$ProfileStagingRoot = $null
$RuntimeStagingRoot = Join-Path $RootDir ("out\build-staging\" + $BuildId)
$PacmanPackageOutputDir = Join-Path $RootDir 'Apps\PacMan'
if ($ReleaseProfile -in @('ServerV03PacManOnly', 'ServerV03PublicPreviewPacManOnly')) {
    $ProfileStagingRoot = Join-Path $RootDir ("out\release-profile\" + $BuildId)
    if ((Test-Path -LiteralPath $ProfileStagingRoot) -or (Test-Path -LiteralPath $RuntimeStagingRoot)) {
        throw "ERROR: Release staging path already exists for build ID $BuildId; refusing duplicate execution or stale artifact reuse. ESP root: $ProfileStagingRoot; runtime stage: $RuntimeStagingRoot"
    }
    New-Item -ItemType Directory -Path $ProfileStagingRoot -Force | Out-Null
    $ESPDir = Join-Path $ProfileStagingRoot 'ESP'
    $PacmanPackageOutputDir = Join-Path $ProfileStagingRoot 'packages\PacMan'
} else {
    $ESPDir = Join-Path $RootDir 'ESP'
}
if ($ProfileStagingRoot) {
    Write-Host "Release build ID: $BuildId" -ForegroundColor Cyan
    Write-Host "Release profile output: $ProfileStagingRoot" -ForegroundColor Cyan
}
$sourceCommitOutput = & git -C $RootDir rev-parse HEAD 2>$null
$sourceCommitExitCode = $LASTEXITCODE
if ($sourceCommitExitCode -ne 0 -or [string]::IsNullOrWhiteSpace($sourceCommitOutput)) {
    throw "ERROR: Could not record the source Git commit for this build."
}
$BuildSourceCommit = ([string]$sourceCommitOutput).Trim()
$sourceWorktreeStatus = @(& git -C $RootDir status --porcelain=v1 --untracked-files=all 2>$null)
if ($LASTEXITCODE -ne 0) { throw 'ERROR: Could not capture the source worktree state for the release receipt.' }
if ($ReleaseProfileContract.PublicPreviewSecurity -and $sourceWorktreeStatus.Count -gt 0) {
    throw 'ERROR: The public-preview security profile requires a clean source checkout with no untracked build inputs.'
}
if ($ReleaseProfileContract.PublicPreviewSecurity -and $Arch -ne 'amd64') {
    throw 'ERROR: The public-preview security profile is qualified only for AMD64.'
}
$CxxCommand = Get-Command g++ -ErrorAction SilentlyContinue
$LinkerCommand = Get-Command ld -ErrorAction SilentlyContinue
$AssemblerCommand = Get-Command nasm -ErrorAction SilentlyContinue
$CxxVersion = if ($CxxCommand) { ((& $CxxCommand.Source --version 2>$null | Select-Object -First 1) -join '').Trim() } else { 'unavailable' }
$LinkerVersion = if ($LinkerCommand) { ((& $LinkerCommand.Source --version 2>$null | Select-Object -First 1) -join '').Trim() } else { 'unavailable' }
$AssemblerVersion = if ($AssemblerCommand) { ((& $AssemblerCommand.Source -v 2>&1 | Select-Object -First 1) -join '').Trim() } else { 'unavailable' }
$MbedTlsProfilePath = Join-Path $RootDir 'guidexos\mbedtls_profile.json'
$AbiHeaderPath = Join-Path $RootDir 'sdk\include\guidexos\abi.h'
$KernelFlagReceipt = @()
if ($ReleaseProfileContract.PublicPreviewSecurity) { $KernelFlagReceipt += '-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE' }
if (-not [string]::IsNullOrWhiteSpace($env:EXTRA_CFLAGS)) { $KernelFlagReceipt += $env:EXTRA_CFLAGS.Trim() }
$WallpaperInputRecords = @()
$WallpaperInputRoot = Join-Path $RootDir 'assets\Backgrounds'
$WallpaperInputNames = @('blueflower','dinos','flower','guidexosspace','guidexosspace3','redflower','ameoba','ameobagx','tronporche','Wallpaper2','merlin','merlin2','greenmedow','cpu','mountains')
foreach ($wallpaperName in $WallpaperInputNames) {
    foreach ($suffix in @('.png', '_thumb.png')) {
        $relative = "assets/Backgrounds/$wallpaperName$suffix"
        $inputPath = Join-Path $WallpaperInputRoot ("$wallpaperName$suffix")
        if (Test-Path -LiteralPath $inputPath -PathType Leaf) {
            $inputItem = Get-Item -LiteralPath $inputPath
            $inputHash = (Get-FileHash -LiteralPath $inputPath -Algorithm SHA256).Hash.ToLowerInvariant()
            $WallpaperInputRecords += "$relative|$($inputItem.Length)|$inputHash"
        }
    }
}
$BuildStartedAtUtc = [DateTime]::UtcNow.ToString('o')
$BuildIdentityPath = Join-Path $ESPDir "build-identity.txt"
$script:BuildIdentity = [ordered]@{
    schemaVersion = '2'
    buildId = $BuildId
    releaseProfile = $ReleaseProfile
    buildStatus = 'in_progress'
    sourceCommit = $BuildSourceCommit
    architecture = $Arch
    startedAtUtc = $BuildStartedAtUtc
    sourceWorktreeCleanAtBuildStart = ([string]($sourceWorktreeStatus.Count -eq 0)).ToLowerInvariant()
    sourceWorktreeStatusAtBuildStart = ($sourceWorktreeStatus -join ' | ')
    wallpaperInputInventory = ($WallpaperInputRecords -join ';')
    publicPreviewSecurityPolicy = $(if ($ReleaseProfileContract.PublicPreviewSecurity) { 'S22R18-PacMan-ReadOnly-Boot-Image-v1' } else { 'not_enabled' })
    kernelCompiler = $(if ($CxxCommand) { $CxxCommand.Source } else { 'unavailable' })
    kernelCompilerVersion = $CxxVersion
    kernelLinker = $(if ($LinkerCommand) { $LinkerCommand.Source } else { 'unavailable' })
    kernelLinkerVersion = $LinkerVersion
    kernelAssembler = $(if ($AssemblerCommand) { $AssemblerCommand.Source } else { 'unavailable' })
    kernelAssemblerVersion = $AssemblerVersion
    mbedTlsProfileSha256 = $(if (Test-Path -LiteralPath $MbedTlsProfilePath -PathType Leaf) { (Get-FileHash -LiteralPath $MbedTlsProfilePath -Algorithm SHA256).Hash.ToLowerInvariant() } else { 'missing' })
    sdkAbiHeaderSha256 = $(if (Test-Path -LiteralPath $AbiHeaderPath -PathType Leaf) { (Get-FileHash -LiteralPath $AbiHeaderPath -Algorithm SHA256).Hash.ToLowerInvariant() } else { 'missing' })
    kernelProfileFlags = $(if ($KernelFlagReceipt.Count -gt 0) { $KernelFlagReceipt -join ' ' } else { 'none' })
    identity = 'GXOS-LARGE-FILE-PASTE-TRACE-V1'
    probe = 'GXOS-LFPASTE-20260726-02'
    imageKind = 'ESP-directory-used-as-QEMU-FAT-media'
    'stage.bootloader' = 'pending'
    'stage.kernel' = 'pending'
    'stage.symbolAudit' = 'pending'
    'stage.ramdisk' = 'pending'
    'stage.pacman' = 'pending'
    'stage.developerStudio' = $(if ($ReleaseProfileContract.RequiresDeveloperStudio) { 'pending' } else { 'not_selected' })
    'stage.appPackages' = 'pending'
}

function Write-BuildIdentity {
    if (!(Test-Path -LiteralPath $ESPDir -PathType Container)) { return }
    $temporaryIdentityPath = "$BuildIdentityPath.tmp"
    $identityLines = @($script:BuildIdentity.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" })
    [IO.File]::WriteAllLines($temporaryIdentityPath, $identityLines, [Text.Encoding]::ASCII)
    Move-Item -LiteralPath $temporaryIdentityPath -Destination $BuildIdentityPath -Force
}

function Set-BuildIdentityValue([string]$Key, [string]$Value) {
    $script:BuildIdentity[$Key] = $Value
    Write-BuildIdentity
}

function Set-BuildArtifact([string]$Name, [string]$RelativePath) {
    $path = Join-Path $ESPDir ($RelativePath.Replace('/', '\'))
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "ERROR: Required staged artifact is missing: $RelativePath" }
    $item = Get-Item -LiteralPath $path
    $prefix = "artifact.$Name"
    $script:BuildIdentity["$prefix.path"] = $RelativePath.Replace('\', '/')
    $script:BuildIdentity["$prefix.bytes"] = [string]$item.Length
    $script:BuildIdentity["$prefix.sha256"] = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    Write-BuildIdentity
}

function Fail-Build([string]$Message, [string]$Stage) {
    if ($Stage) { $script:BuildIdentity["stage.$Stage"] = 'failed' }
    $script:BuildIdentity['buildStatus'] = 'failed'
    Write-BuildIdentity
    throw "ERROR: $Message"
}

function Build-WallpaperRuntimeImage {
    if ($script:WallpaperRuntimeImageBuilt) {
        return
    }

    if ($SkipWallpaperRuntimeImageBuild) {
        $Ramdisk = Join-Path $ESPDir "ramdisk.img"
        if (Test-Path $Ramdisk) {
            Write-Host "      Reusing existing wallpaper runtime image..." -ForegroundColor DarkGray
            $script:WallpaperRuntimeImageBuilt = $true
            Set-BuildIdentityValue 'stage.ramdisk' 'skipped'
            Set-BuildIdentityValue 'ramdiskDisposition' 'reused-existing-output'
            return
        }
    }

    if (!(Test-Path $ESPDir)) {
        New-Item -ItemType Directory -Path $ESPDir -Force | Out-Null
    }

    $Ramdisk = Join-Path $ESPDir "ramdisk.img"
    $WallpaperPackScript = Join-Path $RootDir "scripts\generate-wallpaper-pack.ps1"
    if (Test-Path $WallpaperPackScript) {
        Write-Host "      Building wallpaper filesystem image..." -ForegroundColor Cyan
        $smokeCaFixture = $env:GXOS_NAVIGATOR_SMOKE_CA_FIXTURE -eq "1"
        $runtimeStageRoot = $RuntimeStagingRoot
        $wallpaperOutputDir = Join-Path $runtimeStageRoot 'wallpaper-pack'
        $stagedRamdisk = Join-Path $runtimeStageRoot 'ramdisk.img'
        New-Item -ItemType Directory -Path $runtimeStageRoot -Force | Out-Null
        $nativePackageDirs = @($ReleaseProfileContract.PackageNames | ForEach-Object { Join-Path $ESPDir ("Apps\" + $_) })
        if ($smokeCaFixture) {
            & $WallpaperPackScript -InputDir (Join-Path $RootDir "assets\Backgrounds") -OutputDir $wallpaperOutputDir -OutputImage $stagedRamdisk -NativePackageDirs $nativePackageDirs -SmokeCaFixture
        } else {
            & $WallpaperPackScript -InputDir (Join-Path $RootDir "assets\Backgrounds") -OutputDir $wallpaperOutputDir -OutputImage $stagedRamdisk -NativePackageDirs $nativePackageDirs
        }
        if (!(Test-Path -LiteralPath $stagedRamdisk -PathType Leaf) -or (Get-Item -LiteralPath $stagedRamdisk).Length -le 0) {
            Fail-Build 'wallpaper runtime packer reported completion but produced no ramdisk image.' 'ramdisk'
        }
        $runtimePackageNames = @(Get-ChildItem -LiteralPath (Join-Path $wallpaperOutputDir 'Apps') -Directory -Force | ForEach-Object { $_.Name } | Sort-Object)
        if (@(Compare-Object @($ReleaseProfileContract.PackageNames | Sort-Object) $runtimePackageNames).Count -gt 0) {
            Fail-Build "runtime image Native ELF package directories do not match selected profile ${ReleaseProfile}: $($runtimePackageNames -join ', ')" 'ramdisk'
        }
        foreach ($packageName in $ReleaseProfileContract.PackageNames) {
            $stagedRoot = Join-Path $ESPDir "Apps\$packageName"
            $runtimeRoot = Join-Path (Join-Path $wallpaperOutputDir 'Apps') $packageName
            if (!(Test-Path -LiteralPath $runtimeRoot -PathType Container)) {
                Fail-Build "runtime image staging is missing /Apps/$packageName." 'ramdisk'
            }
            $sourceFiles = @(Get-ChildItem -LiteralPath $stagedRoot -Recurse -File | Sort-Object FullName)
            $runtimeFiles = @(Get-ChildItem -LiteralPath $runtimeRoot -Recurse -File | Sort-Object FullName)
            if ($sourceFiles.Count -ne $runtimeFiles.Count) {
                Fail-Build "runtime /Apps/$packageName file count differs from the verified ESP package." 'ramdisk'
            }
            foreach ($sourceFile in $sourceFiles) {
                $relative = $sourceFile.FullName.Substring($stagedRoot.Length + 1)
                $runtimeFile = Join-Path $runtimeRoot $relative
                if (!(Test-Path -LiteralPath $runtimeFile -PathType Leaf) -or
                    (Get-FileHash -LiteralPath $sourceFile.FullName -Algorithm SHA256).Hash -ne
                    (Get-FileHash -LiteralPath $runtimeFile -Algorithm SHA256).Hash) {
                    Fail-Build "runtime /Apps/$packageName does not match the verified ESP package at $relative." 'ramdisk'
                }
            }
        }
        Copy-Item -LiteralPath $stagedRamdisk -Destination $Ramdisk -Force
        $script:WallpaperRuntimeImageBuilt = $true
        Set-BuildIdentityValue 'ramdiskDisposition' 'built-from-verified-esp-packages'
        Set-BuildIdentityValue 'stage.ramdisk' 'passed'
        Set-BuildArtifact 'ramdisk' 'ramdisk.img'
    } else {
        Fail-Build 'wallpaper pack script is missing; an existing ramdisk cannot satisfy the required production stage.' 'ramdisk'
    }
}

function Build-PacmanPackage {
    if ($Arch -ne "amd64") {
        Write-Host "      PacMan package build skipped for unsupported architecture: $Arch" -ForegroundColor Yellow
        return
    }

    $pacmanBuildScript = Join-Path $RootDir "scripts\build-pacman-package.ps1"
    if (!(Test-Path -LiteralPath $pacmanBuildScript -PathType Leaf)) {
        throw "ERROR: PacMan build script not found at: $pacmanBuildScript"
    }

    $pacmanBuildArgs = @{
        OutputPackage = $PacmanPackageOutputDir
        Clean = $Clean
    }
    Write-Host "      Building PacMan AMD64 Native ELF package..." -ForegroundColor Cyan
    & $pacmanBuildScript @pacmanBuildArgs
    if ($LASTEXITCODE -ne 0) {
        throw "ERROR: PacMan Native ELF package build failed with exit code $LASTEXITCODE"
    }
}

function Assert-DeveloperStudioSignedOffSource {
    $packageRoot = Join-Path $RootDir 'Apps\DeveloperStudio'
    $manifestPath = Join-Path $packageRoot 'app.json'
    $elfPath = Join-Path $packageRoot 'bin\amd64\developerstudio.elf'
    $expected = $DeveloperStudioSignedOffIdentity

    if (!(Test-Path -LiteralPath $manifestPath -PathType Leaf) -or !(Test-Path -LiteralPath $elfPath -PathType Leaf)) {
        throw 'ERROR: The required signed-off DeveloperStudio manifest or ELF is missing from Apps/DeveloperStudio.'
    }
    $actualManifestBytes = (Get-Item -LiteralPath $manifestPath).Length
    $actualManifestHash = (Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash.ToUpperInvariant()
    $actualElfBytes = (Get-Item -LiteralPath $elfPath).Length
    $actualElfHash = (Get-FileHash -LiteralPath $elfPath -Algorithm SHA256).Hash.ToUpperInvariant()
    if ($actualManifestBytes -ne $expected.ManifestBytes -or $actualManifestHash -ne $expected.ManifestSha256 -or
        $actualElfBytes -ne $expected.ElfBytes -or $actualElfHash -ne $expected.ElfSha256) {
        throw ("ERROR: DeveloperStudio source package does not match the exact Phase 25 signed-off manifest+ELF pair. " +
            "Current manifest=${actualManifestBytes}/$actualManifestHash, ELF=${actualElfBytes}/$actualElfHash. " +
            'Owner acceptance is required before a different package can be included.')
    }
    [void](Assert-DeveloperStudioMinimumServerVersion -ManifestPath $manifestPath -TargetServerVersion '0.3.0')
}

# Keep the existing development package pin. The PacMan-only release profile
# deliberately does not read or modify DeveloperStudio source or ESP artifacts.
if ($ReleaseProfileContract.RequiresDeveloperStudio) {
    Assert-DeveloperStudioSignedOffSource
}

# Step 1: Clean if requested
if ($Clean) {
    Write-Host "[1/6] Cleaning build artifacts..." -ForegroundColor Yellow
    
    if (Test-Path $ESPDir) {
        Remove-Item -Recurse -Force $ESPDir
        Write-Host "      Removed ESP/" -ForegroundColor Gray
    }
    
    if (Test-Path (Join-Path $BootloaderDir "guideXOS.1fedf2ad")) {
        Remove-Item -Recurse -Force (Join-Path $BootloaderDir "guideXOS.1fedf2ad")
        Write-Host "      Removed bootloader build/" -ForegroundColor Gray
    }
    
    if (Test-Path (Join-Path $BootloaderDir "x64")) {
        Remove-Item -Recurse -Force (Join-Path $BootloaderDir "x64")
        Write-Host "      Removed bootloader output/" -ForegroundColor Gray
    }
    
    if (Test-Path (Join-Path $KernelDir "build")) {
        Remove-Item -Recurse -Force (Join-Path $KernelDir "build")
        Write-Host "      Removed kernel build/" -ForegroundColor Gray
    }
    
    $RootKernelBuildDir = Join-Path $KernelDir "build\$Arch"
    if (Test-Path $RootKernelBuildDir) {
        Remove-Item -Recurse -Force $RootKernelBuildDir
        Write-Host "      Removed kernel/build/$Arch/" -ForegroundColor Gray
    }

    $LegacyRootBuildDir = Join-Path $RootDir "build\$Arch"
    if (Test-Path $LegacyRootBuildDir) {
        Remove-Item -Recurse -Force $LegacyRootBuildDir
        Write-Host "      Removed legacy build/$Arch/" -ForegroundColor Gray
    }
    
    Write-Host "      Clean complete" -ForegroundColor Green
    Write-Host ""
}

Write-Host "[1c/6] Building PacMan Native ELF package..." -ForegroundColor Yellow
Build-PacmanPackage
Write-Host ""

# CPU7D5: inspect the packages this profile ships and generate the admission
# table the kernel below is linked with (docs/CPU_IMPROVEMENTS_CPU7D5.md). The
# kernel admits only the exact ELF and manifest bytes recorded here.
$AdmissionRecords = @{}
$AdmissionTable = $null
if ($Arch -eq 'amd64' -and !$SkipKernel) {
    Write-Host "[1d/6] Generating Native ELF admission table..." -ForegroundColor Yellow
    $admissionDir = Join-Path $RootDir ("out\native-elf-admission\" + $BuildId)
    foreach ($packageName in $ReleaseProfileContract.PackageNames) {
        $admissionSource = if ($packageName -eq 'PacMan') { $PacmanPackageOutputDir } else { Join-Path $RootDir "Apps\$packageName" }
        $AdmissionRecords[$packageName] = New-NativeElfAdmissionRecord -Name $packageName -PackageRoot $admissionSource `
            -ReportDirectory $admissionDir -Architecture $Arch -RepositoryRoot $RootDir
        Write-Host "      $packageName compatible=$($AdmissionRecords[$packageName].Compatible) sha256=$($AdmissionRecords[$packageName].ElfSha256)" -ForegroundColor Cyan
    }
    $AdmissionTable = Write-NativeElfAdmissionTable -Records @($ReleaseProfileContract.PackageNames | ForEach-Object { $AdmissionRecords[$_] }) `
        -Profile $ReleaseProfile -KernelDirectory $KernelDir -OutputDirectory $admissionDir -Architecture $Arch
    $script:BuildIdentity['nativeElfAdmission.tableSha256'] = $AdmissionTable.Sha256
    $script:BuildIdentity['nativeElfAdmission.tableBytes'] = [string]$AdmissionTable.Bytes
    Write-Host "      Admission table sha256=$($AdmissionTable.Sha256)" -ForegroundColor Cyan
    Write-Host ""
}

# Step 2: Build UEFI Bootloader
Write-Host "[2/6] Building UEFI Bootloader..." -ForegroundColor Yellow

# Check if bootloader exists
if (!(Test-Path $BootloaderDir)) {
    Write-Host "      ERROR: Bootloader directory not found at: $BootloaderDir" -ForegroundColor Red
    exit 1
}

# Try to build bootloader with MSBuild
$BootloaderProject = Join-Path $BootloaderDir "guideXOSBootLoader.vcxproj"
if (Test-Path $BootloaderProject) {
    Write-Host "      Building with Visual Studio..." -ForegroundColor Cyan
    
    # Find MSBuild
    $MSBuild = $null
    $VSWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    
    if (Test-Path $VSWhere) {
        $VSPath = & $VSWhere -latest -property installationPath
        if ($VSPath) {
            $MSBuild = Join-Path $VSPath "MSBuild\Current\Bin\MSBuild.exe"
        }
    }
    
    if (!$MSBuild -or !(Test-Path $MSBuild)) {
        Write-Host "      ERROR: MSBuild not found. Please install Visual Studio 2019 or later." -ForegroundColor Red
        exit 1
    }
    
    # Build bootloader
    & $MSBuild $BootloaderProject /p:Configuration=Release /p:Platform=x64 /t:Rebuild /m /nologo /verbosity:minimal
    
    if ($LASTEXITCODE -ne 0) {
        Write-Host "      ERROR: Bootloader build failed" -ForegroundColor Red
        exit 1
    }
    
    Write-Host "      Bootloader built successfully" -ForegroundColor Green
} else {
    Write-Host "      ERROR: Bootloader project not found at: $BootloaderProject" -ForegroundColor Red
    exit 1
}

Write-Host ""

# Step 3: Build Kernel
if (!$SkipKernel) {
    Write-Host "[3/6] Building Kernel ($Arch)..." -ForegroundColor Yellow

    # Kernel Makefile expects to be run from the project root directory
    Push-Location $RootDir

    # Check if make is available
    # Try to find GNU make (avoid Embarcadero make or other incompatible makes)
    $Make = $null
    $MinGWBin = $null

    # Common MinGW installation paths to check
    $MinGWPaths = @(
        "C:\mingw64\bin",
        "C:\msys64\mingw64\bin",
        "C:\msys64\ucrt64\bin",
        "C:\msys2\mingw64\bin",
        "C:\MinGW\bin",
        "$env:USERPROFILE\mingw64\bin"
    )

    # Try mingw32-make first (MinGW default) from PATH
    if (Get-Command mingw32-make -ErrorAction SilentlyContinue) {
        $Make = "mingw32-make"
    }
    # Try gmake (GNU make) from PATH
    elseif (Get-Command gmake -ErrorAction SilentlyContinue) {
        $Make = "gmake"
    }
    # Try make (but verify it's GNU make) from PATH
    elseif (Get-Command make -ErrorAction SilentlyContinue) {
        try {
            $makeVersion = & make --version 2>&1 | Select-Object -First 1
            if ($makeVersion -match "GNU Make") {
                $Make = "make"
            }
        } catch {
            # Not GNU make
        }
    }

    # If not found in PATH, check common MinGW installation directories
    if (!$Make) {
        foreach ($path in $MinGWPaths) {
            $mingwMake = Join-Path $path "mingw32-make.exe"
            if (Test-Path $mingwMake) {
                $MinGWBin = $path
                $Make = $mingwMake
                Write-Host "      Found MinGW at: $path" -ForegroundColor Cyan
                # Temporarily add to PATH for this session so GCC is also available
                $env:PATH = "$path;$env:PATH"
                break
            }
        }
    }

    if (!$Make) {
        $KernelBuildSkipped = $true
        Write-Host "      WARNING: GNU make not found. Kernel build skipped." -ForegroundColor Yellow
        Write-Host ""
        Write-Host "      To build the kernel, install MinGW-w64:" -ForegroundColor Cyan
        Write-Host "        1. Download: https://github.com/niXman/mingw-builds-binaries/releases" -ForegroundColor White
        Write-Host "        2. Get: x86_64-*-release-posix-seh-ucrt-*.7z" -ForegroundColor White
        Write-Host "        3. Extract to C:\mingw64" -ForegroundColor White
        Write-Host "        4. Add C:\mingw64\bin to PATH" -ForegroundColor White
        Write-Host ""
        Write-Host "      Or use WSL:" -ForegroundColor Cyan
        Write-Host "        wsl --install" -ForegroundColor White
        Write-Host "        wsl -e bash -c 'cd kernel && make ARCH=$Arch'" -ForegroundColor White
        Write-Host ""
        Write-Host "      Continuing without kernel (bootloader is ready)..." -ForegroundColor Gray
        Write-Host ""
        Pop-Location
        
        # Don't fail - bootloader is working
    } else {
        Write-Host "      Using: $Make" -ForegroundColor Cyan

        # For x86 (i686) bare-metal builds, ensure the cross-compiler is in PATH.
        # i686-elf-tools ships separately from MinGW and lives in C:\i686-elf-tools\bin.
        $CrossCompilerPaths = @(
            "C:\i686-elf-tools\bin"
        )
        if ($Arch -eq "x86") {
            foreach ($ccPath in $CrossCompilerPaths) {
                if ((Test-Path $ccPath) -and ($env:PATH -notlike "*$ccPath*")) {
                    $env:PATH = "$ccPath;$env:PATH"
                    Write-Host "      Added cross-compiler to PATH: $ccPath" -ForegroundColor Cyan
                }
            }
            if (!(Get-Command i686-elf-g++ -ErrorAction SilentlyContinue)) {
                Write-Host "      WARNING: i686-elf-g++ not found. Install i686-elf-tools to C:\i686-elf-tools" -ForegroundColor Yellow
            }
        }

        # Remove stale final kernel outputs before invoking make so a skipped
        # or failed build cannot be mistaken for a fresh kernel.
        $KernelBinDir = Join-Path $KernelDir "build\$Arch\bin"
        Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $KernelBinDir "kernel.elf")
        Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $KernelBinDir "kernel.pe")

        # For amd64 builds, verify we have a 64-bit capable compiler
        if ($Arch -eq "amd64") {
            $gccPath = Get-Command g++ -ErrorAction SilentlyContinue
            if ($gccPath) {
                $target = & g++ -dumpmachine 2>&1
                if ($target -match "i686|i386") {
                    Write-Host "      ERROR: 32-bit compiler detected ($target)" -ForegroundColor Red
                    Write-Host "             AMD64 kernel requires a 64-bit (x86_64) toolchain" -ForegroundColor Red
                    Write-Host ""
                    Write-Host "      Your current MinGW is 32-bit only. To fix:" -ForegroundColor Yellow
                    Write-Host "        1. Download 64-bit MinGW-w64:" -ForegroundColor Cyan
                    Write-Host "           https://github.com/niXman/mingw-builds-binaries/releases" -ForegroundColor White
                    Write-Host "        2. Get: x86_64-*-release-posix-seh-ucrt-*.7z (NOT i686)" -ForegroundColor White
                    Write-Host "        3. Replace contents of C:\mingw64 with the x86_64 version" -ForegroundColor White
                    Write-Host ""
                    Pop-Location
                    exit 1
                }
            }
        }

        # Build kernel.  The kernel Makefile uses paths relative to its own
        # directory, so push into kernel/ first (mirrors what the root Makefile
        # does: cd kernel && $(MAKE) ARCH=...).
        Push-Location $KernelDir
        $KernelExtraCFlags = @()
        if ($ReleaseProfileContract.PublicPreviewSecurity) { $KernelExtraCFlags += '-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE' }
        if (-not [string]::IsNullOrWhiteSpace($env:EXTRA_CFLAGS)) {
            $KernelExtraCFlags += $env:EXTRA_CFLAGS.Trim()
        }
        # Keep the default bare-metal build free of boot-time smoke launches.
        # The kernel makefile does not include CFLAGS in object dependencies. If
        # an opt-in launch-smoke build ran immediately before a normal build,
        # invalidate main.o so the old flagged startup path cannot be reused.
        $cleanupSmokeEnabled = ($KernelExtraCFlags -join " ") -match "GXOS_DESKTOP_CLEANUP_RUNTIME_PASS"
        if (-not $cleanupSmokeEnabled) {
            Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $KernelDir "build\$Arch\obj\core\main.o")
        }
        # The file-operation runtime smoke adds run_runtime_smoke() to the
        # clipboard translation unit. CFLAGS are not part of the Makefile's
        # object dependency key, so invalidate that object when switching
        # between normal and smoke kernels instead of allowing a stale object
        # to produce an undefined symbol at link time.
        # Always rebuild this translation unit on scripted builds so the
        # normal build after a smoke run cannot retain the smoke-only symbol.
        Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $KernelDir "build\$Arch\obj\core\file_clipboard.o")
        # The Navigator kernel smoke adds the TLS capability-contract negative
        # test through EXTRA_CFLAGS.  CFLAGS are not part of the Makefile's
        # object dependency key, so invalidate both translation units that
        # consume that flag before every scripted build.  This keeps a failed
        # smoke rebuild from leaving a macro-bearing kernel_apps.o paired with
        # a normal gxos_tls_foundation.o in the next link.
        Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $KernelDir "build\$Arch\obj\core\kernel_apps.o")
        Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $KernelDir "build\$Arch\obj\core\gxos_tls_foundation.o")
        # Compiler diagnostics are written to stderr even for successful builds.
        # Keep them visible, but let the native make exit code remain the build
        # result instead of treating a warning as a terminating PowerShell error.
        $kernelOutputs = @(
            (Join-Path $KernelBinDir "kernel.elf")
        )
        if ($Arch -eq "amd64") {
            $kernelOutputs += (Join-Path $KernelBinDir "kernel.pe")
        }
        $makeResult = Invoke-GxosNativeBuildCommand `
            -FilePath $Make `
            -ArgumentList @("ARCH=$Arch", "EXTRA_CFLAGS=$($KernelExtraCFlags -join ' ')") `
            -ExpectedOutputPaths $kernelOutputs

        if (-not $makeResult.Succeeded) {
            if ($makeResult.ExitCode -ne 0) {
                Write-Host "      ERROR: Kernel build failed with process exit code $($makeResult.ExitCode)" -ForegroundColor Red
            } else {
                Write-Host "      ERROR: Kernel build reported success but expected output is missing or empty" -ForegroundColor Red
                foreach ($missingOutput in $makeResult.MissingOutputs) {
                    Write-Host "             Missing output: $missingOutput" -ForegroundColor Red
                }
            }
            Write-Host "      ERROR: Kernel build failed" -ForegroundColor Red
            Pop-Location   # kernel dir
            Pop-Location   # root dir
            exit 1
        }

        Write-Host "      Kernel built successfully" -ForegroundColor Green
        Pop-Location   # back to root
        Pop-Location   # back to original
        Write-Host ""
    }
} else {
    $KernelBuildSkipped = $true
    Write-Host "[3/6] Kernel build skipped (-SkipKernel)" -ForegroundColor Gray
    Write-Host ""
}

# Step 4: Set up ESP directory
Write-Host "[4/6] Setting up ESP directory..." -ForegroundColor Yellow

# Create ESP structure
$ESPEfiBootDir = Join-Path $ESPDir "EFI\BOOT"
if (!(Test-Path $ESPEfiBootDir)) {
    New-Item -ItemType Directory -Path $ESPEfiBootDir -Force | Out-Null
}
Write-BuildIdentity

# Copy bootloader
$BootloaderBin = Join-Path $BootloaderDir "x64\Release\guideXOSBootLoader.exe"
if (Test-Path $BootloaderBin) {
    $TargetBootloader = Join-Path $ESPEfiBootDir "BOOTX64.EFI"
    Copy-Item $BootloaderBin $TargetBootloader -Force
    Write-Host "      Copied: BOOTX64.EFI ($(((Get-Item $TargetBootloader).Length / 1KB).ToString('0.0')) KB)" -ForegroundColor Cyan
    Set-BuildIdentityValue 'stage.bootloader' 'passed'
    Set-BuildArtifact 'bootloader' 'EFI/BOOT/BOOTX64.EFI'
} else {
    Fail-Build "Bootloader binary not found at: $BootloaderBin" 'bootloader'
}

# Copy kernel if it exists
$KernelBin = Join-Path $KernelDir "build\$Arch\bin\kernel.elf"
if ($KernelBuildSkipped) {
    Write-Host "      WARNING: Kernel build was skipped; not copying existing kernel.elf." -ForegroundColor Yellow
    Write-Host "               Run with a working AMD64 MinGW/GNU make toolchain to update ESP." -ForegroundColor Yellow
    Set-BuildIdentityValue 'stage.kernel' 'skipped'
    Set-BuildIdentityValue 'stage.symbolAudit' 'skipped'
}
elseif (Test-Path $KernelBin) {
    $TargetKernel = Join-Path $ESPDir "kernel.elf"
    $NewestKernelSource = Get-ChildItem (Join-Path $RootDir "kernel") -Recurse -Include *.cpp,*.h,*.asm,*.s,Makefile,*.arch |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1
    if ($NewestKernelSource -and (Get-Item $KernelBin).LastWriteTime -lt $NewestKernelSource.LastWriteTime) {
        Write-Host "      WARNING: Kernel binary is older than source: $($NewestKernelSource.FullName)" -ForegroundColor Yellow
        Write-Host "               ESP will receive a stale kernel unless the kernel build succeeds." -ForegroundColor Yellow
    }
    Copy-Item $KernelBin $TargetKernel -Force
    Write-Host "      Copied: kernel.elf ($(((Get-Item $TargetKernel).Length / 1KB).ToString('0.0')) KB)" -ForegroundColor Cyan
    if ($AdmissionTable) {
        try {
            Assert-NativeElfAdmissionTableEmbedded -KernelPath $TargetKernel -TablePath $AdmissionTable.Path
        } catch {
            Fail-Build "Native ELF admission table check failed: $($_.Exception.Message)" 'kernel'
        }
        Set-BuildIdentityValue 'nativeElfAdmission.kernelTable' 'verified'
    }
    Set-BuildIdentityValue 'stage.kernel' 'passed'
    Set-BuildArtifact 'kernel' 'kernel.elf'

    $symbolAuditScript = Join-Path $RootDir 'scripts\audit-kernel-symbols.ps1'
    $kernelPeBin = Join-Path $KernelDir "build\$Arch\bin\kernel.pe"
    $kernelObjectRoot = Join-Path $KernelDir "build\$Arch\obj"
    $kernelAuditPath = Join-Path $ESPDir 'kernel-symbol-audit.txt'
    try {
        if (!(Test-Path -LiteralPath $symbolAuditScript -PathType Leaf)) { throw 'symbol audit script is missing' }
        & $symbolAuditScript -ElfPath $TargetKernel -PePath $kernelPeBin -ReportPath $kernelAuditPath -ObjectRoot $kernelObjectRoot
        Set-BuildIdentityValue 'stage.symbolAudit' 'passed'
        Set-BuildArtifact 'kernelSymbolAudit' 'kernel-symbol-audit.txt'
    } catch {
        Fail-Build "Kernel symbol audit failed: $($_.Exception.Message)" 'symbolAudit'
    }
} else {
    Fail-Build "Built kernel binary not found at: $KernelBin" 'kernel'
}

# Stage the validated App Model package in the ESP root as well. The normal
# QEMU path exposes the ESP FAT volume at /, while the release ISO uses the
# same package from ramdisk.img when no persistent root is available.
function Stage-AppModelPackages {
    $packageSpecs = @()
    foreach ($packageName in $ReleaseProfileContract.PackageNames) {
        if ($packageName -eq 'PacMan') {
            $packageSpecs += @{ Name = 'PacMan'; Id = 'com.guidexos.pacman'; Elf = 'bin\amd64\pacman.elf'; SourceRoot = $PacmanPackageOutputDir }
        } elseif ($packageName -eq 'DeveloperStudio') {
            $packageSpecs += @{ Name = 'DeveloperStudio'; Id = 'com.guidexos.developerstudio'; Elf = 'bin\amd64\developerstudio.elf'; SourceRoot = (Join-Path $RootDir 'Apps\DeveloperStudio'); ExpectedManifestBytes = $DeveloperStudioSignedOffIdentity.ManifestBytes; ExpectedManifestHash = $DeveloperStudioSignedOffIdentity.ManifestSha256; ExpectedElfBytes = $DeveloperStudioSignedOffIdentity.ElfBytes; ExpectedElfHash = $DeveloperStudioSignedOffIdentity.ElfSha256 }
        } else {
            Fail-Build "Unsupported Native ELF package in profile ${ReleaseProfile}: $packageName" 'appPackages'
        }
    }
    $appsRoot = Join-Path $ESPDir "Apps"
    New-Item -ItemType Directory -Path $appsRoot -Force | Out-Null
    foreach ($spec in $packageSpecs) {
        $stageIdentityName = if ($spec.Name -eq 'DeveloperStudio') { 'developerStudio' } else { 'pacman' }
        $packageRoot = $spec.SourceRoot
        $manifestPath = Join-Path $packageRoot "app.json"
        $elfPath = Join-Path $packageRoot $spec.Elf
        foreach ($required in @(
            @{ Path = $manifestPath; Name = "$($spec.Name) manifest" },
            @{ Path = $elfPath; Name = "$($spec.Name) AMD64 Native ELF" }
        )) {
            if (!(Test-Path -LiteralPath $required.Path -PathType Leaf)) {
                Fail-Build "Missing $($required.Name): $($required.Path)" $stageIdentityName
            }
        }

        try {
            $manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
            [void](Assert-ReleaseNativeAppManifest -ManifestPath $manifestPath `
                -PackageName $spec.Name -Architecture $Arch -TargetServerVersion '0.3.0')
            $entry = @($manifest.entries | Where-Object { $_.architecture -eq $Arch })
            if ($manifest.id -ne $spec.Id -or $manifest.kind -ne "NativeElf" -or
                $entry.Count -ne 1 -or $entry[0].path -ne ($spec.Elf.Replace('\', '/')) -or
                $entry[0].entryPoint -ne "gx_main" -or $entry[0].abi -ne "guidexos-c-abi-v1" -or
                $entry[0].runtime -ne "native-elf") {
                throw "manifest identity, kind, architecture, path, entry point, ABI, or runtime is invalid"
            }
        } catch {
            Fail-Build "$($spec.Name) App Model manifest validation failed: $($_.Exception.Message)" $stageIdentityName
        }

        $sourceManifestHash = (Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash.ToUpperInvariant()
        if ($spec.ExpectedManifestBytes -and
            ((Get-Item -LiteralPath $manifestPath).Length -ne $spec.ExpectedManifestBytes -or $sourceManifestHash -ne $spec.ExpectedManifestHash)) {
            Fail-Build 'DeveloperStudio manifest is not the exact accepted signed-off package manifest; current package acceptance is unresolved.' 'developerStudio'
        }

        $elfBytes = [IO.File]::ReadAllBytes($elfPath)
        if ($elfBytes.Length -lt 20 -or $elfBytes[0] -ne 0x7f -or $elfBytes[1] -ne 0x45 -or
            $elfBytes[2] -ne 0x4c -or $elfBytes[3] -ne 0x46 -or $elfBytes[4] -ne 2 -or
            $elfBytes[5] -ne 1 -or $elfBytes[18] -ne 0x3e -or $elfBytes[19] -ne 0) {
            Fail-Build "$($spec.Name) executable is not a little-endian AMD64 ELF64" $stageIdentityName
        }
        $sourceElfHash = (Get-FileHash -LiteralPath $elfPath -Algorithm SHA256).Hash.ToUpperInvariant()
        if ($spec.ExpectedElfBytes -and ($elfBytes.Length -ne $spec.ExpectedElfBytes -or $sourceElfHash -ne $spec.ExpectedElfHash)) {
            Fail-Build "$($spec.Name) signed-off ELF size/hash changed; refusing to stage it" 'developerStudio'
        }

        # CPU7D4: stack-guard compatibility gate on the exact bytes staged below
        # (docs/CPU_IMPROVEMENTS_CPU7D4.md). It runs for every staged Native ELF in
        # every profile and has no skip switch; a tool failure fails the build.
        $stackGateReportDir = Join-Path $RootDir ("out\native-elf-stack-gate\" + $BuildId)
        try {
            $stackGate = Test-NativeElfStackCompatibility -ElfPath $elfPath -ReportDirectory $stackGateReportDir -RepositoryRoot $RootDir -Label $spec.Name
        } catch {
            Fail-Build "$($spec.Name) Native ELF stack gate could not inspect ${elfPath}: $($_.Exception.Message)" $stageIdentityName
        }
        if ($stackGate.Sha256 -ne $sourceElfHash) {
            Fail-Build "$($spec.Name) ELF changed while the stack gate inspected it (gate $($stackGate.Sha256), package $sourceElfHash)" $stageIdentityName
        }
        $stackGateVerdict = 'passed'
        if (!$stackGate.Passed) {
            # The only accepted failure: the hash-pinned, prebuilt Phase 25
            # DeveloperStudio ELF in the Development profile, and only for
            # genuine frame-size findings. Its 25-87 KiB frames can step over
            # the 16 KiB runtime-stack guard. It is staged, but its admission
            # record says "incompatible" and the kernel refuses to launch it.
            $onlyFrameFindings = @($stackGate.Findings | Where-Object { $_.Rule -ne 'stack-gap-limit' }).Count -eq 0
            if ($ReleaseProfile -eq 'Development' -and $spec.Name -eq 'DeveloperStudio' -and
                $spec.ExpectedElfHash -and $sourceElfHash -eq $spec.ExpectedElfHash -and $onlyFrameFindings) {
                $stackGateVerdict = 'development-known-incompatible'
                Write-Host "      WARNING: DeveloperStudio fails the Native ELF stack gate ($($stackGate.Findings.Count) frame(s) exceed the guard policy); staged for the Development profile only, and the kernel will REFUSE to launch it. Report: $($stackGate.ReportText)" -ForegroundColor Yellow
            } else {
                $first = @($stackGate.Findings | Select-Object -First 8 | ForEach-Object { $_.ToString() })
                Fail-Build ("$($spec.Name) Native ELF stack gate FAILED (sha256 $($stackGate.Sha256), $($stackGate.Findings.Count) finding(s)): " +
                    ($first -join ' | ') + " Report: $($stackGate.ReportText)") $stageIdentityName
            }
        }
        Set-BuildIdentityValue "stackGate.$stageIdentityName" $stackGateVerdict
        Set-BuildIdentityValue "stackGate.$stageIdentityName.sha256" $stackGate.Sha256.ToLowerInvariant()
        Set-BuildIdentityValue "stackGate.$stageIdentityName.maxGap" ([string]$stackGate.MaxGapObserved)
        Set-BuildIdentityValue "stackGate.$stageIdentityName.disassembler" ([string]$stackGate.DisassemblerVersion)
        Write-Host "      $($spec.Name) Native ELF stack gate: $stackGateVerdict (max gap $($stackGate.MaxGapObserved) < $($stackGate.MaxGapBytes)); report $($stackGate.ReportText)" -ForegroundColor Cyan

        $stageRoot = Join-Path $appsRoot $spec.Name
        if (Test-Path -LiteralPath $stageRoot) {
            $resolvedAppsRoot = (Resolve-Path -LiteralPath $appsRoot).Path.TrimEnd('\')
            $resolvedStageRoot = (Resolve-Path -LiteralPath $stageRoot).Path
            if (!$resolvedStageRoot.StartsWith($resolvedAppsRoot + '\', [StringComparison]::OrdinalIgnoreCase)) {
                Fail-Build "refusing to remove package stage outside ESP\Apps: $resolvedStageRoot" $stageIdentityName
            }
            Remove-Item -LiteralPath $resolvedStageRoot -Recurse -Force
        }
        New-Item -ItemType Directory -Path $stageRoot -Force | Out-Null
        $sourceFiles = @(Get-ChildItem -LiteralPath $packageRoot -Recurse -File)
        foreach ($sourceFile in $sourceFiles) {
            $relative = $sourceFile.FullName.Substring($packageRoot.Length + 1)
            $target = Join-Path $stageRoot $relative
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item -LiteralPath $sourceFile.FullName -Destination $target -Force
        }

        $actualFiles = @(Get-ChildItem -LiteralPath $stageRoot -Recurse -File | ForEach-Object {
            $_.FullName.Substring($stageRoot.Length + 1).Replace('\', '/')
        } | Sort-Object)
        $expectedFiles = @($sourceFiles | ForEach-Object {
            $_.FullName.Substring($packageRoot.Length + 1).Replace('\', '/')
        } | Sort-Object)
        if ((Compare-Object $expectedFiles $actualFiles).Count -ne 0) {
            Fail-Build "staged $($spec.Name) package tree is not exact: $($actualFiles -join ', ')" $stageIdentityName
        }

        $stagedElf = Join-Path $stageRoot $spec.Elf
        $stagedManifest = Join-Path $stageRoot "app.json"
        $elfHash = (Get-FileHash -LiteralPath $stagedElf -Algorithm SHA256).Hash
        $manifestHash = (Get-FileHash -LiteralPath $stagedManifest -Algorithm SHA256).Hash
        $sourceManifestHashAfterCopy = (Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash
        $sourceElfHashAfterCopy = (Get-FileHash -LiteralPath $elfPath -Algorithm SHA256).Hash
        if ($elfHash -ne $sourceElfHashAfterCopy -or $manifestHash -ne $sourceManifestHashAfterCopy) {
            Fail-Build "staged $($spec.Name) package hashes differ from the validated source package." $stageIdentityName
        }
        try {
            Assert-NativeElfInspectedBytes -Path $stagedElf -Sha256 $stackGate.Sha256
        } catch {
            Fail-Build "staged $($spec.Name) ELF is not the stack-gate-inspected ELF: $($_.Exception.Message)" $stageIdentityName
        }
        if ($AdmissionTable) {
            try {
                Assert-NativeElfAdmissionRecordMatches -Record $AdmissionRecords[$spec.Name] -ElfPath $stagedElf -ManifestPath $stagedManifest
            } catch {
                Fail-Build "staged $($spec.Name) package does not match the kernel's admission record: $($_.Exception.Message)" $stageIdentityName
            }
        }
        Write-Host "      Staged /Apps/$($spec.Name) App Model package ($($actualFiles -join ', '))" -ForegroundColor Green
        Write-Host "      $($spec.Name) ELF bytes=$((Get-Item -LiteralPath $stagedElf).Length) sha256=$elfHash" -ForegroundColor Cyan
        Write-Host "      $($spec.Name) manifest bytes=$((Get-Item -LiteralPath $stagedManifest).Length) sha256=$manifestHash" -ForegroundColor Cyan
        $identityPrefix = $stageIdentityName
        Set-BuildIdentityValue "stage.$identityPrefix" 'passed'
        Set-BuildArtifact "$identityPrefix.manifest" "Apps/$($spec.Name)/app.json"
        Set-BuildArtifact "$identityPrefix.elf" "Apps/$($spec.Name)/$($spec.Elf.Replace('\', '/'))"
    }
    Set-BuildIdentityValue 'stage.appPackages' 'passed'
}
Stage-AppModelPackages

# Refuse stale or manually copied packages under ESP\Apps. The canonical
# release ship-set is selected above; the whole ESP tree is later copied to
# release media, so extra package directories must fail the build.
try {
    [void](Assert-ReleaseNativeAppShipSet -EspRoot $ESPDir `
        -RequiredPackageNames $ReleaseProfileContract.PackageNames `
        -Architecture $Arch -TargetServerVersion '0.3.0')
} catch {
    Fail-Build "Native app ship-set validation failed: $($_.Exception.Message)" 'appPackages'
}

# Build the boot-time runtime filesystem from the verified ESP package bytes.
Build-WallpaperRuntimeImage

$requiredBuildStages = @('bootloader', 'kernel', 'symbolAudit', 'ramdisk', 'pacman', 'appPackages')
if ($ReleaseProfileContract.RequiresDeveloperStudio) { $requiredBuildStages += 'developerStudio' }
$allRequiredStagesPassed = @($requiredBuildStages | Where-Object { $script:BuildIdentity["stage.$_"] -ne 'passed' }).Count -eq 0
if ($allRequiredStagesPassed) {
    Set-BuildIdentityValue 'buildStatus' 'success'
} else {
    Set-BuildIdentityValue 'buildStatus' 'not_release_ready'
    throw 'ERROR: One or more required production build stages were skipped or did not pass; refusing build success.'
}

Write-Host "      ESP directory ready" -ForegroundColor Green
Write-Host ""

# Step 5: Display ESP structure
Write-Host "[5/6] ESP Directory Structure:" -ForegroundColor Yellow
Write-Host ""

function Show-Tree {
    param($Path, $Indent = "")
    
    $items = Get-ChildItem $Path | Sort-Object { $_.PSIsContainer }, Name
    
    foreach ($item in $items) {
        if ($item.PSIsContainer) {
            Write-Host "$Indent??? $($item.Name)/" -ForegroundColor Blue
            Show-Tree $item.FullName "$Indent?   "
        } else {
            $size = if ($item.Length -lt 1KB) {
                "$($item.Length) bytes"
            } elseif ($item.Length -lt 1MB) {
                "$([math]::Round($item.Length / 1KB, 1)) KB"
            } else {
                "$([math]::Round($item.Length / 1MB, 1)) MB"
            }
            Write-Host "$Indent??? $($item.Name) ($size)" -ForegroundColor Gray
        }
    }
}

Write-Host "ESP/" -ForegroundColor Blue
Show-Tree $ESPDir ""
Write-Host ""

# Step 6: Check prerequisites for running
Write-Host "[6/6] Checking QEMU prerequisites..." -ForegroundColor Yellow

$AllReady = $true

# Check OVMF.fd (case-insensitive)
$OVMF = Join-Path $RootDir "OVMF.fd"
$OVMFLower = Join-Path $RootDir "ovmf.fd"
$QemuOVMF = "C:\Program Files\qemu\share\edk2-x86_64-code.fd"
if (Test-Path $OVMF) {
    Write-Host "      ? OVMF.fd found" -ForegroundColor Green
} elseif (Test-Path $OVMFLower) {
    $OVMF = $OVMFLower
    Write-Host "      ? ovmf.fd found" -ForegroundColor Green
} elseif (Test-Path $QemuOVMF) {
    Write-Host "      ? Using QEMU's built-in UEFI firmware" -ForegroundColor Green
    $OVMF = $QemuOVMF
} else {
    Write-Host "      ? UEFI firmware not found" -ForegroundColor Yellow
    Write-Host "        QEMU's built-in EDK2 firmware will be used if available" -ForegroundColor Gray
    $AllReady = $false
}

# Check QEMU
$Qemu = Get-Command qemu-system-x86_64 -ErrorAction SilentlyContinue
if (!$Qemu) {
    # Check common QEMU installation paths
    $QemuPaths = @(
        "C:\Program Files\qemu\qemu-system-x86_64.exe",
        "C:\qemu\qemu-system-x86_64.exe",
        "$env:USERPROFILE\qemu\qemu-system-x86_64.exe"
    )
    foreach ($qpath in $QemuPaths) {
        if (Test-Path $qpath) {
            $Qemu = [PSCustomObject]@{ Source = $qpath }
            break
        }
    }
}
if (!$Qemu) {
    Write-Host "      ? QEMU not found in PATH" -ForegroundColor Yellow
    Write-Host "        Download from: https://www.qemu.org/download/#windows" -ForegroundColor Gray
    Write-Host "        Add to PATH: C:\Program Files\qemu" -ForegroundColor Gray
    $AllReady = $false
} else {
    Write-Host "      ? QEMU found: $($Qemu.Source)" -ForegroundColor Green
}

# Check kernel
if (!(Test-Path (Join-Path $ESPDir "kernel.elf"))) {
    Write-Host "      ? kernel.elf not in ESP" -ForegroundColor Yellow
    Write-Host "        Install MinGW and rebuild to create kernel" -ForegroundColor Gray
    $AllReady = $false
} else {
    $EspKernel = Get-Item (Join-Path $ESPDir "kernel.elf")
    $BuiltKernel = Join-Path $KernelDir "build\$Arch\bin\kernel.elf"
    $NewestKernelSource = Get-ChildItem (Join-Path $RootDir "kernel") -Recurse -Include *.cpp,*.h,*.asm,*.s,Makefile,*.arch |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1
    if ($KernelBuildSkipped) {
        Write-Host "      ? kernel.elf in ESP was not updated this run" -ForegroundColor Yellow
        Write-Host "        Kernel build was skipped, so this may still be an old boot image." -ForegroundColor Gray
        $AllReady = $false
    } elseif (!(Test-Path $BuiltKernel)) {
        Write-Host "      ? built kernel missing at kernel/build/$Arch/bin/kernel.elf" -ForegroundColor Yellow
        $AllReady = $false
    } elseif ($NewestKernelSource -and (Get-Item $BuiltKernel).LastWriteTime -lt $NewestKernelSource.LastWriteTime) {
        Write-Host "      ? built kernel is older than source" -ForegroundColor Yellow
        Write-Host "        Newer source: $($NewestKernelSource.FullName)" -ForegroundColor Gray
        $AllReady = $false
    } elseif ($NewestKernelSource -and $EspKernel.LastWriteTime -lt $NewestKernelSource.LastWriteTime) {
        Write-Host "      ? kernel.elf in ESP is stale" -ForegroundColor Yellow
        Write-Host "        Newer source: $($NewestKernelSource.FullName)" -ForegroundColor Gray
        $AllReady = $false
    } else {
        Write-Host "      ? kernel.elf in ESP" -ForegroundColor Green
    }
}

Write-Host ""

# Summary
Write-Host "====================================" -ForegroundColor Green
Write-Host "  Build Complete!" -ForegroundColor Green
Write-Host "====================================" -ForegroundColor Green
Write-Host ""

if ($AllReady) {
    Write-Host "✓ All prerequisites met!" -ForegroundColor Green
    Write-Host ""
    if ($RunQemu) {
        if ($FsTest) {
            # Delegate entirely to the canonical filesystem test script so QEMU
            # arguments, disk image paths, IDE drive ordering, machine type,
            # display and network settings all stay in one place.
            Write-Host "Delegating to scripts\run-qemu-fs-test.ps1 (canonical FS test path)..." -ForegroundColor Cyan
            Write-Host ""
            $FsTestScript = Join-Path $RootDir "scripts\run-qemu-fs-test.ps1"
            if (!(Test-Path $FsTestScript)) {
                Write-Host "ERROR: scripts\run-qemu-fs-test.ps1 not found at: $FsTestScript" -ForegroundColor Red
                Write-Host "Cannot run filesystem test." -ForegroundColor Red
                exit 1
            }
            # Forward compatible switches
            $fsArgs = @{}
            if ($Fat32Only) { $fsArgs["Fat32Only"] = $true }
            if ($Ext4Only)  { $fsArgs["Ext4Only"]  = $true }
            if ($Debug)     { $fsArgs["Debug"]      = $true }
            if ($WaitGdb)   { $fsArgs["WaitGdb"]    = $true }
            $fsArgs["Memory"] = $Memory
            & $FsTestScript @fsArgs
        } else {
            Write-Host "Launching QEMU..." -ForegroundColor Cyan
            Write-Host ""

            $QemuArgs = @(
                "-machine", "pc",
                "-drive", "if=pflash,format=raw,readonly=on,file=$OVMF",
                "-drive", "file=fat:rw:$ESPDir,format=raw,if=ide,index=0",
                "-m", $Memory,
                "-vga", "std",
                "-serial", "stdio",
                "-no-reboot",
                "-rtc", "base=utc,clock=host",
                "-netdev", "user,id=net0",
                "-device", "e1000,netdev=net0"
            )
            $QemuArgs += Get-GxosQemuSecureRngArguments
            if ($Debug) {
                $QemuArgs += "-d", "int,cpu_reset"
                $QemuArgs += "-D", "qemu-debug.log"
            }
            if ($WaitGdb) {
                $QemuArgs += "-s", "-S"
                Write-Host "Waiting for GDB connection on localhost:1234..." -ForegroundColor Yellow
            }

            Push-Location $RootDir
            try { & $Qemu.Source $QemuArgs } finally { Pop-Location }
        }
    } else {
        Write-Host "To run in QEMU:" -ForegroundColor Cyan
        Write-Host "  .\build.ps1 -RunQemu" -ForegroundColor White
        Write-Host ""
        Write-Host "To run filesystem tests (canonical path):" -ForegroundColor Cyan
        Write-Host "  .\scripts\run-qemu-fs-test.ps1" -ForegroundColor White
        Write-Host ""
        Write-Host "  NOTE: '.\build.ps1 -RunQemu -FsTest' delegates to the above script." -ForegroundColor Gray
        Write-Host "  Use scripts\run-qemu-fs-test.ps1 directly for full control." -ForegroundColor Gray
    }
} else {
    Write-Host "? Some prerequisites missing" -ForegroundColor Yellow
    Write-Host ""
    Write-Host "Current status:" -ForegroundColor Cyan
    Write-Host "  Bootloader: ? Built successfully" -ForegroundColor Green
    Write-Host "  Kernel: " -NoNewline
    if ($KernelBuildSkipped) {
        Write-Host "? Not updated (kernel build skipped)" -ForegroundColor Yellow
    } elseif (Test-Path (Join-Path $ESPDir "kernel.elf")) {
        Write-Host "? Available" -ForegroundColor Green
    } else {
        Write-Host "? Not built (install MinGW)" -ForegroundColor Yellow
    }
    Write-Host "  OVMF: " -NoNewline
    if (Test-Path $OVMF) {
        Write-Host "? Available" -ForegroundColor Green
    } else {
        Write-Host "? Download needed" -ForegroundColor Yellow
    }
    Write-Host "  QEMU: " -NoNewline
    if ($Qemu) {
        Write-Host "? Installed" -ForegroundColor Green
    } else {
        Write-Host "? Install needed" -ForegroundColor Yellow
    }
    Write-Host ""
    Write-Host "See instructions above to complete setup" -ForegroundColor Gray
}

Write-Host ""
