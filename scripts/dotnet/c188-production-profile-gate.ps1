# RECOVERY3-R3A3: production NativeAOT launch-profile gate.
#
# Shared by build-c188-production-nativeaot.ps1 (hard gate after every build)
# and scripts/test-dotnet-nativeaot-launch-profile.ps1 (hosted qualification
# against the failed R3A image, the R33 diagnostic image and new candidates).
#
# The production composite runs on one Primary64KiB, image-backed arena that
# is never collected (runtime-pack allocationStrategy
# bounded-static-image-backed-no-collection). Every byte allocated on first
# launch is permanent, so the image must be the C166 ordinary build: Notes'
# in-image C154/C155/C156 proof suites must not run (or be linked) in it. The
# C155 return-session arming path must stay, because the production kernel is
# built with GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION (R36 contract).

Set-StrictMode -Version Latest

$script:C188ProductionRequiredElfMarkers = @(
    # HOSTLOGPROOF_C166_ORDINARY_BUILD readiness marker (ManagedNotes.cs).
    'C166-ORDINARY-READY',
    # HOSTLOGPROOF_C155_MANAGED_NOTES_SESSION arming path, which the kernel's
    # C155 return-session check depends on.
    'C155-SESSION-ARMED'
)

$script:C188ProductionForbiddenElfMarkers = @(
    # First-launch proof suites gated by !HOSTLOGPROOF_C166_ORDINARY_BUILD.
    'C155-SESSION-CORE',
    'C155-REGRESSIONS',
    'C155-RESTORE-TEST',
    'C156-REGRESSIONS',
    'C156-MODIFIER-DECODE',
    'C154-CLIPBOARD-CORE'
)

function Test-C188ProductionLaunchProfile {
    <#
    Returns the list of violations (empty when the image qualifies).
    #>
    param(
        [Parameter(Mandatory = $true)][string]$ElfPath,
        [Parameter(Mandatory = $true)][string]$RuntimePackManifestPath
    )
    $violations = [System.Collections.Generic.List[string]]::new()
    if (-not (Test-Path -LiteralPath $ElfPath -PathType Leaf)) {
        $violations.Add("elf-missing:$ElfPath")
        return $violations.ToArray()
    }
    if (-not (Test-Path -LiteralPath $RuntimePackManifestPath -PathType Leaf)) {
        $violations.Add("runtime-pack-manifest-missing:$RuntimePackManifestPath")
        return $violations.ToArray()
    }

    # Managed u8 literals are stored as UTF-8 bytes; Latin1 keeps a 1:1 map.
    $elfText = [System.Text.Encoding]::Latin1.GetString(
        [System.IO.File]::ReadAllBytes($ElfPath))
    foreach ($marker in $script:C188ProductionRequiredElfMarkers) {
        if (-not $elfText.Contains($marker)) { $violations.Add("elf-missing-marker:$marker") }
    }
    foreach ($marker in $script:C188ProductionForbiddenElfMarkers) {
        if ($elfText.Contains($marker)) { $violations.Add("elf-proof-suite-marker:$marker") }
    }

    $manifest = Get-Content -LiteralPath $RuntimePackManifestPath -Raw | ConvertFrom-Json
    $field = {
        param($name)
        $property = $manifest.PSObject.Properties[$name]
        if ($null -eq $property) { return $null }
        return $property.Value
    }
    if (-not [bool](& $field 'persistentCompositeLifecycle')) {
        $violations.Add('runtime-pack:persistentCompositeLifecycle!=true')
    }
    if ([bool](& $field 'c188r12r4r5GcOwnershipProof')) {
        $violations.Add('runtime-pack:c188r12r4r5GcOwnershipProof=true')
    }
    if ([string](& $field 'allocationMode') -ne 'Allocating') {
        $violations.Add("runtime-pack:allocationMode=$(& $field 'allocationMode')")
    }
    if ([string](& $field 'managedHeapConfiguration') -ne 'Primary64KiB') {
        $violations.Add("runtime-pack:managedHeapConfiguration=$(& $field 'managedHeapConfiguration')")
    }
    if ([long](& $field 'managedHeapBytes') -ne 65536) {
        $violations.Add("runtime-pack:managedHeapBytes=$(& $field 'managedHeapBytes')")
    }
    if ([string](& $field 'allocationStrategy') -ne 'bounded-static-image-backed-no-collection') {
        $violations.Add("runtime-pack:allocationStrategy=$(& $field 'allocationStrategy')")
    }
    if ([string](& $field 'identity') -ne 'guidexos-nativeaot-runtime-pack-amd64-persistent-composite-lifecycle-v1') {
        $violations.Add("runtime-pack:identity=$(& $field 'identity')")
    }
    return $violations.ToArray()
}
