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
    throw "Refusing to overwrite JS139 lifecycle evidence: $Evidence"
}
New-Item -ItemType Directory -Path $Evidence -Force | Out-Null

$Compiler = "C:\mingw64\bin\x86_64-w64-mingw32-g++.exe"
if (-not (Test-Path -LiteralPath $Compiler -PathType Leaf)) {
    throw "JS139 host-simulation compiler was not found: $Compiler"
}
$Version = (& $Compiler -dumpfullversion).Trim()
$Triple = (& $Compiler -dumpmachine).Trim()
if ($Version -ne "15.2.0" -or $Triple -ne "x86_64-w64-mingw32") {
    throw "Unexpected JS139 compiler: GCC $Version, target $Triple"
}

$Sources = @(
    "navigator_javascript\lexer.cpp",
    "navigator_javascript\ast.cpp",
    "navigator_javascript\parser.cpp",
    "navigator_javascript\value.cpp",
    "navigator_javascript\environment.cpp",
    "navigator_javascript\object_storage.cpp",
    "tests\navigator_javascript_js139_portable_contract_test.cpp"
)
$Flags = @(
    "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-pedantic",
    "-fno-exceptions", "-fno-rtti", "-DGXOS_NAVIGATOR_FRONTEND_FREESTANDING",
    "-iquote", "."
)
$Executable = Join-Path $Evidence "js139-portable-contract.exe"
$CompileLog = Join-Path $Evidence "compile.log"
$RunStdout = Join-Path $Evidence "test.stdout.log"
$RunStderr = Join-Path $Evidence "test.stderr.log"
$CompileArgs = @($Flags) + @($Sources) + @("-o", $Executable)

@(
    "compiler=$Compiler",
    "version=$Version",
    "target=$Triple",
    "language=C++17",
    "flags=$($Flags -join ' ')",
    "source_revision=$(& git rev-parse HEAD)",
    "branch=$(& git branch --show-current)",
    "sources=$($Sources -join ', ')",
    "number_conversion=navigator_javascript/json_number_impl.inl, included by the host-simulation test translation unit",
    "scope=host adapter and actual caller-backed portable lexer/parser/stores/execution/JSON core; no RuntimeContext, Navigator HostAdapter, or kernel services"
) | Set-Content -LiteralPath (Join-Path $Evidence "toolchain-and-source.txt")

$CompileOutput = & $Compiler @CompileArgs 2>&1
$CompileExit = $LASTEXITCODE
if ($null -eq $CompileOutput -or @($CompileOutput).Count -eq 0) {
    Set-Content -LiteralPath $CompileLog -Value ""
} else {
    $CompileOutput | Set-Content -LiteralPath $CompileLog
}
Set-Content -LiteralPath (Join-Path $Evidence "compile.exit-code.txt") -Value $CompileExit
if ($CompileExit -ne 0) {
    throw "JS139 lifecycle harness compile failed with exit code $CompileExit"
}

$RunOutput = & $Executable 1> $RunStdout 2> $RunStderr
$RunExit = $LASTEXITCODE
Set-Content -LiteralPath (Join-Path $Evidence "test.exit-code.txt") -Value $RunExit
if ($null -eq $RunOutput -or @($RunOutput).Count -eq 0) {
    Set-Content -LiteralPath (Join-Path $Evidence "test.wrapper-output.log") -Value ""
} else {
    $RunOutput | Set-Content -LiteralPath (Join-Path $Evidence "test.wrapper-output.log")
}
if ($RunExit -ne 0) {
    throw "JS139 lifecycle harness failed with exit code $RunExit"
}

$metadata = [pscustomobject]@{
    status = "Passed"
    compiler = $Compiler
    compilerVersion = $Version
    target = $Triple
    languageStandard = "C++17"
    sourceFiles = $Sources
    compileExitCode = $CompileExit
    testExitCode = $RunExit
    testOutput = (Get-Content -Raw -LiteralPath $RunStdout).Trim()
    executableBytes = (Get-Item -LiteralPath $Executable).Length
    executableSha256 = (Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash
    callerBackingOwnedByTestAdapter = $true
    kernelServicesSimulated = $false
    guestExecution = $false
}
$metadata | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath `
    (Join-Path $Evidence "qualification.json") -Encoding UTF8

Write-Output "JS139 portable lifecycle and host-simulated contract checks PASS"
Write-Output $metadata.testOutput
Write-Output "Evidence: $Evidence"
