Set-StrictMode -Version Latest

# CPU7D5 Native ELF admission table.
#
# Turns CPU7D4 stack-gate results into the binary table that is compiled into
# the kernel (layout: kernel/core/include/kernel/native_elf_admission.h):
#
#   $record = New-NativeElfAdmissionRecord -Name PacMan -PackageRoot ... -ReportDirectory ...
#   Write-NativeElfAdmissionTable -Records @($record) -Profile ... -KernelDirectory ... -OutputDirectory ...
#   ... build the kernel ...
#   Assert-NativeElfAdmissionTableEmbedded -KernelPath kernel.elf -TablePath ...
#
# The table is trusted because it is part of the kernel image, not because of
# anything stored in it. A package that fails the gate still gets a record
# (result = incompatible) so the kernel can name the reason when it refuses.

Import-Module -Name (Join-Path $PSScriptRoot 'native-elf-stack-gate.psm1') -DisableNameChecking

$script:HeaderBytes = 64
$script:RecordBytes = 512
$script:MaxRecords = 16
$script:MaxElfBytes = 16MB
$script:PolicyVersion = 1
$script:ProfileIds = @{ Development = 1; ServerV03PacManOnly = 2; ServerV03PublicPreviewPacManOnly = 3 }

function ConvertTo-HexString([byte[]]$Bytes) { return ([BitConverter]::ToString($Bytes)).Replace('-', '').ToLowerInvariant() }

function Get-BytesSha256([byte[]]$Bytes) {
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return ,$sha.ComputeHash($Bytes) } finally { $sha.Dispose() }
}

function Set-U16([byte[]]$Buffer, [int]$Offset, [uint16]$Value) { [BitConverter]::GetBytes($Value).CopyTo($Buffer, $Offset) }
function Set-U32([byte[]]$Buffer, [int]$Offset, [uint32]$Value) { [BitConverter]::GetBytes($Value).CopyTo($Buffer, $Offset) }
function Set-U64([byte[]]$Buffer, [int]$Offset, [uint64]$Value) { [BitConverter]::GetBytes($Value).CopyTo($Buffer, $Offset) }

function Set-Text([byte[]]$Buffer, [int]$Offset, [int]$Capacity, [string]$Value, [string]$Field) {
    # Same rule as canonical_text() in the kernel header.
    if ($Value -cnotmatch '^[\x21-\x7E]+$' -or $Value.Length -ge $Capacity) {
        throw "Native ELF admission field '$Field' is empty, too long or not printable ASCII: '$Value'"
    }
    [Text.Encoding]::ASCII.GetBytes($Value).CopyTo($Buffer, $Offset)
}

# Inspects one package directory and returns its record. The ELF hash is the
# one the gate computed over the bytes it analyzed.
function New-NativeElfAdmissionRecord {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string]$Name,
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $true)][string]$ReportDirectory,
        [string]$Architecture = 'amd64',
        [string]$Objdump = '',
        [string]$RepositoryRoot = (Split-Path -Parent $PSScriptRoot)
    )

    $manifestPath = Join-Path $PackageRoot 'app.json'
    if (!(Test-Path -LiteralPath $manifestPath -PathType Leaf)) { throw "Package manifest is missing: $manifestPath" }
    $manifestBytes = [IO.File]::ReadAllBytes((Get-Item -LiteralPath $manifestPath).FullName)
    $manifest = [Text.Encoding]::UTF8.GetString($manifestBytes).TrimStart([char]0xFEFF) | ConvertFrom-Json
    $entry = @($manifest.entries | Where-Object { $_.architecture -eq $Architecture })
    if ($entry.Count -ne 1) { throw "$Name manifest must have exactly one $Architecture entry." }
    $elfPath = Join-Path $PackageRoot ([string]$entry[0].path).Replace('/', '\')

    $gate = Test-NativeElfStackCompatibility -ElfPath $elfPath -ReportDirectory $ReportDirectory -Objdump $Objdump -RepositoryRoot $RepositoryRoot -Label $Name
    if ($gate.Bytes -le 0 -or $gate.Bytes -gt $script:MaxElfBytes) { throw "$Name ELF size $($gate.Bytes) is outside the admission limit." }
    $inspector = Join-Path $PSScriptRoot 'native-elf-stack-inspector.cs'
    return [pscustomobject]@{
        Name = $Name
        Directory = $Name
        PackageId = [string]$manifest.id
        Executable = [string]$entry[0].path
        ManifestBytes = $manifestBytes.Length
        ManifestSha256 = ConvertTo-HexString (Get-BytesSha256 $manifestBytes)
        ElfBytes = [int64]$gate.Bytes
        ElfSha256 = $gate.Sha256.ToLowerInvariant()
        Compatible = [bool]$gate.Passed
        Findings = $gate.Findings.Count
        ObservedGap = [int64]$gate.MaxGapObserved
        GuardBytes = [int64]$gate.GuardBytes
        MaxGapBytes = [int64]$gate.MaxGapBytes
        ExceptionFrameBytes = [int64]$gate.InterruptFrameBytes
        InspectorVersion = [GuideXOS.NativeElfStack.Inspector]::Version
        InspectorSha256 = (Get-FileHash -LiteralPath $inspector -Algorithm SHA256).Hash.ToLowerInvariant()
        Disassembler = [string]$gate.DisassemblerVersion
        Gate = $gate
    }
}

