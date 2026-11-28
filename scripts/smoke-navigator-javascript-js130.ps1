param(
    [string]$LogDirectory
)

$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $false
$Root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $Root

if ([string]::IsNullOrWhiteSpace($LogDirectory)) {
    $LogDirectory = Join-Path $env:TEMP "guidex-navigator-js130"
}
$baseLogDirectory = [System.IO.Path]::GetFullPath($LogDirectory)
$outputDir = Join-Path $baseLogDirectory ("native-js130-" +
    (Get-Date -Format "yyyyMMdd-HHmmss") + "-" +
    [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $outputDir -Force | Out-Null
$evidence = Join-Path $outputDir "js130-portable-json-callbacks.txt"
$testSource = "tests/navigator_javascript_js130_portable_json_callbacks_test.cpp"
$exe = Join-Path $outputDir "navigator_javascript_js130_portable_json_callbacks_test.exe"

$sources = @(
    "guide_web_html_parser.cpp",
    "navigator_javascript/value.cpp",
    "navigator_javascript/host.cpp",
    "navigator_javascript/environment.cpp",
    "navigator_javascript/runtime.cpp",
    "navigator_javascript/object_storage.cpp",
    "navigator_javascript/ast.cpp",
    "navigator_javascript/lexer.cpp",
    "navigator_javascript/parser.cpp",
    "navigator_javascript/navigator_script_host.cpp"
)
$baseFlags = @(
    "-std=c++17", "-Wall", "-Wextra", "-Werror", "-pedantic", "-iquote", "."
)
$defines = @(
    "-DGXOS_BARE_METAL", "-DGXOS_RELATIVE_SELECTOR_DIAGNOSTICS",
    "-DGXOS_JAVASCRIPT_LIFETIME_DIAGNOSTICS",
    "-DGXOS_JAVASCRIPT_TEST_FAILURE_INJECTION"
)
@(
    "JS130 focused portable JSON callback qualification",
    "Source revision: $(& git rev-parse HEAD)",
    "Branch: $(& git branch --show-current)",
    "Compiler: $((Get-Command g++ -ErrorAction Stop).Source)",
    "Compiler target: $((& g++ -dumpmachine).Trim())",
    "Compiler version: $(& g++ --version | Select-Object -First 1)",
    "Build flags: $($baseFlags -join ' ')"
) | Set-Content -LiteralPath $evidence

$strict = & g++ @baseFlags @defines -fsyntax-only $testSource `
    "navigator_javascript/runtime.cpp" "navigator_javascript/ast.cpp" `
    "navigator_javascript/parser.cpp" "navigator_javascript/lexer.cpp" `
    "navigator_javascript/environment.cpp" 2>&1
if ($LASTEXITCODE -ne 0) {
    $strict | ForEach-Object { Write-Output $_ }
    throw "JS130 strict C++17 callback compilation failed."
}
$strict | ForEach-Object {
    Add-Content -LiteralPath $evidence -Value ([string]$_)
}
"Strict C++17 callback compile: PASS" | Add-Content -LiteralPath $evidence

$linkFlags = $baseFlags + @(
    "-Wno-unused-parameter", "-Wno-missing-field-initializers",
    "-Wno-unused-function"
)
$build = & g++ @linkFlags -O2 @defines $testSource $sources -o $exe 2>&1
if ($LASTEXITCODE -ne 0) {
    $build | ForEach-Object { Write-Output $_ }
    throw "JS130 focused callback test link failed."
}
$build | ForEach-Object {
    Add-Content -LiteralPath $evidence -Value ([string]$_)
}

$nativeLog = Join-Path $outputDir "js130-native-output.txt"
$nativeStderr = Join-Path $outputDir "js130-native-stderr.txt"
$nativeCommand = '"' + $exe + '" > "' + $nativeLog + '" 2> "' +
    $nativeStderr + '"'
& $env:ComSpec /d /c $nativeCommand
$testExitCode = $LASTEXITCODE
$testOutput = @(Get-Content -LiteralPath $nativeLog)
$testOutput | ForEach-Object { Write-Output $_ }
$testOutput | ForEach-Object {
    Add-Content -LiteralPath $evidence -Value ([string]$_)
}
"Test process exit code: $testExitCode" | Add-Content -LiteralPath $evidence
if ($testExitCode -ne 0) {
    throw "JS130 focused callback checks failed with exit code $testExitCode."
}
Write-Output "Navigator JavaScript JS130 focused callbacks PASS"
Write-Output "JS130 evidence directory: $outputDir"
