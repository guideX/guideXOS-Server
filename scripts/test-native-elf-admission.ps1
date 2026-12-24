param(
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory,
    # PacMan build output pinned by the public-preview policy. The committed
    # Apps/PacMan ELF is used when it is not given.
    [string]$PinnedPacManElf = '',
    [switch]$NoMutations
)

# CPU7D5: Native ELF runtime admission.
#  1. table writer and build checks (native-elf-admission.psm1);
#  2. tests/native_elf_admission_test.cpp: native_elf_admission.h and the
#     production loader functions, copied verbatim from
#     native_elf_baremetal.cpp, over a fake VFS;
#  3. wiring checks for the parts that need a kernel (run_package, build.ps1);
#  4. mutations of the header and loader, each of which must fail a check.

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputPath = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null
$compiler = (Get-Command g++ -ErrorAction Stop).Source
Import-Module (Join-Path $PSScriptRoot 'native-elf-admission.psm1') -Force

$script:checks = 0; $script:failures = 0
function Check([bool]$Ok, [string]$What) { ++$script:checks; if (!$Ok) { ++$script:failures; Write-Output "FAIL $What" } }
function Check-Throws([scriptblock]$Block, [string]$Pattern, [string]$What) {
    $message = ''
    try { & $Block | Out-Null } catch { $message = $_.Exception.Message }
    Check ($message -match $Pattern) "$What (got: '$message')"
}
function Read-Text([string]$Relative) { return ([IO.File]::ReadAllText((Join-Path $repoRoot $Relative))) -replace "`r`n", "`n" }

# 1. Records for the real packages.
$pacmanRoot = Join-Path $outputPath 'packages\PacMan'
New-Item -ItemType Directory -Path (Join-Path $pacmanRoot 'bin\amd64') -Force | Out-Null
Copy-Item (Join-Path $repoRoot 'Apps\PacMan\app.json') $pacmanRoot -Force
$pacmanSource = if ($PinnedPacManElf) { $PinnedPacManElf } else { Join-Path $repoRoot 'Apps\PacMan\bin\amd64\pacman.elf' }
$pacmanElf = Join-Path $pacmanRoot 'bin\amd64\pacman.elf'
Copy-Item $pacmanSource $pacmanElf -Force
$studioRoot = Join-Path $repoRoot 'Apps\DeveloperStudio'
# The slow steps are independent: inspect both packages and compile the test
# main (which mutations reuse) at the same time.
$testObject = Join-Path $outputPath 'native_elf_admission_test.o'
$modulePath = Join-Path $PSScriptRoot 'native-elf-admission.psm1'
$inspect = { param($Module, $Name, $Root, $Reports) Import-Module $Module; New-NativeElfAdmissionRecord -Name $Name -PackageRoot $Root -ReportDirectory $Reports | Select-Object -Property * -ExcludeProperty Gate }
$studioJob = Start-Job $inspect -ArgumentList $modulePath, 'DeveloperStudio', $studioRoot, (Join-Path $outputPath 'gate-studio')
$compileJob = Start-Job { param($Cxx, $Root, $Object) & $Cxx -std=c++14 -O0 -Wall -Wextra -iquote $Root -c (Join-Path $Root 'tests\native_elf_admission_test.cpp') -o $Object 2>&1 | ForEach-Object { "$_" }; if ($LASTEXITCODE -ne 0) { throw 'native_elf_admission_test.cpp failed to compile' } } -ArgumentList $compiler, $repoRoot, $testObject
$pacman = New-NativeElfAdmissionRecord -Name PacMan -PackageRoot $pacmanRoot -ReportDirectory (Join-Path $outputPath 'gate')
$studio = $studioJob | Receive-Job -Wait -AutoRemoveJob
$compileJob | Receive-Job -Wait -AutoRemoveJob
Check ($pacman.Compatible -and $pacman.Findings -eq 0) 'PacMan record is compatible'
Check (!$studio.Compatible -and $studio.ObservedGap -eq 86912 -and $studio.Findings -gt 0) 'DeveloperStudio record is incompatible with an 86,912-byte gap'
$kernelDir = Join-Path $outputPath 'kernel'
New-Item -ItemType Directory -Path (Join-Path $kernelDir 'build\amd64\obj\core') -Force | Out-Null
$staleObject = Join-Path $kernelDir 'build\amd64\obj\core\native_elf_admission_table.o'
Set-Content $staleObject 'stale'
$table = Write-NativeElfAdmissionTable -Records @($pacman, $studio) -Profile Development -KernelDirectory $kernelDir -OutputDirectory (Join-Path $outputPath 'table')
$tableBytes = [IO.File]::ReadAllBytes($table.Path)
Check ($tableBytes.Length -eq 64 + 2 * 512) 'table size'
Check (!(Test-Path $staleObject)) 'writing a table drops the stale kernel object'