function ConvertFrom-HexString([string]$Hex) {
    if ($Hex -cnotmatch '^[0-9a-f]{64}$') { throw "Invalid SHA-256: $Hex" }
    $bytes = New-Object byte[] 32
    for ($i = 0; $i -lt 32; ++$i) { $bytes[$i] = [Convert]::ToByte($Hex.Substring($i * 2, 2), 16) }
    return ,$bytes
}

function ConvertTo-NativeElfAdmissionTable {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][object[]]$Records,
        [Parameter(Mandatory = $true)][string]$Profile
    )

    if (!$script:ProfileIds.ContainsKey($Profile)) { throw "Unknown release profile for the admission table: $Profile" }
    if ($Records.Count -eq 0 -or $Records.Count -gt $script:MaxRecords) { throw "The admission table needs 1 to $($script:MaxRecords) records." }
    $ids = @($Records | ForEach-Object { $_.PackageId })
    $directories = @($Records | ForEach-Object { $_.Directory })
    if (@($ids | Select-Object -Unique).Count -ne $ids.Count -or @($directories | Select-Object -Unique).Count -ne $directories.Count) {
        throw 'Two admission records claim the same package id or directory.'
    }

    $total = $script:HeaderBytes + $Records.Count * $script:RecordBytes
    $table = New-Object byte[] $total
    [Text.Encoding]::ASCII.GetBytes('GXNEADM1').CopyTo($table, 0)
    Set-U16 $table 8 1
    Set-U16 $table 10 $script:HeaderBytes
    Set-U16 $table 12 $script:RecordBytes
    Set-U16 $table 14 $Records.Count
    Set-U32 $table 16 $total
    Set-U32 $table 20 $script:ProfileIds[$Profile]
    $at = $script:HeaderBytes
    foreach ($r in $Records) {
        [Text.Encoding]::ASCII.GetBytes('NADR').CopyTo($table, $at)
        Set-U16 $table ($at + 4) 1
        Set-U16 $table ($at + 6) $script:PolicyVersion
        Set-U32 $table ($at + 8) $r.InspectorVersion
        Set-U32 $table ($at + 12) $(if ($r.Compatible) { 1 } else { 2 })
        Set-U32 $table ($at + 16) $r.GuardBytes
        Set-U32 $table ($at + 20) $r.MaxGapBytes
        Set-U32 $table ($at + 24) $r.ExceptionFrameBytes
        Set-U32 $table ($at + 28) $r.Findings
        Set-U64 $table ($at + 32) ([Math]::Max([int64]0, $r.ObservedGap))
        Set-U32 $table ($at + 40) $r.ElfBytes
        Set-U32 $table ($at + 44) $r.ManifestBytes
        (ConvertFrom-HexString $r.ElfSha256).CopyTo($table, $at + 48)
        (ConvertFrom-HexString $r.ManifestSha256).CopyTo($table, $at + 80)
        (ConvertFrom-HexString $r.InspectorSha256).CopyTo($table, $at + 112)
        (Get-BytesSha256 ([Text.Encoding]::UTF8.GetBytes($r.Disassembler))).CopyTo($table, $at + 144)
        Set-Text $table ($at + 176) 64 $r.Directory 'directory'
        Set-Text $table ($at + 240) 80 $r.PackageId 'id'
        Set-Text $table ($at + 320) 160 $r.Executable 'executable'
        $at += $script:RecordBytes
    }
    return ,$table
}

