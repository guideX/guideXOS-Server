Set-StrictMode -Version Latest

# CPU7D4 Native ELF stack-compatibility gate.
#
# The analysis lives in native-elf-stack-inspector.cs (compiled here with
# Add-Type). This module supplies the policy from the kernel headers, the
# disassembler, the report files and the byte binding used by packaging:
#
#   $gate = Assert-NativeElfStackCompatibility -ElfPath ... -ReportDirectory ...
#   ... copy / stage ...
#   Assert-NativeElfInspectedBytes -Path <staged copy> -Sha256 $gate.Sha256
#
# There is deliberately no switch or environment variable that skips the
# inspection: a missing tool, an unreadable header or an inspector error is a
# gate failure.

$script:InspectorSource = Join-Path $PSScriptRoot 'native-elf-stack-inspector.cs'

function Import-NativeElfStackInspector {
    if ('GuideXOS.NativeElfStack.Inspector' -as [type]) { return }
    if (!(Test-Path -LiteralPath $script:InspectorSource -PathType Leaf)) {
        throw "Native ELF stack inspector source is missing: $($script:InspectorSource)"
    }
    Add-Type -TypeDefinition (Get-Content -LiteralPath $script:InspectorSource -Raw) -Language CSharp -ErrorAction Stop
}

function Get-NativeElfStackPolicy {
    [CmdletBinding()]
    param([string]$RepositoryRoot = (Split-Path -Parent $PSScriptRoot))

    $guardHeader = Join-Path $RepositoryRoot 'kernel\core\include\kernel\amd64_kernel_guard_pages.h'
    $stackHeader = Join-Path $RepositoryRoot 'kernel\core\include\kernel\amd64_native_elf_stack.h'
    foreach ($h in @($guardHeader, $stackHeader)) {
        if (!(Test-Path -LiteralPath $h -PathType Leaf)) { throw "Stack policy header is missing: $h" }
    }
    $guard = Get-Content -LiteralPath $guardHeader -Raw
    $stack = Get-Content -LiteralPath $stackHeader -Raw
    $pages = [regex]::Match($guard, 'constexpr uint64_t kGuardPages = (\d+);')
    $slack = [regex]::Match($guard, 'constexpr uint64_t kMaxStackStepBytes = kGuardBytes - (\d+)u;')
    $bytes = [regex]::Match($guard, 'constexpr uint64_t kGuardBytes = kGuardPages \* page_editor::kPageBytes;')
    $runtime = [regex]::Match($stack, 'constexpr uint64_t kGuardBytes = guard_pages::kGuardBytes;')
    if (!$pages.Success -or !$slack.Success -or !$bytes.Success -or !$runtime.Success) {
        throw 'Could not read the CPU7D2/CPU7D3 guard policy (kGuardPages, kGuardBytes, kMaxStackStepBytes, runtime_stack::kGuardBytes) from the kernel headers.'
    }
    $policy = New-Object GuideXOS.NativeElfStack.Policy
    $policy.GuardBytes = [int64]$pages.Groups[1].Value * 4096
    $policy.MaxGapBytes = $policy.GuardBytes - [int64]$slack.Groups[1].Value
    # Largest write an exception makes on the interrupted stack before
    # leaving it (exception_entry.asm): 15 alignment + 5 CPU words + error +
    # vector + 15 GPRs = 191 bytes, rounded up.
    $policy.InterruptFrameBytes = 192
    $policy.Source = "$guardHeader; $stackHeader"
    return $policy
}

function Resolve-NativeElfObjdump {
    [CmdletBinding()]
    param([string]$Objdump = '')

    $candidates = @()
    if (![string]::IsNullOrWhiteSpace($Objdump)) {
        $candidates = @($Objdump)
    } else {
        if (![string]::IsNullOrWhiteSpace($env:GUIDEXOS_OBJDUMP)) { $candidates += $env:GUIDEXOS_OBJDUMP }
        $candidates += 'C:\mingw64\bin\objdump.exe'
        $cmd = Get-Command objdump -ErrorAction SilentlyContinue
        if ($cmd) { $candidates += $cmd.Source }
    }
    foreach ($c in $candidates) {
        if (Test-Path -LiteralPath $c -PathType Leaf) { return (Get-Item -LiteralPath $c).FullName }
    }
    throw "GNU objdump (x86-64) is required for the Native ELF stack gate and was not found: $($candidates -join '; ')"
}

