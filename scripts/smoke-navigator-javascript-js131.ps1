param(
    [string]$EvidenceDirectory
)

$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $false
$Root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $Root
if ([string]::IsNullOrWhiteSpace($EvidenceDirectory)) {
    $EvidenceDirectory = Join-Path `
        "E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS131" `
        ("matrix-hosted-" + (Get-Date -Format "yyyyMMdd-HHmmss-fff"))
}
$Evidence = [System.IO.Path]::GetFullPath($EvidenceDirectory)
if (Test-Path -LiteralPath $Evidence) {
    throw "Refusing to overwrite JS131 hosted evidence: $Evidence"
}
New-Item -ItemType Directory -Path $Evidence | Out-Null

$Compiler = (Get-Command "g++" -ErrorAction Stop).Source
$Exe = Join-Path $Evidence "navigator_javascript_js131_resource_readiness_test.exe"
$BuildLog = Join-Path $Evidence "build.log"
$Stdout = Join-Path $Evidence "test.stdout.log"
$Stderr = Join-Path $Evidence "test.stderr.log"
$Flags = @("-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
    "-pedantic", "-iquote", ".")
$Sources = @(
    "tests/navigator_javascript_js131_resource_readiness_test.cpp",
    "tests/navigator_javascript_js131_resource_readiness_anchor.cpp",
    "tests/navigator_javascript_js130_portable_json_callbacks_anchor.cpp",
    "navigator_javascript/value.cpp",
    "navigator_javascript/environment.cpp",
    "navigator_javascript/object_storage.cpp",
    "navigator_javascript/ast.cpp",
    "navigator_javascript/lexer.cpp",
    "navigator_javascript/parser.cpp"
)

@(
    "JS131 combined portable JSON parser/callback resource checks",
    "Source revision: $(& git rev-parse HEAD)",
    "Branch: $(& git branch --show-current)",
    "Compiler: $Compiler",
    "Compiler version: $((& $Compiler --version | Select-Object -First 1))",
    "Target: $((& $Compiler -dumpmachine).Trim())",
    "Flags: $($Flags -join ' ')",
    "Sources: $($Sources -join ', ')"
) | Set-Content -LiteralPath (Join-Path $Evidence "qualification.txt")

$BuildOutput = & $Compiler @Flags @Sources -o $Exe 2>&1
$BuildExitCode = $LASTEXITCODE
$BuildOutput | Set-Content -LiteralPath $BuildLog
"Build exit code: $BuildExitCode" | Add-Content -LiteralPath `
    (Join-Path $Evidence "qualification.txt")
if ($BuildExitCode -ne 0) {
    throw "JS131 strict hosted build failed with exit code $BuildExitCode."
}

$TestOutput = & $Exe 2> $Stderr
$TestExitCode = $LASTEXITCODE
$TestOutput | Set-Content -LiteralPath $Stdout
$TestOutput | ForEach-Object { Write-Output $_ }
"Test process exit code: $TestExitCode" | Add-Content -LiteralPath `
    (Join-Path $Evidence "qualification.txt")
if ($TestExitCode -ne 0) {
    throw "JS131 hosted resource checks failed with exit code $TestExitCode."
}
Write-Output "Navigator JavaScript JS131 hosted resource checks PASS"
Write-Output "JS131 evidence: $Evidence"
