param(
    [Parameter(Mandatory = $true)]
    [string]$EvidenceDirectory
)

$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $false
$Root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $Root
$Evidence = [System.IO.Path]::GetFullPath($EvidenceDirectory)
if (Test-Path -LiteralPath $Evidence) {
    throw "Refusing to overwrite JS130 freestanding evidence: $Evidence"
}
New-Item -ItemType Directory -Path $Evidence | Out-Null
$ObjectDir = Join-Path $Evidence "objects"
New-Item -ItemType Directory -Path $ObjectDir | Out-Null

$Compiler = "C:\mingw64\bin\x86_64-w64-mingw32-g++.exe"
if (-not (Test-Path -LiteralPath $Compiler -PathType Leaf)) {
    throw "JS130 AMD64 compiler was not found: $Compiler"
}
$Version = (& $Compiler -dumpfullversion).Trim()
$Triple = (& $Compiler -dumpmachine).Trim()
if ($Version -ne "15.2.0" -or $Triple -ne "x86_64-w64-mingw32") {
    throw "Unexpected JS130 compiler: GCC $Version, target $Triple"
}
$CompilerRoot = Split-Path -Parent (Split-Path -Parent $Compiler)
$CppInclude = Join-Path $CompilerRoot "include\c++\$Version"
$TargetCppInclude = Join-Path $CppInclude $Triple
$ToolRoot = Join-Path $CompilerRoot "$Triple\bin"
$Ld = Join-Path $ToolRoot "ld.exe"
$Ar = Join-Path $ToolRoot "ar.exe"
$Nm = Join-Path $ToolRoot "nm.exe"
$Objdump = Join-Path $ToolRoot "objdump.exe"
foreach ($tool in @($Ld, $Ar, $Nm, $Objdump)) {
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) {
        throw "Required JS130 target tool was not found: $tool"
    }
}

$Flags = @(
    "-std=c++17", "-ffreestanding", "-O2", "-Wall", "-Wextra", "-Werror",
    "-pedantic", "-fno-exceptions", "-fno-rtti", "-nostdlib",
    "-nostdinc++", "-fno-builtin", "-DNDEBUG", "-DGXOS_BARE_METAL",
    "-DGXOS_NAVIGATOR_FRONTEND_FREESTANDING",
    "-m64", "-mcmodel=large", "-mno-red-zone", "-mno-mmx", "-mno-sse",
    "-mno-sse2", "-fno-pic", "-fno-pie", "-fno-PIC", "-fno-PIE",
    "-mno-stack-arg-probe", "-fno-stack-check", "-fno-stack-protector",
    "-fno-use-cxa-atexit", "-fstack-usage", "-D__x86_64__",
    "-isystem", $CppInclude, "-isystem", $TargetCppInclude, "-iquote", "."
)
@(
    "compiler=$Compiler", "version=$Version", "target=$Triple",
    "language=C++17", "flags=$($Flags -join ' ')",
    "source_revision=$(& git rev-parse HEAD)",
    "branch=$(& git branch --show-current)",
    "working_tree=$(& git status --short)",
    "component=shared PortableObjectExecutionCore callback entry plus callback-enabled PortableJsonSerializer"
) | Set-Content -LiteralPath (Join-Path $Evidence "toolchain-and-source.txt")

function Invoke-Logged([string]$Label, [scriptblock]$Action) {
    $output = & $Action 2>&1
    $code = $LASTEXITCODE
    $log = Join-Path $Evidence "$Label.log"
    if ($null -eq $output -or @($output).Count -eq 0) {
        Set-Content -LiteralPath $log -Value ""
    } else {
        $output | Set-Content -LiteralPath $log
    }
    if ($null -eq $code -or $code -ne 0) {
        throw "JS130 $Label failed with exit code $code"
    }
    return ,$output
}

$Sources = @(
    "navigator_javascript\lexer.cpp",
    "navigator_javascript\ast.cpp",
    "navigator_javascript\parser.cpp",
    "navigator_javascript\value.cpp",
    "navigator_javascript\environment.cpp",
    "navigator_javascript\object_storage.cpp",
    "tests\navigator_javascript_js130_portable_json_callbacks_anchor.cpp"
)
$Objects = @()
foreach ($source in $Sources) {
    $base = [System.IO.Path]::GetFileNameWithoutExtension($source)
    $object = Join-Path $ObjectDir ($base + ".o")
    $compileArgs = @($Flags) + @("-c", $source, "-o", $object)
    Invoke-Logged ($base + "-compile") { & $Compiler @compileArgs } | Out-Null
    $Objects += $object
}

