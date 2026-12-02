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
    throw "Refusing to overwrite JS133 stack evidence: $Evidence"
}
New-Item -ItemType Directory -Path $Evidence | Out-Null
$ObjectDir = Join-Path $Evidence "objects"
New-Item -ItemType Directory -Path $ObjectDir | Out-Null

$Compiler = "C:\mingw64\bin\x86_64-w64-mingw32-g++.exe"
if (-not (Test-Path -LiteralPath $Compiler -PathType Leaf)) {
    throw "JS133 AMD64 compiler was not found: $Compiler"
}
$Version = (& $Compiler -dumpfullversion).Trim()
$Triple = (& $Compiler -dumpmachine).Trim()
if ($Version -ne "15.2.0" -or $Triple -ne "x86_64-w64-mingw32") {
    throw "Unexpected JS133 compiler: GCC $Version, target $Triple"
}

$Flags = @(
    "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-pedantic",
    "-fno-omit-frame-pointer", "-finstrument-functions", "-fstack-usage",
    "-iquote", ".", "-iquote", "tests"
)
$Sources = @(
    "tests\navigator_javascript_js132_stack_harness.cpp",
    "tests\navigator_javascript_js130_portable_json_callbacks_anchor.cpp",
    "tests\navigator_javascript_js131_resource_readiness_anchor.cpp",
    "tests\navigator_javascript_js133_shared_reviver_anchor.cpp",
    "navigator_javascript\value.cpp",
    "navigator_javascript\environment.cpp",
    "navigator_javascript\object_storage.cpp",
    "navigator_javascript\ast.cpp",
    "navigator_javascript\lexer.cpp",
    "navigator_javascript\parser.cpp"
)
$Assembly = "tests\navigator_javascript_js132_stack_switch.S"
@(
    "compiler=$Compiler", "version=$Version", "target=$Triple",
    "language=C++17", "flags=$($Flags -join ' ')",
    "source_revision=$(& git rev-parse HEAD)",
    "branch=$(& git branch --show-current)",
    "sources=$($Sources -join ', '), $Assembly",
    "scope=host-only isolated guarded-stack measurement including actual shared JSON reviver and JS130 callable entry; no kernel integration"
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
        throw "JS133 $Label failed with exit code $code"
    }
    return ,$output
}

$Objects = @()
foreach ($source in $Sources) {
    $base = [System.IO.Path]::GetFileNameWithoutExtension($source)
    $object = Join-Path $ObjectDir ($base + ".o")
    $compileArgs = @($Flags) + @("-c", $source, "-o", $object)
    Invoke-Logged ($base + "-compile") { & $Compiler @compileArgs } | Out-Null
    $Objects += $object
}
$assemblyObject = Join-Path $ObjectDir "navigator_javascript_js132_stack_switch.o"
Invoke-Logged "stack-switch-compile" {
    & $Compiler "-c" $Assembly "-o" $assemblyObject
} | Out-Null
$Objects += $assemblyObject

$Executable = Join-Path $Evidence "navigator_javascript_js133_stack_harness.exe"
Invoke-Logged "link" { & $Compiler @Objects "-o" $Executable } | Out-Null
$runOutput = Invoke-Logged "stack-harness-run" {
    Push-Location -LiteralPath $Evidence
    try { & $Executable } finally { Pop-Location }
}
if (($runOutput -join [Environment]::NewLine) -notmatch "JS133 controlled stack harness PASS") {
    throw "JS133 stack harness did not report PASS; inspect stack-harness-run.log"
}

$stackUsage = @()
Get-ChildItem -LiteralPath $ObjectDir -File -Filter "*.su" |
    ForEach-Object { $stackUsage += Get-Content -LiteralPath $_.FullName }
$stackUsage | Set-Content -LiteralPath (Join-Path $Evidence "stack-usage.txt")
$stackUsage | Where-Object {
    ([string]$_) -match "ParserState::parse|parsePrimary|parseExpression|gxos_js131_json_readiness_probe|gxos_js130_portable_json_callbacks_probe|gxos_js133_shared_reviver_probe|revivePortableJson|invokeReviverCallback|gxos_js130_invoke_callable_entry|PortableExecutionCoreImpl|invokePortableJsonCallback|runExecutionMachine"
} | Set-Content -LiteralPath (Join-Path $Evidence "target-stack-frames.txt")

