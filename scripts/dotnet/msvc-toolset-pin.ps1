# RECOVERY3-R3A4: repository-scoped MSVC toolset pinning for NativeAOT builds.
#
# Dot-source this file. A builder that receives a lock path resolves the
# locked toolset through vswhere (documented Visual Studio discovery), writes a
# per-build environment script that selects it with vcvars64 -vcvars_ver, and
# uses that script wherever it previously called vcvars64.bat directly. The
# environment script fails (exit /b 1) unless the selected cl.exe and link.exe
# are the locked toolset's, so every batch that already checks errorlevel after
# "call vcvars" fails closed, and every process it starts (dotnet publish, ILC,
# link) inherits only the pinned toolset. Nothing here changes global Visual
# Studio configuration or installs anything. It deliberately does not set
# strict mode, because dot-sourcing would change the caller's mode.

function Get-MsvcToolsetLock([Parameter(Mandatory = $true)][string]$Path) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "MSVC toolset lock is missing: $Path"
    }
    $lock = Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json
    if ([string]$lock.schema -ne 'GUIDEXOS_MSVC_TOOLSET_LOCK_V1') {
        throw "MSVC toolset lock has an unsupported schema: $Path"
    }
    $version = [string]$lock.vcToolsVersion
    if ($version -notmatch '^\d+\.\d+\.\d+$') {
        throw "MSVC toolset lock does not name an exact toolset version: '$version'"
    }
    if ([string]$lock.hostArchitecture -ne 'x64' -or [string]$lock.targetArchitecture -ne 'x64') {
        throw 'MSVC toolset lock supports only the x64-hosted x64 toolset.'
    }
    return $lock
}