$Component = Join-Path $Evidence "js130-portable-json-callbacks.o"
Invoke-Logged "relocatable-link" {
    & $Ld "-r" "--no-undefined" @Objects "-o" $Component
} | Out-Null
$Archive = Join-Path $Evidence "js130-portable-json-callbacks.a"
Invoke-Logged "static-archive" { & $Ar "rcs" $Archive $Component } | Out-Null
$format = Invoke-Logged "object-format" { & $Objdump "-f" $Component }
$sections = Invoke-Logged "sections" { & $Objdump "-h" $Component }
$symbols = Invoke-Logged "defined-symbols" {
    & $Nm "-g" "-C" "--defined-only" $Component
}
$allSymbols = Invoke-Logged "all-symbols" { & $Nm "-C" $Component }
$undefined = Invoke-Logged "undefined-symbols" { & $Nm "-u" "-C" $Component }
$archiveUndefined = Invoke-Logged "archive-undefined-symbols" {
    & $Nm "-u" "-C" $Archive
}
$undefinedCount = @($undefined | Where-Object {
    ([string]$_) -match '^\s+U\s+\S'
}).Count
$archiveUndefinedCount = @($archiveUndefined | Where-Object {
    ([string]$_) -match '^\s+U\s+\S'
}).Count
if ($undefinedCount -ne 0 -or $archiveUndefinedCount -ne 0) {
    throw "JS130 component has an unresolved dependency; inspect nm logs."
}
if (($format -join "`n") -notmatch "pe-x86-64|pei-x86-64") {
    throw "JS130 component is not AMD64 PE/COFF."
}
$sectionText = $sections -join "`n"
if ($sectionText -match "\.tls|\.CRT|\.ctors|\.init_array") {
    throw "JS130 component contains TLS or constructor sections."
}
$symbolText = $symbols -join "`n"
if ($symbolText -notmatch "gxos_js130_portable_json_callbacks_probe" -or
    $symbolText -notmatch "gxos_js130_invoke_callable_entry") {
    throw "JS130 component omitted the serializer callback adapter or callable entry."
}
$allSymbolText = $allSymbols -join "`n"
if ($allSymbolText -notmatch "invokePortableJsonCallback" -or
    $allSymbolText -notmatch "PortableExecutionCoreImpl<true>::machineRunExpression") {
    throw "JS130 component does not contain the portable callback adapter and shared executor machine."
}
if ($allSymbolText -match "std::|__cxa|__gxx|operator new|operator delete|_tls|__imp_|malloc|free|_Unwind|__udivti3|__divti3") {
    throw "JS130 component contains a prohibited runtime or platform symbol."
}

$stack = @()
Get-ChildItem -LiteralPath $ObjectDir -File -Filter "*.su" |
    ForEach-Object { $stack += Get-Content -LiteralPath $_.FullName }
$stack | Set-Content -LiteralPath (Join-Path $Evidence "stack-usage.txt")
$stackText = $stack -join "`n"
foreach ($entry in @("invokePortableJsonCallback",
        "gxos_js130_invoke_callable_entry",
        "gxos_js130_portable_json_callbacks_probe", "machineRunExpression",
        "preflightAst", "snapshotOwnEnumerableStringProperties")) {
    if ($stackText -notmatch [regex]::Escape($entry)) {
        throw "JS130 target stack report does not include $entry."
    }
}
$stack | Where-Object {
    ([string]$_) -match "invokePortableJsonCallback|gxos_js130_invoke_callable_entry|gxos_js130_portable_json_callbacks_probe|machineRunExpression|preflightAst|snapshotOwnEnumerableStringProperties|PortableJsonSerializerImpl::finishError|PortableJsonOutputWriter::appendQuotedUtf8"
} | Set-Content -LiteralPath (Join-Path $Evidence "target-stack-frames.txt")

$metadata = [pscustomobject]@{
    status = "Passed"
    compiler = $Compiler
    compilerVersion = $Version
    target = $Triple
    languageStandard = "C++17"
    flags = $Flags
    sourceFiles = $Sources
    objectFiles = $Objects
    relocatableComponent = $Component
    staticArchive = $Archive
    objectFormat = ($format -join "`n").Trim()
    undefinedSymbolCount = $undefinedCount
    archiveUndefinedSymbolCount = $archiveUndefinedCount
    prohibitedSymbolsFound = $false
    tlsOrConstructorSectionFound = $false
    componentBytes = (Get-Item -LiteralPath $Component).Length
    componentSha256 = (Get-FileHash -LiteralPath $Component -Algorithm SHA256).Hash
    callbackCallFrameBytes = 80
    executionFrameBytes = 112
    logicalCallDepth = 64
    defaultExecutionFrameCapacity = 4096
    configuredArgumentValueCapacity = 512
    callbackStorage = "caller-backed; no dynamic allocation"
    stackUsageFile = (Join-Path $Evidence "stack-usage.txt")
    targetStackFramesFile = (Join-Path $Evidence "target-stack-frames.txt")
    guestExecution = $false
}
$metadata | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath `
    (Join-Path $Evidence "qualification.json") -Encoding UTF8
Write-Output "JS130 AMD64 freestanding callback-enabled JSON compile/link/dependency audit PASS"
Write-Output "Evidence: $Evidence"
