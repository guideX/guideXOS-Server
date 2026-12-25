[CmdletBinding()]
param([string]$OutputDirectory = 'out\input3d-r17r11-current\hosted')
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
$compiler = (Get-Command g++.exe -ErrorAction Stop).Source
$output = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $output -Force | Out-Null
$include = Join-Path $root 'kernel\core\include'

function Invoke-HostedTest([string]$Name, [string[]]$Arguments) {
    $exe = Join-Path $output ($Name + '.exe')
    & $compiler @Arguments '-o' $exe
    if ($LASTEXITCODE -ne 0) { throw "$Name compilation failed ($LASTEXITCODE)." }
    & $exe
    if ($LASTEXITCODE -ne 0) { throw "$Name failed ($LASTEXITCODE)." }
    "PASS $Name" | Add-Content -LiteralPath (Join-Path $output 'summary.log')
}

if (Test-Path -LiteralPath (Join-Path $output 'summary.log')) {
    Remove-Item -LiteralPath (Join-Path $output 'summary.log') -Force
}
$core14 = @('-std=c++14','-Wall','-Wextra','-Werror','-O2','-iquote',$include)
$core17 = @('-std=c++17','-Wall','-Wextra','-O2','-iquote',$include)
Invoke-HostedTest 'nic_admission_missing_policy' ($core14 + @('tests\nic_admission_test.cpp'))
Invoke-HostedTest 'nic_admission_restricted' ($core14 + @('-DGXOS_INPUT3D_R17R11_NIC_RESTRICTED=1',
    'tests\nic_admission_test.cpp'))
Invoke-HostedTest 'nic_admission_authorized' ($core14 + @('-DGXOS_NIC_POLICY_LEGACY_NETWORKING=1',
    'tests\nic_admission_test.cpp'))
Invoke-HostedTest 'requester_handoff' ($core14 + @('tests\requester_handoff_test.cpp'))
Invoke-HostedTest 'ahci_observation' ($core14 + @('tests\ahci_observation_test.cpp'))
Invoke-HostedTest 'pci_resource_contract' ($core14 + @('tests\pci_resource_contract_test.cpp'))
Invoke-HostedTest 'iommu_manager' ($core14 + @('tests\iommu_manager_test.cpp'))
Invoke-HostedTest 'iommu_ownership_model' ($core14 + @('tests\iommu_ownership_model_test.cpp'))
Invoke-HostedTest 'iommu_service' ($core14 + @('-pthread','-DGXOS_IOMMU_HOSTED_TEST',
    'tests\iommu_service_test.cpp','kernel\core\iommu_service.cpp'))
Invoke-HostedTest 'iommu_trusted_ownership' ($core14 + @('-pthread','-DGXOS_IOMMU_HOSTED_TEST',
    'tests\iommu_trusted_ownership_test.cpp','kernel\core\iommu_service.cpp'))
Invoke-HostedTest 'vtd_image' ($core17 + @('tests\vtd_image_test.cpp'))
Invoke-HostedTest 'vtd_qualification' ($core17 + @('tests\vtd_qualification_test.cpp'))
Invoke-HostedTest 'intel_dmar' ($core17 + @('tests\intel_dmar_test.cpp'))
Invoke-HostedTest 'xhci' ($core17 + @('tests\xhci_test.cpp'))
Invoke-HostedTest 'usb_controller' ($core17 + @('tests\usb_controller_test.cpp'))
Invoke-HostedTest 'usb_hid_transport' ($core17 + @('tests\usb_hid_transport_test.cpp'))
Invoke-HostedTest 'keyboard_input' ($core17 + @('tests\keyboard_input_test.cpp'))
Invoke-HostedTest 'pci_firmware_resources' ($core14 + @('-pthread','tests\pci_firmware_resources_test.cpp'))
Invoke-HostedTest 'modern_input_diagnostics' ($core17 + @('-pthread','-DGXOS_INPUT3D_DIAGNOSTICS=1',
    'tests\modern_input_diagnostics_test.cpp','kernel\core\modern_input_diagnostics.cpp'))
Invoke-HostedTest 'input_manager_keyboard' @('-std=c++17','-Wall','-Wextra','-O2','-DGXOS_HOSTED_TEST=1',
    '-DGXOS_INPUT3D_DIAGNOSTICS=1','-ffunction-sections','-fdata-sections',
    '-iquote','kernel\core','-iquote',$include,'-Ikernel\arch\amd64\include',
    'tests\input_manager_keyboard_test.cpp','kernel\core\input_manager.cpp',
    'kernel\core\display_input_mapper.cpp','kernel\core\modern_input_diagnostics.cpp',
    '-Wl,--gc-sections')

Write-Output "Hosted INPUT3D regression suite: 20 tests PASS"