function Test-NativeElfStackCompatibility {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string]$ElfPath,
        [Parameter(Mandatory = $true)][string]$ReportDirectory,
        [string]$Objdump = '',
        [string]$RepositoryRoot = (Split-Path -Parent $PSScriptRoot),
        [string]$Label = ''
    )

    Import-NativeElfStackInspector
    $policy = Get-NativeElfStackPolicy -RepositoryRoot $RepositoryRoot
    $tool = Resolve-NativeElfObjdump -Objdump $Objdump
    $reportRoot = [System.IO.Path]::GetFullPath($ReportDirectory)
    New-Item -ItemType Directory -Path $reportRoot -Force | Out-Null
    $result = [GuideXOS.NativeElfStack.Inspector]::Inspect([System.IO.Path]::GetFullPath($ElfPath), $tool, $reportRoot, $policy)

    $name = if ([string]::IsNullOrWhiteSpace($Label)) { [System.IO.Path]::GetFileName($ElfPath) } else { $Label }
    $lines = @()
    $lines += "native-elf-stack-gate=$(if ($result.Passed) { 'PASS' } else { 'FAIL' })"
    $lines += "elf=$($result.Path)"
    $lines += "sha256=$($result.Sha256) bytes=$($result.Bytes)"
    $lines += "disassembler=$($result.Disassembler) version=$($result.DisassemblerVersion)"
    $lines += "policy guard-bytes=$($result.GuardBytes) max-gap-bytes<$($result.MaxGapBytes) exception-frame-bytes=$($result.InterruptFrameBytes)"
    $lines += ("entry=0x{0:x} exec-segments={1} exec-bytes={2} instructions={3}" -f $result.Entry, $result.ExecutableSegments, $result.ExecutableBytes, $result.Instructions)
    $lines += ("max-gap={0} at 0x{1:x} largest-single-descent={2} at 0x{3:x} indirect-entry-gap={4}" -f $result.MaxGapObserved, $result.MaxGapAddress, $result.LargestSingleDescent, $result.LargestSingleDescentAddress, $result.IndirectEntryGap)
    $lines += "indirect-calls=$($result.IndirectCalls) indirect-jumps=$($result.IndirectJumps) resolved-jump-tables=$($result.ResolvedJumpTables) unresolved-indirect-jumps=$($result.UnresolvedIndirectJumps)"
    $lines += "loader-rebase-windows-in-code=$($result.LoaderWindows) fixpoint-passes=$($result.FixpointPasses)"
    $lines += "findings=$($result.Findings.Count)"
    foreach ($f in $result.Findings) { $lines += "  $($f.ToString())" }
    $textPath = Join-Path $reportRoot "$name.stack-gate.txt"
    $jsonPath = Join-Path $reportRoot "$name.stack-gate.json"
    $lines | Set-Content -LiteralPath $textPath -Encoding UTF8
    # The per-field loader windows stay in memory (hosted cross-check); the
    # report records their count.
    $result | Select-Object -Property * -ExcludeProperty Windows | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $jsonPath -Encoding UTF8
    $result | Add-Member -NotePropertyName ReportText -NotePropertyValue $textPath -Force
    $result | Add-Member -NotePropertyName ReportJson -NotePropertyValue $jsonPath -Force
    $result | Add-Member -NotePropertyName Summary -NotePropertyValue ($lines -join [Environment]::NewLine) -Force
    return $result
}

function Assert-NativeElfStackCompatibility {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string]$ElfPath,
        [Parameter(Mandatory = $true)][string]$ReportDirectory,
        [string]$Objdump = '',
        [string]$RepositoryRoot = (Split-Path -Parent $PSScriptRoot),
        [string]$Label = ''
    )

    $result = Test-NativeElfStackCompatibility -ElfPath $ElfPath -ReportDirectory $ReportDirectory -Objdump $Objdump -RepositoryRoot $RepositoryRoot -Label $Label
    if (!$result.Passed) {
        $first = @($result.Findings | Select-Object -First 8 | ForEach-Object { $_.ToString() })
        throw ("Native ELF stack gate FAILED for $($result.Path) (sha256 $($result.Sha256)): $($result.Findings.Count) finding(s). " +
            ($first -join ' | ') + " Report: $($result.ReportText)")
    }
    return $result
}

# Binds packaging to the inspected bytes: the file must still hash to the
# SHA-256 the gate recorded.
function Assert-NativeElfInspectedBytes {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Sha256
    )

    if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Inspected Native ELF is missing: $Path" }
    if ($Sha256 -notmatch '^[0-9a-fA-F]{64}$') { throw "Invalid inspected SHA-256: $Sha256" }
    $actual = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
    if ($actual -ne $Sha256.ToUpperInvariant()) {
        throw "Native ELF bytes changed after stack-gate inspection: $Path is $actual, inspected $($Sha256.ToUpperInvariant())."
    }
}

Export-ModuleMember -Function Get-NativeElfStackPolicy, Resolve-NativeElfObjdump, Test-NativeElfStackCompatibility,
    Assert-NativeElfStackCompatibility, Assert-NativeElfInspectedBytes, Import-NativeElfStackInspector