# The generated include compiles to exactly the .bin, and to the empty table without it.
$dump = Join-Path $outputPath 'dump.cpp'
Set-Content $dump '#include <cstdio>
#include "kernel/core/include/kernel/native_elf_admission.h"
int main(int, char** v) { FILE* f = std::fopen(v[1], "wb"); std::fwrite(kernel::native_elf::g_admissionTable, 1, kernel::native_elf::g_admissionTableBytes, f); std::fclose(f); }'
foreach ($mode in @('generated', 'empty')) {
    $include = Join-Path $kernelDir $(if ($mode -eq 'generated') { 'build\amd64\generated' } else { 'none' })
    $exe = Join-Path $outputPath "dump-$mode.exe"
    & $compiler -std=c++14 -Wall -Wextra -Werror -iquote $repoRoot -I (Join-Path $repoRoot 'kernel\core') -I $include $dump (Join-Path $repoRoot 'kernel\core\native_elf_admission_table.cpp') -o $exe
    if ($LASTEXITCODE -ne 0) { throw 'admission table translation unit failed to compile' }
    & $exe (Join-Path $outputPath "dump-$mode.bin")
}
Check ((Get-FileHash (Join-Path $outputPath 'dump-generated.bin')).Hash -eq $table.Sha256) 'the compiled table equals the generated table'
$empty = [IO.File]::ReadAllBytes((Join-Path $outputPath 'dump-empty.bin'))
Check ($empty.Length -eq 64 -and $empty[14] -eq 0 -and $empty[20] -eq 0) 'a kernel built without a table has no records'

# Embedded-table check.
Assert-NativeElfAdmissionTableEmbedded -KernelPath (Join-Path $outputPath 'dump-generated.exe') -TablePath $table.Path
Check $true 'embedded table accepted'
Check-Throws { Assert-NativeElfAdmissionTableEmbedded -KernelPath (Join-Path $outputPath 'dump-empty.exe') -TablePath $table.Path } 'not the one generated' 'kernel with the empty table'
Check-Throws { Assert-NativeElfAdmissionTableEmbedded -KernelPath $dump -TablePath $table.Path } 'No Native ELF admission table' 'kernel without a table'
$twice = Join-Path $outputPath 'twice.bin'; [IO.File]::WriteAllBytes($twice, [byte[]]($tableBytes + $tableBytes))
Check-Throws { Assert-NativeElfAdmissionTableEmbedded -KernelPath $twice -TablePath $table.Path } 'More than one' 'kernel with two tables'
$other = [byte[]]$tableBytes.Clone(); $other[64 + 50] = $other[64 + 50] -bxor 1
$otherPath = Join-Path $outputPath 'other.bin'; [IO.File]::WriteAllBytes($otherPath, $other)
Check-Throws { Assert-NativeElfAdmissionTableEmbedded -KernelPath $otherPath -TablePath $table.Path } 'not the one generated' 'kernel with another table'

# Staged bytes, and refusals to build a table.
Assert-NativeElfAdmissionRecordMatches -Record $pacman -ElfPath $pacmanElf -ManifestPath (Join-Path $pacmanRoot 'app.json')
$changed = Join-Path $outputPath 'changed.elf'; $b = [IO.File]::ReadAllBytes($pacmanElf); $b[5000] = $b[5000] -bxor 1; [IO.File]::WriteAllBytes($changed, $b)
Check-Throws { Assert-NativeElfAdmissionRecordMatches -Record $pacman -ElfPath $changed -ManifestPath (Join-Path $pacmanRoot 'app.json') } 'PacMan ELF .* is not the one' 'staged ELF changed after inspection'
Check-Throws { Assert-NativeElfAdmissionRecordMatches -Record $pacman -ElfPath $pacmanElf -ManifestPath (Join-Path $studioRoot 'app.json') } 'PacMan manifest .* is not the one' 'staged manifest changed after inspection'
Check-Throws { New-NativeElfAdmissionRecord -Name PacMan -PackageRoot $pacmanRoot -ReportDirectory $outputPath -Objdump (Join-Path $outputPath 'missing-objdump.exe') } 'objdump' 'missing disassembler'
Check-Throws { New-NativeElfAdmissionRecord -Name PacMan -PackageRoot (Join-Path $outputPath 'nowhere') -ReportDirectory $outputPath } 'manifest is missing' 'missing package'
Check-Throws { ConvertTo-NativeElfAdmissionTable -Records @($pacman, $pacman) -Profile Development } 'same package id' 'duplicate records'
Check-Throws { ConvertTo-NativeElfAdmissionTable -Records @($pacman) -Profile Nope } 'Unknown release profile' 'unknown profile'
$long = $pacman.PSObject.Copy(); $long.PackageId = 'x' * 80
Check-Throws { ConvertTo-NativeElfAdmissionTable -Records @($long) -Profile Development } "field 'id'" 'id too long for the record'

