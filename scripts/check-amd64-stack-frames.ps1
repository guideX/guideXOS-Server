param(
    # Linked AMD64 kernel (kernel.pe or kernel.elf) to disassemble.
    [Parameter(Mandatory = $true)]
    [string]$Kernel,
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory
)

# CPU7D2 emitted-code gate for kernel stack guard pages.
#
# The AMD64 kernel is built with -mno-stack-arg-probe, so a function moves RSP
# by its whole frame before touching it. A guard of G bytes catches every
# overflow only if no single RSP descent is G bytes or more. This scans every
# instruction that lowers RSP:
#   sub $imm,%rsp            static frame
#   add $-imm,%rsp           the same, as an add of a negative immediate
#   lea -imm(%rsp),%rsp      the same, as an lea
#   sub %reg,%rsp / and      dynamic (alloca-like) or re-alignment
# and fails if the largest static descent reaches guard_pages::kMaxStackStepBytes
# or if any dynamic descent exists (it could not be bounded).

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$header = Get-Content -Raw (Join-Path $repoRoot 'kernel\core\include\kernel\amd64_kernel_guard_pages.h')
$guardPages = [int]([regex]::Match($header, 'constexpr uint64_t kGuardPages = (\d+);').Groups[1].Value)
$slack = [int]([regex]::Match($header, 'kMaxStackStepBytes = kGuardBytes - (\d+)u;').Groups[1].Value)
if ($guardPages -le 0 -or $slack -le 0) { throw 'Could not read kGuardPages / kMaxStackStepBytes from the header' }
$guardBytes = $guardPages * 4096
$limit = $guardBytes - $slack

$objdump = (Get-Command objdump -ErrorAction Stop).Source
$dis = Join-Path $outputPath 'kernel.dis'
& $objdump -d --no-show-raw-insn $Kernel > $dis
if ($LASTEXITCODE -ne 0) { throw "objdump failed ($LASTEXITCODE)" }

$fn = ''
$static = New-Object System.Collections.Generic.List[object]
$dynamic = New-Object System.Collections.Generic.List[object]
foreach ($line in [IO.File]::ReadLines($dis)) {
    if ($line -match '^[0-9a-f]+ <(.+)>:$') { $fn = $Matches[1]; continue }
    if ($line -notmatch '%rsp\s*$') { continue }
    $bytes = $null
    if ($line -match '\ssub\s+\$0x([0-9a-f]+),%rsp\s*$') {
        $v = [Convert]::ToUInt64($Matches[1], 16)
        if ($v -lt [uint64]2147483648) { $bytes = $v }   # else: sub of a negative = add
    } elseif ($line -match '\sadd\s+\$0x([0-9a-f]+),%rsp\s*$') {
        $v = [Convert]::ToUInt64($Matches[1], 16)
        if ($v -ge [uint64]'18446744071562067968') { $bytes = [uint64]::MaxValue - $v + 1 }  # 0xFFFFFFFF80000000
    } elseif ($line -match '\slea\s+-0x([0-9a-f]+)\(%rsp\),%rsp\s*$') {
        $bytes = [Convert]::ToUInt64($Matches[1], 16)
    } elseif ($line -match '\ssub\s+%[a-z0-9]+,%rsp\s*$') {
        $dynamic.Add([pscustomobject]@{ Function = $fn; Line = $line.Trim() })
    }
    if ($null -ne $bytes) { $static.Add([pscustomobject]@{ Bytes = [uint64]$bytes; Function = $fn }) }
}

$top = @($static | Sort-Object Bytes -Descending | Select-Object -First 15)
$max = if ($top.Count) { $top[0].Bytes } else { 0 }
$over4k = @($static | Where-Object { $_.Bytes -gt 4096 }).Count
$report = @()
$report += "kernel=$Kernel"
$report += "guard-bytes=$guardBytes max-step-limit=$limit"
$report += "rsp-descents=$($static.Count) over-4KiB=$over4k max=$max dynamic=$($dynamic.Count)"
foreach ($t in $top) { $report += ("  {0,6} {1}" -f $t.Bytes, $t.Function) }
foreach ($d in $dynamic) { $report += "  dynamic $($d.Function): $($d.Line)" }
$ok = ($max -lt $limit) -and ($dynamic.Count -eq 0) -and ($static.Count -gt 0)
$report += "result=$(if ($ok) { 'PASS' } else { 'FAIL' })"
$report | Set-Content (Join-Path $outputPath 'stack-frames.txt')
$report | ForEach-Object { Write-Output $_ }
if (-not $ok) { throw "Stack-frame gate failed: max=$max limit=$limit dynamic=$($dynamic.Count)" }
