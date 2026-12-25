$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\scripts\input3d-r17r11-policy.ps1')
$checks = 0
function Assert-Policy([bool]$Condition, [string]$Name) {
    $script:checks++
    if (-not $Condition) { throw "R17R11 policy assertion failed: $Name" }
}
function Assert-Before([string]$Text, [string]$First, [string]$Second, [string]$Name) {
    $a = $Text.IndexOf($First, [StringComparison]::Ordinal)
    $b = $Text.IndexOf($Second, [StringComparison]::Ordinal)
    Assert-Policy ($a -ge 0 -and $b -gt $a) $Name
}

$ops = @('controller-reset','bus-master-enable','descriptor-programming',
    'rx-tx-activation','interrupt-activation','network-transmit')
$isoHash = 'a' * 64
$policyHash = 'b' * 64
$manifest = [pscustomobject]@{
    schemaVersion = 1
    sha256 = $isoHash
    requesterPolicyId = 'INPUT3D-R17R11-RESTRICTED-DENY-ALL-NIC'
    requesterPolicyVersion = 1
    diagnosticMode = 'INPUT3D R17R11 restricted NIC requester admission'
    sourceGitCommit = 'c' * 40
    diagnosticCompileFlags = 'GXOS_INPUT3D_DIAGNOSTICS=1;GXOS_INPUT3D_SKIP_PCI_AUDIO=1;GXOS_INPUT3D_R17R11_NIC_RESTRICTED=1'
    restrictedRequesterOperations = $ops
    requesterPolicySha256 = $policyHash
    inputFiles = @([pscustomobject]@{ path='ESP/requester-policy.txt'; sha256=$policyHash })
    efiImage = [pscustomobject]@{ sha256=('d' * 64) }
}
Assert-Policy (Test-Input3dR17R11CandidateManifest $manifest $isoHash) 'valid authenticated restricted candidate accepted'

$bad = $manifest | Select-Object *
$bad.requesterPolicyId = 'LEGACY-SUPPORTED-E1000'
Assert-Policy (-not (Test-Input3dR17R11CandidateManifest $bad $isoHash)) 'authorized legacy policy rejected'
$bad = $manifest | Select-Object *
$bad.sha256 = 'e' * 64
Assert-Policy (-not (Test-Input3dR17R11CandidateManifest $bad $isoHash)) 'ISO identity mismatch rejected'
$bad = $manifest | Select-Object *
$bad.requesterPolicyVersion = 2
Assert-Policy (-not (Test-Input3dR17R11CandidateManifest $bad $isoHash)) 'unknown policy version rejected'
$bad = $manifest | Select-Object *
$bad.restrictedRequesterOperations = @($ops | Where-Object { $_ -ne 'network-transmit' })
Assert-Policy (-not (Test-Input3dR17R11CandidateManifest $bad $isoHash)) 'incomplete operation deny list rejected'
$bad = $manifest | Select-Object *
$bad.restrictedRequesterOperations = @($ops + 'unknown-operation')
Assert-Policy (-not (Test-Input3dR17R11CandidateManifest $bad $isoHash)) 'unexpected operation entry rejected'
$bad = $manifest | Select-Object *
$bad.inputFiles = @()
Assert-Policy (-not (Test-Input3dR17R11CandidateManifest $bad $isoHash)) 'policy file missing from artifact rejected'
$bad = $manifest | Select-Object *
$bad.inputFiles = @([pscustomobject]@{ path='ESP/requester-policy.txt'; sha256=('f' * 64) })
Assert-Policy (-not (Test-Input3dR17R11CandidateManifest $bad $isoHash)) 'policy hash disagreement rejected'
$bad = $manifest | Select-Object *
$bad.diagnosticCompileFlags = 'GXOS_INPUT3D_DIAGNOSTICS=1;GXOS_NIC_POLICY_LEGACY_NETWORKING=1'
Assert-Policy (-not (Test-Input3dR17R11CandidateManifest $bad $isoHash)) 'incompatible compile policy rejected'
$bad = $manifest | Select-Object *
$bad.sourceGitCommit = 'unknown'
Assert-Policy (-not (Test-Input3dR17R11CandidateManifest $bad $isoHash)) 'unauthenticated source identity rejected'
$bad = $manifest | Select-Object *
$bad.efiImage = $null
Assert-Policy (-not (Test-Input3dR17R11CandidateManifest $bad $isoHash)) 'missing EFI image identity rejected'