# Versions and policy agree between the script, the inspector and the kernel.
$header = Read-Text 'kernel\core\include\kernel\native_elf_admission.h'
Check ($header -match "constexpr uint32_t kInspectorVersion = $([GuideXOS.NativeElfStack.Inspector]::Version)u;") 'inspector version agrees with the kernel'
$loader = Read-Text 'kernel\core\native_elf_baremetal.cpp'
Check ($loader.Contains("policy.exceptionFrameBytes = $($pacman.ExceptionFrameBytes)u;")) 'exception frame allowance agrees with the kernel'
Check ($pacman.GuardBytes -eq 16384 -and $pacman.MaxGapBytes -eq 15360) 'the test harness policy equals the header policy'

# 2. Hosted test over the production loader text.
function Get-Slice([string]$Text, [string]$From, [string]$To) {
    if ([regex]::Matches($Text, [regex]::Escape($From)).Count -ne 1) { throw "extract anchor is not unique: $From" }
    $start = $Text.IndexOf($From); $end = $Text.IndexOf($To, $start)
    if ($end -lt 0) { throw "extract end is missing: $To" }
    return $Text.Substring($start, $end - $start)
}
function Invoke-AdmissionTest([string]$HeaderText, [string]$LoaderText, [string]$Tag) {
    $dir = Join-Path $outputPath $Tag
    $headerDir = Join-Path $dir 'kernel\core\include\kernel'
    New-Item -ItemType Directory -Path $headerDir -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $headerDir 'native_elf_admission.h'), $HeaderText)
    $extract = (Get-Slice $LoaderText "struct Elf64Header {" "#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)") +
        (Get-Slice $LoaderText "#if !defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)`n// CPU7D5: one bounded read" "static Runtime* runtime_from(")
    $extract = ($extract -replace '\bnew uint8_t\[', 'new (ArenaTag()) uint8_t[') -replace 'delete\[\] ([\w>.-]+);', 'ARENA_FREE($1);'
    [IO.File]::WriteAllText((Join-Path $dir 'admission_loader_extract.inc'), $extract)
    $exe = Join-Path $dir 'native_elf_admission_test.exe'
    $cc = @(& $compiler -std=c++14 -O1 -Wall -Wextra -Wno-unused-function -iquote $dir -iquote $repoRoot (Join-Path $repoRoot 'tests\native_elf_admission_loader.cpp') $testObject -o $exe 2>&1 | ForEach-Object { "$_" })
    if ($LASTEXITCODE -ne 0) { return [pscustomobject]@{ Compiled = $false; Exit = -1; Output = $cc } }
    $out = @(& $exe $pacmanElf (Join-Path $pacmanRoot 'app.json') (Join-Path $studioRoot 'bin\amd64\developerstudio.elf') (Join-Path $studioRoot 'app.json') $table.Path 2>&1 | ForEach-Object { "$_" })
    return [pscustomobject]@{ Compiled = $true; Exit = $LASTEXITCODE; Output = $out }
}
$run = Invoke-AdmissionTest $header $loader 'production'
$run.Output | Select-Object -Last 25 | ForEach-Object { Write-Output $_ }
Check ($run.Compiled -and $run.Exit -eq 0) 'production admission test'
if (!$run.Compiled -or $run.Exit -ne 0) { throw 'the production admission code fails its test; mutations were not run' }

