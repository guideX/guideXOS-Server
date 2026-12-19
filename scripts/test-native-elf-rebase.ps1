param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    # Extra Native ELF files to include (for example the pinned public-preview
    # PacMan build output). Every committed Apps/*.elf is always included.
    [string[]]$ElfPath = @(),
    [switch]$NoMutations
)

# CPU7D4: Native ELF static rebase (kernel/core/include/kernel/native_elf_rebase.h).
#  1. tests/native_elf_rebase_test.cpp: synthetic cascades, delta invariance
#     and exact rewrites on every Native ELF, legacy comparison;
#  2. cross-check: the rewritten code fields of each ELF equal the windows of
#     the build-time stack gate's loader model (native-elf-stack-inspector.cs);
#  3. known-bad copies of the rebase header, each of which must fail a check.

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null

$compiler = (Get-Command g++ -ErrorAction Stop).Source
$header = Join-Path $repoRoot 'kernel\core\include\kernel\native_elf_rebase.h'
$testSource = Join-Path $repoRoot 'tests\native_elf_rebase_test.cpp'
# pwsh -File passes a comma list as one string.
$ElfPath = @($ElfPath | ForEach-Object { $_ -split ',' } | Where-Object { ![string]::IsNullOrWhiteSpace($_) })

Push-Location $repoRoot
try { $committed = @(git ls-files 'Apps/*.elf' | ForEach-Object { Join-Path $repoRoot $_ }) } finally { Pop-Location }
if ($committed.Count -eq 0) { throw 'no committed Native ELF files found' }
$elves = @($committed) + @($ElfPath | ForEach-Object { [System.IO.Path]::GetFullPath($_) })

function Invoke-RebaseTest([string]$includeRoot, [string]$tag, [string[]]$elfArgs) {
    $exe = Join-Path $outputPath "native_elf_rebase_test$tag.exe"
    $cc = @(& $compiler -std=c++14 -O2 -Wall -Wextra -Werror -I $includeRoot -I $repoRoot $testSource -o $exe 2>&1 | ForEach-Object { "$_" })
    if ($LASTEXITCODE -ne 0) { return [pscustomobject]@{ Exit = -1; Output = @('compile failed') + $cc; Compiled = $false } }
    $out = @(& $exe @elfArgs 2>&1 | ForEach-Object { "$_" })
    return [pscustomobject]@{ Exit = $LASTEXITCODE; Output = $out; Compiled = $true }
}

# 1. Production header over every ELF.
$elfArgs = @()
$dumps = @{}
$i = 0
foreach ($elf in $elves) {
    $dump = Join-Path $outputPath ("fields-{0:d2}.txt" -f $i)
    $dumps[$elf] = $dump
    $elfArgs += @('--elf', $elf, '--dump', $dump)
    ++$i
}
$run = Invoke-RebaseTest $repoRoot '' $elfArgs
$run.Output | ForEach-Object { Write-Output $_ }
$run.Output | Set-Content (Join-Path $outputPath 'production.txt')
if (-not $run.Compiled -or $run.Exit -ne 0) { throw "Native ELF rebase test failed (exit $($run.Exit))" }

# 2. Kernel rebase vs. the stack gate's model, field by field.
Import-Module (Join-Path $PSScriptRoot 'native-elf-stack-gate.psm1') -Force
Import-NativeElfStackInspector
$policy = Get-NativeElfStackPolicy -RepositoryRoot $repoRoot
$objdump = Resolve-NativeElfObjdump
$crossLines = @()
foreach ($elf in $elves) {
    $kernelFields = @(Get-Content -LiteralPath $dumps[$elf] | Where-Object { $_ } | Sort-Object)
    $result = [GuideXOS.NativeElfStack.Inspector]::Inspect($elf, $objdump, $outputPath, $policy)
    $modelFields = @($result.Windows | ForEach-Object { '{0:x} {1} {2}' -f $_.VAddr, $_.Length, $_.Pass } | Sort-Object)
    $diff = @(Compare-Object $kernelFields $modelFields)
    $line = "cross-check {0} kernel-fields={1} gate-windows={2} differences={3}" -f [IO.Path]::GetFileName($elf), $kernelFields.Count, $modelFields.Count, $diff.Count
    Write-Output $line
    $crossLines += $line
    if ($kernelFields.Count -eq 0 -or $diff.Count -ne 0) {
        $diff | Select-Object -First 10 | ForEach-Object { Write-Output "  $($_.SideIndicator) $($_.InputObject)" }
        throw "kernel rebase and stack-gate loader model disagree for $elf"
    }
}
$crossLines | Set-Content (Join-Path $outputPath 'cross-check.txt')