# Source contract checks prove each production entry point reaches admission
# before the corresponding side effect. Hosted policy tests above exercise the
# same decisions with a deterministic requester and event trace.
$nicSource = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\kernel\core\nic.cpp'))
$dhcpSource = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\kernel\core\dhcp.cpp'))
$mainSource = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\kernel\core\main.cpp'))
$dmaPolicySource = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\kernel\core\include\kernel\dma_policy.h'))
$buildSource = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\build.ps1'))
$kernelMakefile = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\kernel\makefile'))
Assert-Before $nicSource 'static bool init_e1000' 'mmio_write32(mmioBase, E1000_CTRL, ctrl | E1000_CTRL_RST)' 'controller reset is after admission function entry'
$resetBody = $nicSource.Substring($nicSource.IndexOf('static bool init_e1000'))
Assert-Before $resetBody 'admit(nic_admission::Operation::ControllerReset)' 'E1000_CTRL_RST' 'admission precedes global reset'
$rxBody = $nicSource.Substring($nicSource.IndexOf('static bool init_rx'))
Assert-Before $rxBody 'DescriptorProgramming' 'E1000_RDBAL' 'admission precedes RX descriptor programming'
Assert-Before $rxBody 'RxTxActivation' 'E1000_RCTL' 'admission precedes RX activation'
$txBody = $nicSource.Substring($nicSource.IndexOf('static bool init_tx'))
Assert-Before $txBody 'DescriptorProgramming' 'E1000_TDBAL' 'admission precedes TX descriptor programming'
Assert-Before $txBody 'RxTxActivation' 'E1000_TCTL' 'admission precedes TX activation'
$sendBody = $nicSource.Substring($nicSource.IndexOf('Status send_frame'))
Assert-Before $sendBody 'NetworkTransmit' 'E1000_TDT' 'admission precedes TX submission'
Assert-Policy (-not $nicSource.Contains('pci_write32')) 'NIC driver has no PCI bus-master write path'
Assert-Before $dhcpSource.Substring($dhcpSource.IndexOf('Status dhcp_send')) 'admission_allows_transmit' 'udp::send' 'DHCP send is suppressed before UDP transmission'
Assert-Before $dhcpSource.Substring($dhcpSource.IndexOf('Status discover()')) 'admission_allows_transmit' 'udp::bind' 'DHCP discovery is suppressed before socket state changes'
Assert-Before $mainSource 'NIC_PROBE_ADMISSION_DENIED' 'kernel::nic::init();' 'denied BootInfo path cannot retry through PCI scan'
Assert-Policy ($buildSource.Contains('SetEnvironmentVariable(') -and $buildSource.Contains('EXTRA_CFLAGS", ($KernelExtraCFlags -join " ")')) 'all build policy flags are passed through the make process environment'
Assert-Policy ($kernelMakefile.Contains('CFLAGS += $(EXTRA_CFLAGS)')) 'kernel makefile consumes the inherited build policy flags'
Assert-Policy ($dmaPolicySource.Contains('constexpr inline Policy build_policy()')) 'requester policy can be constant-initialized in the freestanding kernel'
Assert-Policy ($nicSource.Contains('static constexpr nic_admission::Policy s_admissionPolicy')) 'NIC admission policy has no unrun global constructor dependency'

Write-Output "INPUT3D R17R11 candidate policy and source contract: $checks checks passed"
