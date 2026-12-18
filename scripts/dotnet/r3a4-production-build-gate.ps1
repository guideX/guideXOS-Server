# RECOVERY3-R3A4: post-build gate for the production NativeAOT image.
#
# Dot-source this file. Test-R3A4ProductionBuild returns a list of violations
# (empty means accepted). It checks, independently of the build scripts' own
# claims, that:
#   - the runtime pack and the managed build each recorded the locked MSVC
#     toolset, with the same cl.exe and link.exe;
#   - the batch log shows the pinned cl.exe/link.exe resolving first and no
#     other MSVC toolset directory anywhere in the log;
#   - the linked PE carries the pinned linker version and Rich-header builds;
#   - the runtime pack enabled heap telemetry on the 64 KiB persistent arena;
#   - the ELF contains the heap telemetry and Notes input evidence markers.
# The R3A3 launch-profile gate (c188-production-profile-gate.ps1) is separate
# and unchanged.

. (Join-Path $PSScriptRoot 'msvc-toolset-pin.ps1')

function Test-R3A4ProductionBuild {
    param(
        [Parameter(Mandatory = $true)][string]$BuildRoot,
        [Parameter(Mandatory = $true)][string]$LockPath
    )
    $violations = [System.Collections.Generic.List[string]]::new()
    $lock = Get-MsvcToolsetLock $LockPath
    $version = [string]$lock.vcToolsVersion
    $artifacts = Join-Path $BuildRoot 'nativeaot\artifacts'
    $managedProvenancePath = Join-Path $artifacts 'msvc-toolset.json'
    $runtimeManifestPath = Join-Path $BuildRoot 'runtime-pack\runtime-pack.manifest.json'
    $logPath = Join-Path $artifacts 'build-native-hostlog.log'
    $exePath = Join-Path $artifacts 'HostLogProof.exe'
    $elfPath = Join-Path $artifacts 'HostLogProof.elf'
    foreach ($required in @($managedProvenancePath, $runtimeManifestPath, $logPath, $exePath, $elfPath)) {
        if (-not (Test-Path -LiteralPath $required -PathType Leaf)) { $violations.Add("missing-$([System.IO.Path]::GetFileName($required))") }
    }
    if ($violations.Count -ne 0) { return @($violations) }

    $managed = Get-Content -LiteralPath $managedProvenancePath -Raw | ConvertFrom-Json
    $runtime = Get-Content -LiteralPath $runtimeManifestPath -Raw | ConvertFrom-Json
    if ([string]$managed.vcToolsVersion -ne $version) { $violations.Add("managed-toolset-$($managed.vcToolsVersion)") }
    $runtimeToolset = $null
    if ($runtime.PSObject.Properties.Name -contains 'msvcToolset') { $runtimeToolset = $runtime.msvcToolset }
    if ($null -eq $runtimeToolset) {
        $violations.Add('runtime-pack-toolset-unrecorded')
    } else {
        if ([string]$runtimeToolset.vcToolsVersion -ne $version) { $violations.Add("runtime-pack-toolset-$($runtimeToolset.vcToolsVersion)") }
        if ([string]$runtimeToolset.clPath -ne [string]$managed.clPath -or [string]$runtimeToolset.linkPath -ne [string]$managed.linkPath) {
            $violations.Add('runtime-pack-and-managed-toolsets-differ')
        }
    }
    foreach ($field in @('clPath', 'linkPath')) {
        $value = [string]$managed.$field
        if ($value -notmatch ('\\VC\\Tools\\MSVC\\' + [regex]::Escape($version) + '\\bin\\Hostx64\\x64\\(cl|link)\.exe$')) {
            $violations.Add("managed-$field-outside-pinned-toolset")
        }
    }
    if (-not ($runtime.PSObject.Properties.Name -contains 'heapTelemetry') -or -not [bool]$runtime.heapTelemetry) {
        $violations.Add('runtime-pack-heap-telemetry-disabled')
    }
    if ([long]$runtime.managedHeapBytes -ne 65536 -or [string]$runtime.managedHeapConfiguration -ne 'Primary64KiB') {
        $violations.Add('arena-not-primary64kib')
    }

    $log = [System.IO.File]::ReadAllText($logPath)
    $whereLines = @([regex]::Matches($log, '(?im)^[A-Z]:\\[^\r\n]*\\(?:cl|link)\.exe\s*$') | ForEach-Object { $_.Value.Trim() })
    $firstLink = @($whereLines | Where-Object { $_ -match '\\link\.exe$' } | Select-Object -First 1)
    $firstCl = @($whereLines | Where-Object { $_ -match '\\cl\.exe$' } | Select-Object -First 1)
    if ($firstLink.Count -eq 0 -or $firstLink[0] -ne [string]$managed.linkPath) { $violations.Add('log-first-link-not-pinned') }
    if ($firstCl.Count -eq 0 -or $firstCl[0] -ne [string]$managed.clPath) { $violations.Add('log-first-cl-not-pinned') }
    foreach ($foreign in @([regex]::Matches($log, '\\VC\\Tools\\MSVC\\(\d+\.\d+\.\d+)\\') | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)) {
        if ($foreign -ne $version) { $violations.Add("log-mentions-msvc-$foreign") }
    }

    $pe = Test-PinnedMsvcPeImage -Path $exePath -Provenance $managed
    foreach ($item in $pe.Violations) { $violations.Add($item) }

    $elfText = [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($elfPath))
    foreach ($marker in @('[NATIVEAOT-HEAP-STAT] phase=', ' live=unmeasured reclaim=none', 'R3A4-NOTES-INPUT seq=')) {
        if (-not $elfText.Contains($marker)) { $violations.Add("elf-missing-$($marker.Trim())") }
    }
    return @($violations)
}