# 3. Mutations of the rebase header (one find/replace each; the anchor must match once).
if (-not $NoMutations) {
    $original = ([IO.File]::ReadAllText($header)) -replace "`r`n", "`n"
    $mutations = [ordered]@{
        'movabs-rescans-rewritten' = @('        if (any_marked(rewritten, executableStart, offset, offset + 10u)) { ++s.skippedRewritten; continue; }', '')
        'disp32-rescans-rewritten' = @('        if (any_marked(rewritten, executableStart, offset, displacementOffset + 4u)) { ++s.skippedRewritten; continue; }', '')
        'movabs-not-marked' = @('        mark(rewritten, executableStart, offset + 2u, offset + 10u);', '')
        'disp32-not-marked' = @('        mark(rewritten, executableStart, displacementOffset, displacementOffset + 4u);', '')
        'disp32-overflow-not-refused' = @('        if (value + delta > 0xFFFFFFFFull) { ++s.refused; continue; }', '')
        'movabs-includes-maximum' = @("        const uint64_t value = read_u64(image + offset + 2u);`n        if (value < minimum || value >= maximum) continue;", "        const uint64_t value = read_u64(image + offset + 2u);`n        if (value < minimum || value > maximum) continue;")
        'disp32-no-lower-bound' = @("        const uint64_t value = read_u32(image + displacementOffset);`n        if (value < minimum || value >= maximum) continue;", "        const uint64_t value = read_u32(image + displacementOffset);`n        if (value >= maximum) continue;")
        'sib-base-not-checked' = @("(bytes[cursor + 1u] & 0x07u) != 0x05u", "(bytes[cursor + 1u] & 0x07u) > 0x05u")
        'writable-words-skipped' = @('    if (r.writableMaximum > r.writableMinimum) {', '    if (false) {')
        'readonly-words-skipped' = @('    if (r.readOnlyMaximum > r.readOnlyMinimum) {', '    if (false) {')
        'movabs-wrong-field' = @('        write_u64(image + offset + 2u, value + delta);', '        write_u64(image + offset + 1u, value + delta);')
    }
    $mutationResults = @()
    $pin = @('--elf', $elves[0])
    foreach ($name in $mutations.Keys) {
        $text = $original
        $find = $mutations[$name][0]; $replace = $mutations[$name][1]
        $count = ([regex]::Matches($text, [regex]::Escape($find))).Count
        if ($count -ne 1) { throw "Mutation $name anchor matched $count times" }
        $text = $text.Replace($find, $replace)
        $mutRoot = Join-Path $outputPath "mut-$name"
        $mutDir = Join-Path $mutRoot 'kernel\core\include\kernel'
        New-Item -ItemType Directory -Path $mutDir -Force | Out-Null
        [IO.File]::WriteAllText((Join-Path $mutDir 'native_elf_rebase.h'), $text)
        $m = Invoke-RebaseTest $mutRoot "-$name" $pin
        $failLines = @($m.Output | Where-Object { "$_" -match '^FAIL' }).Count
        $rejected = (-not $m.Compiled) -or ($m.Exit -ne 0)
        $how = if (-not $m.Compiled) { 'compile-error' } elseif ($failLines -gt 0) { "fail-lines=$failLines" } else { "exit=$($m.Exit)" }
        $mutationResults += [pscustomobject]@{ Mutation = $name; Rejected = $rejected; Detail = $how }
        Write-Output ("mutation {0,-30} rejected={1} {2}" -f $name, $rejected, $how)
    }
    $survivors = @($mutationResults | Where-Object { -not $_.Rejected })
    $compileOnly = @($mutationResults | Where-Object { $_.Detail -eq 'compile-error' })
    Write-Output "mutations: $($mutationResults.Count - $survivors.Count)/$($mutationResults.Count) rejected compile-errors=$($compileOnly.Count)"
    $mutationResults | ConvertTo-Json | Set-Content (Join-Path $outputPath 'mutations.json')
    if ($survivors.Count -ne 0) { throw "Surviving mutations: $(($survivors | ForEach-Object Mutation) -join ', ')" }
    if ($compileOnly.Count -ne 0) { throw "Mutations rejected only by compile error: $(($compileOnly | ForEach-Object Mutation) -join ', ')" }
}
Write-Output 'native-elf-rebase: PASS'