# 3. Wiring.
$runPackage = Get-Slice $loader 'static bool run_package(Package* package) {' "`n}`n"
$loadAt = $runPackage.IndexOf('if (!load_image(&runtime))'); $stackAt = $runPackage.IndexOf('if (!acquire_runtime_stack(&runtime))')
$gateAt = $runPackage.IndexOf('|| !runtime.admitted)'); $enterAt = $runPackage.IndexOf('gxos_native_call_on_stack(runtime.entry')
Check ($loadAt -ge 0 -and $loadAt -lt $stackAt -and $stackAt -lt $gateAt -and $gateAt -lt $enterAt) 'run_package: load, guarded stack, admitted check, entry'
$loadImage = Get-Slice $loader 'static bool load_image(Runtime* runtime) {' "`n}`n"
Check ($loadImage.IndexOf('admit_executable(runtime)') -ge 0 -and $loadImage.IndexOf('admit_executable(runtime)') -lt $loadImage.IndexOf('read_executable_at(')) 'load_image admits before it reads'
Check ($loadImage -notmatch 'vfs::') 'load_image never touches the file system'
# The opt-in CPU7D3/CPU7D4 stack diagnostics also use this trampoline, but only
# with entry points linked into the kernel; they never load an ELF.
$diagnostics = Get-Slice $loader '#if defined(GXOS_ENABLE_RUNTIME_STACK_DIAGNOSTIC) && defined(__x86_64__)' "`nbool launch("
Check ($diagnostics -notmatch 'load_image|vfs::|runtime[.>-]+image') 'the stack diagnostics load no ELF'
Check ([regex]::Matches($loader.Replace($diagnostics, ''), 'gxos_native_call_on_stack\(runtime').Count -eq 1) 'one call site enters a loaded ELF'
Check ([regex]::Matches($loader, '(?<!bool )\bload_image\(').Count -eq 1 -and [regex]::Matches($loader, '(?<!bool )\brun_package\(').Count -eq 1) 'one route from launch to entry'
Check ($loader -notmatch '\bread_at\(') 'no path-based ELF read is left'
$build = Read-Text 'build.ps1'
$tableAt = $build.IndexOf('$AdmissionTable = Write-NativeElfAdmissionTable'); $makeAt = $build.IndexOf('$makeResult = Invoke-GxosNativeBuildCommand')
$embedAt = $build.IndexOf('Assert-NativeElfAdmissionTableEmbedded'); $stageAt = $build.IndexOf('Assert-NativeElfAdmissionRecordMatches')
Check ($tableAt -gt $build.IndexOf("`nBuild-PacmanPackage`n") -and $tableAt -lt $makeAt -and $makeAt -lt $embedAt -and $embedAt -lt $stageAt) 'build.ps1: table, kernel, embedded check, staged check'
Check ($build -notmatch '(?i)skip.{0,12}admission') 'build.ps1 has no switch that skips admission'

