Set-StrictMode -Version Latest

function Test-Input3dR17R11CandidateManifest {
    param(
        [Parameter(Mandatory)]$Manifest,
        [Parameter(Mandatory)][string]$IsoSha256
    )

    if ($null -eq $Manifest -or $Manifest.schemaVersion -ne 1) { return $false }
    if ($Manifest.sha256 -cne $IsoSha256.ToLowerInvariant()) { return $false }
    if ($Manifest.requesterPolicyId -cne 'INPUT3D-R17R11-RESTRICTED-DENY-ALL-NIC') { return $false }
    if ($Manifest.requesterPolicyVersion -ne 1) { return $false }
    if ($Manifest.diagnosticMode -cne 'INPUT3D R17R11 restricted NIC requester admission') { return $false }
    if ($Manifest.sourceGitCommit -notmatch '^[0-9a-fA-F]{40}$') { return $false }
    if ($Manifest.diagnosticCompileFlags -cnotmatch '(^|;)GXOS_INPUT3D_R17R11_NIC_RESTRICTED=1($|;)') { return $false }

    $required = @(
        'controller-reset', 'bus-master-enable', 'descriptor-programming',
        'rx-tx-activation', 'interrupt-activation', 'network-transmit'
    )
    $actual = @($Manifest.restrictedRequesterOperations | ForEach-Object { [string]$_ } | Sort-Object -Unique)
    $expected = @($required | Sort-Object -Unique)
    if ($actual.Count -ne $expected.Count) { return $false }
    for ($i = 0; $i -lt $expected.Count; $i++) {
        if ($actual[$i] -cne $expected[$i]) { return $false }
    }

    if ($Manifest.requesterPolicySha256 -notmatch '^[0-9a-fA-F]{64}$') { return $false }
    $policyRecord = @($Manifest.inputFiles | Where-Object {
        $_.path -match '(^|/)requester-policy\.txt$'
    })
    if ($policyRecord.Count -ne 1 -or
        $policyRecord[0].sha256 -cne $Manifest.requesterPolicySha256.ToLowerInvariant()) { return $false }
    if ($null -eq $Manifest.efiImage -or $Manifest.efiImage.sha256 -notmatch '^[0-9a-fA-F]{64}$') { return $false }
    return $true
}