# Writes the include file the kernel compiles, plus .bin/.json copies for the
# build evidence, and drops the old object: make does not see a new include.
function Write-NativeElfAdmissionTable {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][object[]]$Records,
        [Parameter(Mandatory = $true)][string]$Profile,
        [Parameter(Mandatory = $true)][string]$KernelDirectory,
        [Parameter(Mandatory = $true)][string]$OutputDirectory,
        [string]$Architecture = 'amd64'
    )

    $table = ConvertTo-NativeElfAdmissionTable -Records $Records -Profile $Profile
    $kernelRoot = (Resolve-Path -LiteralPath $KernelDirectory).ProviderPath
    $generated = Join-Path $kernelRoot "build\$Architecture\generated"
    New-Item -ItemType Directory -Path $generated, $OutputDirectory -Force | Out-Null
    $outputRoot = (Resolve-Path -LiteralPath $OutputDirectory).ProviderPath

    $lines = @('// Generated by scripts/native-elf-admission.psm1; do not edit.')
    for ($i = 0; $i -lt $table.Length; $i += 16) {
        $lines += (($table[$i..($i + 15)] | ForEach-Object { '0x{0:x2},' -f $_ }) -join '')
    }
    [IO.File]::WriteAllLines((Join-Path $generated 'native_elf_admission_table.inc'), [string[]]$lines, [Text.Encoding]::ASCII)
    foreach ($extension in @('o', 'd')) {
        $stale = Join-Path $kernelRoot "build\$Architecture\obj\core\native_elf_admission_table.$extension"
        if (Test-Path -LiteralPath $stale) { Remove-Item -LiteralPath $stale -Force }
    }

    $tablePath = Join-Path $outputRoot 'native-elf-admission.bin'
    [IO.File]::WriteAllBytes($tablePath, $table)
    $sha = ConvertTo-HexString (Get-BytesSha256 $table)
    [pscustomobject]@{ profile = $Profile; tableSha256 = $sha; tableBytes = $table.Length
        records = @($Records | Select-Object -Property * -ExcludeProperty Gate) } |
        ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $outputRoot 'native-elf-admission.json') -Encoding UTF8
    return [pscustomobject]@{ Path = $tablePath; Sha256 = $sha; Bytes = $table.Length }
}

# The linked kernel must contain this table exactly once, and no other.
function Assert-NativeElfAdmissionTableEmbedded {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string]$KernelPath,
        [Parameter(Mandatory = $true)][string]$TablePath
    )

    $latin1 = [Text.Encoding]::GetEncoding(28591)
    $kernel = $latin1.GetString([IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $KernelPath).ProviderPath))
    $table = $latin1.GetString([IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $TablePath).ProviderPath))
    # Magic plus version/header/record sizes; the bare magic also appears as
    # the string constant the kernel compares against.
    $prefix = $table.Substring(0, 14)
    $first = $kernel.IndexOf($prefix, [StringComparison]::Ordinal)
    if ($first -lt 0) { throw "No Native ELF admission table is linked into $KernelPath" }
    if ($kernel.IndexOf($prefix, $first + 1, [StringComparison]::Ordinal) -ge 0) { throw "More than one Native ELF admission table is linked into $KernelPath" }
    if ([string]::CompareOrdinal($kernel, $first, $table, 0, $table.Length) -ne 0) {
        throw "The Native ELF admission table linked into $KernelPath is not the one generated for this build ($TablePath)."
    }
}

# Staged package files must be the ones the record was made from.
function Assert-NativeElfAdmissionRecordMatches {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)]$Record,
        [Parameter(Mandatory = $true)][string]$ElfPath,
        [Parameter(Mandatory = $true)][string]$ManifestPath
    )

    foreach ($pair in @(@('ELF', $ElfPath, $Record.ElfSha256), @('manifest', $ManifestPath, $Record.ManifestSha256))) {
        $actual = (Get-FileHash -LiteralPath $pair[1] -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($actual -ne $pair[2]) { throw "$($Record.Name) $($pair[0]) $actual is not the one in the kernel's admission record ($($pair[2]))." }
    }
}

Export-ModuleMember -Function New-NativeElfAdmissionRecord, ConvertTo-NativeElfAdmissionTable, Write-NativeElfAdmissionTable,
    Assert-NativeElfAdmissionTableEmbedded, Assert-NativeElfAdmissionRecordMatches