function Get-VisualStudioInstallationPaths([string]$VsWherePath = '') {
    if ([string]::IsNullOrWhiteSpace($VsWherePath)) {
        $VsWherePath = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    }
    if (-not (Test-Path -LiteralPath $VsWherePath -PathType Leaf)) {
        throw "vswhere.exe was not found at $VsWherePath; Visual Studio discovery is unavailable."
    }
    $paths = @(& $VsWherePath -all -prerelease -products '*' `
        -requires 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64' `
        -property installationPath 2>$null | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
    if ($LASTEXITCODE -ne 0) { throw "vswhere.exe failed with exit code $LASTEXITCODE." }
    return @($paths | ForEach-Object { [System.IO.Path]::GetFullPath($_.Trim()) } | Sort-Object -Unique)
}

function Get-MsvcFileVersion([string]$Path) {
    $info = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($Path)
    return [pscustomobject]@{
        Major = $info.FileMajorPart; Minor = $info.FileMinorPart
        Build = $info.FileBuildPart; Private = $info.FilePrivatePart
        Text = '{0}.{1}.{2}.{3}' -f $info.FileMajorPart, $info.FileMinorPart, $info.FileBuildPart, $info.FilePrivatePart
    }
}

# Returns the resolved toolset, or throws a message that names the installed
# toolsets. There is deliberately no fallback to another version.
function Resolve-PinnedMsvcToolset {
    param(
        [Parameter(Mandatory = $true)]$Lock,
        [string[]]$InstallationPaths = $null,
        [string]$VsWherePath = ''
    )
    $version = [string]$Lock.vcToolsVersion
    if ($null -eq $InstallationPaths) {
        $InstallationPaths = @(Get-VisualStudioInstallationPaths $VsWherePath)
    }
    $installed = [System.Collections.Generic.List[string]]::new()
    $found = [System.Collections.Generic.List[object]]::new()
    foreach ($installation in $InstallationPaths) {
        $msvcRoot = Join-Path $installation 'VC\Tools\MSVC'
        $vcvars = Join-Path $installation 'VC\Auxiliary\Build\vcvars64.bat'
        if (-not (Test-Path -LiteralPath $msvcRoot -PathType Container)) { continue }
        foreach ($dir in @(Get-ChildItem -LiteralPath $msvcRoot -Directory -ErrorAction SilentlyContinue)) {
            $installed.Add("$($dir.Name) ($installation)")
        }
        $toolsDir = Join-Path $msvcRoot $version
        $cl = Join-Path $toolsDir 'bin\Hostx64\x64\cl.exe'
        $link = Join-Path $toolsDir 'bin\Hostx64\x64\link.exe'
        if ((Test-Path -LiteralPath $cl -PathType Leaf) -and (Test-Path -LiteralPath $link -PathType Leaf) -and
            (Test-Path -LiteralPath $vcvars -PathType Leaf)) {
            $found.Add([pscustomobject]@{ Installation = $installation; ToolsDir = $toolsDir; Cl = $cl; Link = $link; VcVars64 = $vcvars })
        }
    }
    if ($found.Count -eq 0) {
        $list = if ($installed.Count -eq 0) { 'none' } else { ($installed | Sort-Object) -join ', ' }
        throw ("Pinned MSVC toolset $version (x64 host, x64 target) is not installed. Installed MSVC toolsets: $list. " +
               "Install 'MSVC $version' side by side with the Visual Studio Installer (Individual components). " +
               'This build does not fall back to another MSVC version.')
    }
    $selected = $found[0]
    $clVersion = Get-MsvcFileVersion $selected.Cl
    $linkVersion = Get-MsvcFileVersion $selected.Link
    $expectedLinker = [string]$Lock.expectedLinkerMajorMinor
    $expectedCompiler = [string]$Lock.expectedCompilerMajorMinor
    if ("$($linkVersion.Major).$($linkVersion.Minor)" -ne $expectedLinker) {
        throw "MSVC $version link.exe reports $($linkVersion.Text); the lock requires linker $expectedLinker."
    }
    if ("$($clVersion.Major).$($clVersion.Minor)" -ne $expectedCompiler) {
        throw "MSVC $version cl.exe reports $($clVersion.Text); the lock requires compiler $expectedCompiler."
    }
    return [pscustomobject]@{
        VcToolsVersion = $version
        Installation = $selected.Installation
        VcVars64 = $selected.VcVars64
        ToolsDir = $selected.ToolsDir
        ClPath = $selected.Cl
        LinkPath = $selected.Link
        ClFileVersion = $clVersion.Text
        LinkFileVersion = $linkVersion.Text
        ClBuild = $clVersion.Build
        LinkBuild = $linkVersion.Build
        ExpectedLinkerMajorMinor = $expectedLinker
        ExpectedCompilerMajorMinor = $expectedCompiler
        CandidateInstallations = @($found | ForEach-Object Installation)
    }
}

# Writes a batch file that callers "call" in place of vcvars64.bat. It must not
# use setlocal: the selected environment has to reach the caller and its
# children. Failures write to stderr because callers redirect stdout to nul.
function New-PinnedMsvcEnvironmentScript {
    param(
        [Parameter(Mandatory = $true)]$Toolset,
        [Parameter(Mandatory = $true)][string]$Path
    )
    foreach ($value in @($Toolset.VcVars64, $Toolset.ClPath, $Toolset.LinkPath, $Toolset.ToolsDir)) {
        if ($value.Contains('"') -or $value.Contains('%') -or $value.Contains('!')) {
            throw "Refusing to embed an MSVC path with batch metacharacters: $value"
        }
    }
    $version = $Toolset.VcToolsVersion
    $toolsDir = $Toolset.ToolsDir.TrimEnd('\') + '\'
    $lines = @(
        '@echo off'
        'rem RECOVERY3-R3A4 pinned MSVC environment. Generated; do not edit.'
        'set "GXOS_MSVC_PINNED="'
        'set "GXOS_MSVC_CL="'
        'set "GXOS_MSVC_LINK="'
        'set "VCToolsVersion="'
        'set "VCToolsInstallDir="'
        "call `"$($Toolset.VcVars64)`" -vcvars_ver=$version >nul 2>&1"
        "if errorlevel 1 (echo GXOS-MSVC-PIN result=FAIL reason=vcvars-rejected-$version 1>&2& exit /b 1)"
        "if /I not `"%VCToolsVersion%`"==`"$version`" (echo GXOS-MSVC-PIN result=FAIL reason=VCToolsVersion-%VCToolsVersion% 1>&2& exit /b 1)"
        "if /I not `"%VCToolsInstallDir%`"==`"$toolsDir`" (echo GXOS-MSVC-PIN result=FAIL reason=VCToolsInstallDir-mismatch 1>&2& exit /b 1)"
        "for /f `"delims=`" %%P in ('where cl.exe 2^>nul') do if not defined GXOS_MSVC_CL set `"GXOS_MSVC_CL=%%P`""
        "for /f `"delims=`" %%P in ('where link.exe 2^>nul') do if not defined GXOS_MSVC_LINK set `"GXOS_MSVC_LINK=%%P`""
        "if /I not `"%GXOS_MSVC_CL%`"==`"$($Toolset.ClPath)`" (echo GXOS-MSVC-PIN result=FAIL reason=cl-resolves-to-%GXOS_MSVC_CL% 1>&2& exit /b 1)"
        "if /I not `"%GXOS_MSVC_LINK%`"==`"$($Toolset.LinkPath)`" (echo GXOS-MSVC-PIN result=FAIL reason=link-resolves-to-%GXOS_MSVC_LINK% 1>&2& exit /b 1)"
        "set `"GXOS_MSVC_PINNED=$version`""
        "echo GXOS-MSVC-PIN result=PASS version=$version cl=%GXOS_MSVC_CL% link=%GXOS_MSVC_LINK%"
        'exit /b 0'
    )
    $lines | Set-Content -LiteralPath $Path -Encoding ASCII
    return $Path
}

# Runs the environment script once in isolation, so an unusable toolset fails
# before any build step starts.
function Test-PinnedMsvcEnvironmentScript([Parameter(Mandatory = $true)][string]$Path) {
    $probe = [System.IO.Path]::ChangeExtension($Path, '.probe.bat')
    @(
        '@echo off'
        'setlocal'
        "call `"$Path`" >nul"
        'if errorlevel 1 exit /b 1'
        'echo VCToolsVersion=%VCToolsVersion%'
        'echo cl=%GXOS_MSVC_CL%'
        'echo link=%GXOS_MSVC_LINK%'
        'echo pinned=%GXOS_MSVC_PINNED%'
        'exit /b 0'
    ) | Set-Content -LiteralPath $probe -Encoding ASCII
    # Merge stderr inside cmd: Windows PowerShell 5.1 with ErrorActionPreference
    # Stop turns any native stderr line into a terminating error.
    $output = (& cmd.exe /d /c "`"`"$probe`" 2>&1`"" | Out-String)
    $code = $LASTEXITCODE
    Remove-Item -LiteralPath $probe -Force -ErrorAction SilentlyContinue
    return [pscustomobject]@{ ExitCode = $code; Output = $output.Trim() }
}

function Initialize-PinnedMsvcToolset {
    param(
        [Parameter(Mandatory = $true)][string]$LockPath,
        [Parameter(Mandatory = $true)][string]$OutputDirectory,
        [string]$Label = 'build'
    )
    $lock = Get-MsvcToolsetLock $LockPath
    $toolset = Resolve-PinnedMsvcToolset -Lock $lock
    $null = New-Item -ItemType Directory -Force -Path $OutputDirectory
    $script = New-PinnedMsvcEnvironmentScript -Toolset $toolset -Path (Join-Path $OutputDirectory 'msvc-pinned-env.bat')
    $probe = Test-PinnedMsvcEnvironmentScript $script
    if ($probe.ExitCode -ne 0 -or $probe.Output -notmatch "(?m)^pinned=$([regex]::Escape($toolset.VcToolsVersion))\s*$") {
        throw "Pinned MSVC $($toolset.VcToolsVersion) environment could not be selected: $($probe.Output)"
    }
    $provenance = [ordered]@{
        schema = 'GUIDEXOS_MSVC_TOOLSET_PROVENANCE_V1'
        label = $Label
        lockPath = [System.IO.Path]::GetFullPath($LockPath)
        lockSha256 = (Get-FileHash -LiteralPath $LockPath -Algorithm SHA256).Hash
        vcToolsVersion = $toolset.VcToolsVersion
        installation = $toolset.Installation
        vcvars64 = $toolset.VcVars64
        toolsDir = $toolset.ToolsDir
        clPath = $toolset.ClPath
        linkPath = $toolset.LinkPath
        clFileVersion = $toolset.ClFileVersion
        linkFileVersion = $toolset.LinkFileVersion
        clSha256 = (Get-FileHash -LiteralPath $toolset.ClPath -Algorithm SHA256).Hash
        linkSha256 = (Get-FileHash -LiteralPath $toolset.LinkPath -Algorithm SHA256).Hash
        environmentScript = $script
        environmentProbe = $probe.Output
        selection = 'vswhere + vcvars64.bat -vcvars_ver; first cl.exe/link.exe on PATH verified'
    }
    $provenancePath = Join-Path $OutputDirectory 'msvc-toolset.json'
    $provenance | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $provenancePath -Encoding utf8
    return [pscustomobject]@{ Toolset = $toolset; EnvironmentScript = $script; ProvenancePath = $provenancePath; Provenance = $provenance }
}

# Independent post-build check of a linked PE: the optional header's linker
# version and the Rich header's tool build numbers.
function Get-PeLinkerEvidence([Parameter(Mandatory = $true)][string]$Path) {
    $bytes = [System.IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 0x40 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) { throw "Not a PE image: $Path" }
    $pe = [BitConverter]::ToInt32($bytes, 0x3C)
    if ($pe -le 0 -or $pe + 28 -gt $bytes.Length -or [BitConverter]::ToUInt32($bytes, $pe) -ne 0x00004550) { throw "Not a PE image: $Path" }
    $optional = $pe + 24
    $linker = '{0}.{1}' -f $bytes[$optional + 2], $bytes[$optional + 3]
    $richBuilds = [System.Collections.Generic.SortedSet[int]]::new()
    $richEntries = [System.Collections.Generic.List[string]]::new()
    $rich = -1
    for ($i = 0x40; $i -le $pe - 8; $i += 4) {
        if ($bytes[$i] -eq 0x52 -and $bytes[$i + 1] -eq 0x69 -and $bytes[$i + 2] -eq 0x63 -and $bytes[$i + 3] -eq 0x68) { $rich = $i; break }
    }
    if ($rich -ge 0) {
        $key = [BitConverter]::ToUInt32($bytes, $rich + 4)
        $start = -1
        for ($i = 0x40; $i -lt $rich; $i += 4) {
            if (([BitConverter]::ToUInt32($bytes, $i) -bxor $key) -eq 0x536E6144) { $start = $i; break }
        }
        if ($start -ge 0) {
            for ($i = $start + 16; $i + 8 -le $rich; $i += 8) {
                $compId = [BitConverter]::ToUInt32($bytes, $i) -bxor $key
                $count = [BitConverter]::ToUInt32($bytes, $i + 4) -bxor $key
                $prodId = [int]($compId -shr 16); $build = [int]($compId -band 0xFFFF)
                if ($prodId -eq 0 -and $build -eq 0) { continue }
                [void]$richBuilds.Add($build)
                $richEntries.Add("$prodId/$build x$count")
            }
        }
    }
    return [pscustomobject]@{ LinkerVersion = $linker; RichPresent = ($rich -ge 0); RichBuilds = @($richBuilds); RichEntries = @($richEntries) }
}

function Test-PinnedMsvcPeImage {
    param([Parameter(Mandatory = $true)][string]$Path, [Parameter(Mandatory = $true)]$Provenance)
    $violations = [System.Collections.Generic.List[string]]::new()
    $evidence = Get-PeLinkerEvidence $Path
    $linkParts = ([string]$Provenance.linkFileVersion).Split('.')
    $clParts = ([string]$Provenance.clFileVersion).Split('.')
    $expectedLinker = '{0}.{1}' -f $linkParts[0], $linkParts[1]
    if ($evidence.LinkerVersion -ne $expectedLinker) { $violations.Add("pe-linker-version-$($evidence.LinkerVersion)-expected-$expectedLinker") }
    if (-not $evidence.RichPresent) { $violations.Add('pe-rich-header-missing') }
    elseif ($evidence.RichBuilds -notcontains [int]$linkParts[2]) { $violations.Add("pe-rich-missing-linker-build-$($linkParts[2])") }
    elseif ($evidence.RichBuilds -notcontains [int]$clParts[2]) { $violations.Add("pe-rich-missing-compiler-build-$($clParts[2])") }
    return [pscustomobject]@{ Violations = @($violations); Evidence = $evidence }
}