# 4. Mutations.
if (!$NoMutations) {
    $mutations = @(
        @('header', 'elf-hash-ignored', "        !bytes_equal(digest, record.elfSha256, 32u)) return", '        false) return'),
        @('header', 'hash-failure-ignored', '!sha256(elf, elfBytes, digest) ||', '(sha256(elf, elfBytes, digest), false) ||'),
        @('header', 'hash-compare-short', 'bytes_equal(digest, record.elfSha256, 32u)', 'bytes_equal(digest, record.elfSha256, 0u)'),
        @('header', 'manifest-hash-ignored', '!bytes_equal(claim.manifestSha256, out->manifestSha256, 32u)', 'false'),
        @('header', 'manifest-size-ignored', 'claim.manifestBytes != out->manifestBytes ||', ''),
        @('header', 'incompatible-admitted', 'if (out->result != kResultCompatible) return Decision::StackIncompatible;', ''),
        @('header', 'inspector-version-ignored', 'if (out->inspectorVersion != kInspectorVersion) return Decision::InspectorVersionUnsupported;', ''),
        @('header', 'record-version-ignored', 'if (out->recordVersion != kRecordVersion) return Decision::RecordVersionUnsupported;', ''),
        @('header', 'policy-version-ignored', 'out->policyVersion != kPolicyVersion ||', ''),
        @('header', 'limit-ignored', "        out->maxGapBytes != policy.maxGapBytes ||`n", ''),
        @('header', 'guard-size-ignored', 'out->guardBytes != policy.guardBytes ||', ''),
        @('header', 'frame-allowance-ignored', 'out->exceptionFrameBytes != policy.exceptionFrameBytes)', 'false)'),
        @('header', 'executable-path-ignored', 'if (id && directory && text_same(record.executable, claim.executable))', 'if (id && directory)'),
        @('header', 'id-only-match', 'if (id && directory && text_same', 'if (id && text_same'),
        @('header', 'directory-only-match', 'if (id && directory && text_same', 'if (directory && text_same'),
        @('header', 'prefix-match', "    return *a == *b;`n", "    return !*a || !*b;`n"),
        @('header', 'duplicates-allowed', 'if (text_same(a.id, b.id) || text_same(a.directory, b.directory)) return false;', ''),
        @('header', 'record-shape-unchecked', 'if (!record_well_formed(current)) return false;', ''),
        @('header', 'total-size-unchecked', 'read_u32(table + 16) != tableBytes ||', ''),
        @('header', 'truncation-unchecked', ' tableBytes != kHeaderBytes + count * kRecordBytes ||', ''),
        @('header', 'record-limit-unchecked', ' count > kMaxRecords ||', ''),
        @('header', 'result-not-cross-checked', 'return record.findings == 0 && record.observedGap < record.maxGapBytes;', 'return true;'),
        @('header', 'gap-truncated', 'record.observedGap = read_u64(p + 32);', 'record.observedGap = read_u32(p + 32);'),
        @('header', 'text-tail-unchecked', 'return all_zero(field + length, capacity - length);', 'return true;'),
        @('header', 'profile-ignored', 'return Decision::ProfileMismatch;', '{}'),
        # Both layers at once: load_image ignores the refusal and the reader ignores the missing admission.
        @('loader', 'admission-skipped', '    if (!admit_executable(runtime)) {', '    if (!admit_executable(runtime) && !runtime) {',
            '    return runtime->admitted && admission::copy_from_snapshot(', '    return admission::copy_from_snapshot('),
        @('loader', 'admitted-before-hash', "    uint8_t digest[32] = {};`n    decision", "    runtime->admitted = true;`n    uint8_t digest[32] = {};`n    decision"),
        @('loader', 'second-read-after-hash', '    runtime->admitted = true;', "    runtime->admitted = true; (void)read_executable_snapshot(runtime, record.elfBytes);"),
        @('loader', 'short-read-accepted', '    if (!snapshot || total != expectedBytes) {', '    if (!snapshot) {'),
        @('loader', 'discovery-size-ignored', '    if (package->executableBytes != record.elfBytes) {', '    if (package->executableBytes == 0) {'),
        @('loader', 'open-size-ignored', '    if (vfs::file_size(handle) != static_cast<int64_t>(expectedBytes)) {', '    if (vfs::file_size(handle) < 0) {'),
        @('loader', 'refusal-not-logged', '    serial::puts("[CPU7D5] admission decision=REFUSE package=");', '')
    )
    # Independent compile-and-run jobs, four at a time.
    $jobs = @()
    foreach ($m in $mutations) {
        $text = if ($m[0] -eq 'header') { $header } else { $loader }
        $count = [regex]::Matches($text, [regex]::Escape($m[2])).Count
        if ($count -ne 1) { throw "Mutation $($m[1]) anchor matched $count times" }
        $mutated = $text.Replace($m[2], $m[3])
        if ($m.Count -gt 4) {
            if ([regex]::Matches($mutated, [regex]::Escape($m[4])).Count -ne 1) { throw "Mutation $($m[1]) second anchor is not unique" }
            $mutated = $mutated.Replace($m[4], $m[5])
        }
        $jobs += [pscustomobject]@{ Name = $m[1]; Header = $(if ($m[0] -eq 'header') { $mutated } else { $header }); Loader = $(if ($m[0] -eq 'loader') { $mutated } else { $loader }) }
    }
    $functions = "function Get-Slice {${function:Get-Slice}}`nfunction Invoke-AdmissionTest {${function:Invoke-AdmissionTest}}"
    $results = @($jobs | ForEach-Object -ThrottleLimit 4 -Parallel {
        . ([scriptblock]::Create($using:functions))
        $outputPath = $using:outputPath; $repoRoot = $using:repoRoot; $compiler = $using:compiler
        $pacmanElf = $using:pacmanElf; $pacmanRoot = $using:pacmanRoot; $studioRoot = $using:studioRoot; $table = $using:table; $testObject = $using:testObject
        $r = Invoke-AdmissionTest $_.Header $_.Loader "mut-$($_.Name)"
        $fails = @($r.Output | Where-Object { $_ -match '^FAIL' })
        [pscustomobject]@{ Mutation = $_.Name; Compiled = $r.Compiled; Rejected = ($r.Compiled -and $r.Exit -eq 1 -and $fails.Count -gt 0); FailLines = $fails.Count; First = ($fails | Select-Object -First 1) }
    })
    foreach ($r in $results) { Write-Output ("mutation {0,-28} rejected={1} fail-lines={2}" -f $r.Mutation, $r.Rejected, $r.FailLines) }
    $results | ConvertTo-Json | Set-Content (Join-Path $outputPath 'mutations.json')
    $rejected = @($results | Where-Object Rejected).Count
    Write-Output "mutations: $rejected/$($mutations.Count) rejected compile-errors=$(@($results | Where-Object { !$_.Compiled }).Count)"
    Check ($rejected -eq $mutations.Count) 'every mutation is rejected by a behavioural check'
}
Write-Output "native-elf-admission: checks=$script:checks failures=$script:failures"
if ($script:failures -ne 0) { throw 'Native ELF admission tests failed' }
Write-Output 'native-elf-admission: PASS'