function Read-Metric([string]$File, [string]$Name) {
    $content = Get-Content -LiteralPath (Join-Path $Evidence $File) -Raw
    if ($content -match "(?m)^$Name=(.+)$") { return $Matches[1] }
    return "not-recorded"
}
$metadata = [pscustomobject]@{
    status = "Passed"
    compiler = $Compiler
    compilerVersion = $Version
    target = $Triple
    languageStandard = "C++17"
    usableStackBytes = 131072
    guardPageBytes = 4096
    pipelineStackHighWaterBytes = [int](Read-Metric "stack-pipeline.txt" "instrumented_stack_high_water_bytes")
    pipelineObservedMarginBytes = [int](Read-Metric "stack-pipeline.txt" "observed_stack_margin_bytes")
    parserStackHighWaterBytes = [int](Read-Metric "stack-parser.txt" "instrumented_stack_high_water_bytes")
    parserObservedMarginBytes = [int](Read-Metric "stack-parser.txt" "observed_stack_margin_bytes")
    parserMaximumAcceptedGroupedParentheses = [int](Read-Metric "stack-parser.txt" "parser_nested_parentheses_max_accepted")
    parserBoundaryErrorCode = [int](Read-Metric "stack-parser.txt" "parser_nested_parentheses_boundary_error")
    parserSourceAstOverlapPayloadBytes = [int](Read-Metric "stack-parser.txt" "parser_source_ast_overlap_payload_bytes")
    pipelineProgramLivePayloadBytes = [int](Read-Metric "stack-pipeline.txt" "program_live_payload_bytes")
    pipelineJsonLivePayloadBytes = [int](Read-Metric "stack-pipeline.txt" "json_live_payload_bytes")
    pipelineSimultaneousLivePayloadBytes = [int](Read-Metric "stack-pipeline.txt" "simultaneous_live_payload_high_water_bytes")
    sharedReviverCallbackCount = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_callbacks_invoked")
    sharedReviverFrameHighWater = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_frame_high_water")
    sharedReviverSnapshotEntryHighWater = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_snapshot_entry_high_water")
    sharedReviverSnapshotKeyByteHighWater = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_snapshot_key_bytes_high_water")
    sharedReviverArrayKeyByteHighWater = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_array_key_bytes_high_water")
    sharedReviverCallbackCallDepthHighWater = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_callback_call_depth_high_water")
    sharedReviverCallbackExecutionFrameHighWater = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_callback_execution_frame_high_water")
    sharedReviverCallbackPreflightFrameHighWater = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_callback_preflight_frame_high_water")
    sharedReviverCallbackArgumentHighWater = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_callback_argument_high_water")
    sharedReviverEnvironmentRecordsAdded = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_environment_records_added")
    sharedReviverBindingsAdded = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_bindings_added")
    sharedReviverBindingNameBytesAdded = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_binding_name_bytes_added")
    sharedReviverFunctionRecordsAdded = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_function_records_added")
    sharedReviverAdditionalLivePayloadBytes = [int](Read-Metric "stack-pipeline.txt" "shared_reviver_additional_live_payload_bytes")
    pipelineConfiguredCallerBackingBytes = [int](Read-Metric "stack-pipeline.txt" "configured_caller_backing_bytes")
    pipelineCommittedCallerBackingBytes = [int](Read-Metric "stack-pipeline.txt" "committed_caller_backing_bytes")
    trackedOperatorNewCount = [int](Read-Metric "stack-pipeline.txt" "tracked_cpp_operator_new_count")
    trackedOperatorNewBytes = [int](Read-Metric "stack-pipeline.txt" "tracked_cpp_operator_new_bytes")
    guestExecution = $false
    forcedStackOverflow = $false
    incompleteCoverage = "Instrumentation measures instrumented project C++ frames on the host stack for the exercised portable parse/reviver/callback/serialization paths. External CRT frames, hosted RuntimeContext-specific adapters, all recursive parser inputs, and production kernel entry remain outside this measurement."
    sourceFiles = $Sources
    component = "Host-only parser, shared caller-backed reviver, JS130 callable callback entry, iterative portable execution, serializer, and JS131 JSON readiness probes"
    stackUsageFile = (Join-Path $Evidence "stack-usage.txt")
    targetStackFramesFile = (Join-Path $Evidence "target-stack-frames.txt")
}
$metadata | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $Evidence "qualification.json") -Encoding UTF8
Write-Output "JS133 isolated AMD64 stack and resource qualification PASS"
Write-Output "Evidence: $Evidence"
