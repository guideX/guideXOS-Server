param(
    [ValidateSet('none', 'address', 'undefined', 'address,undefined')]
    [string]$Sanitizers = 'none'
)

$ErrorActionPreference = 'Stop'
$RepositoryRoot = Split-Path -Parent $PSScriptRoot
$RunId = [guid]::NewGuid().ToString('N')
$OutputRoot = Join-Path $RepositoryRoot "build\rexx\recovery3-bridge-$RunId"
$SourceObjectRoot = Join-Path $OutputRoot 'obj'
$FixtureRoot = Join-Path $OutputRoot 'fixtures'
New-Item -ItemType Directory -Force -Path $SourceObjectRoot, $FixtureRoot | Out-Null

$Gcc = Get-Command gcc.exe -ErrorAction Stop
$Gxx = Get-Command g++.exe -ErrorAction Stop
$CompileLog = Join-Path $OutputRoot 'compile.log'
$RunLog = Join-Path $OutputRoot 'run.log'

@'
ADDRESS KERNEL 'version'
SAY RC
'@ | Set-Content -LiteralPath (Join-Path $FixtureRoot 'allowed.rx') -Encoding ascii

@'
ADDRESS KERNEL 'Version'
SAY RC
'@ | Set-Content -LiteralPath (Join-Path $FixtureRoot 'mixed-case.rx') -Encoding ascii

@'
ADDRESS KERNEL 'version'
SAY RC
'@ | Set-Content -LiteralPath (Join-Path $FixtureRoot 'callback-failure.rx') -Encoding ascii

$SanitizerFlags = @()
if ($Sanitizers -ne 'none') {
    $SanitizerFlags = @("-fsanitize=$Sanitizers", '-fno-omit-frame-pointer')
}

function Invoke-LoggedTool([string]$Executable, [string[]]$Arguments, [string]$LogPath) {
    $PreviousErrorActionPreference = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    $ToolOutput = & $Executable @Arguments 2>&1
    $Code = $LASTEXITCODE
    $ErrorActionPreference = $PreviousErrorActionPreference
    Add-Content -LiteralPath $LogPath -Value ($ToolOutput | ForEach-Object { $_.ToString() })
    if ($Code -ne 0) {
        Get-Content -LiteralPath $LogPath -Tail 80
        throw "Tool failed with exit code ${Code}: $Executable"
    }
}

$CUnits = @(
    'rexx_lexer.c', 'rexx_parser.c', 'rexx_compiler.c', 'rexx_data_stack.c',
    'rexx_vm.c', 'rexx_builtin.c', 'rexx_numeric.c', 'rexx_output.c',
    'rexx_os_io.c', 'rexx_cli.c'
)
$Objects = @()
foreach ($Unit in $CUnits) {
    $Source = Join-Path $RepositoryRoot $Unit
    $Object = Join-Path $SourceObjectRoot ($Unit + '.o')
    $Objects += $Object
    $Arguments = @('-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-fno-builtin') +
        $SanitizerFlags + @("-I$RepositoryRoot", '-c', $Source, '-o', $Object)
    Invoke-LoggedTool $Gcc.Source $Arguments $CompileLog
}

$AdapterObject = Join-Path $SourceObjectRoot 'rexx_shell_cmd.o'
$Arguments = @('-std=c++14', '-O1', '-g', '-Wall', '-Wextra',
    '-DGXOS_REXX_INTEGRATION') + $SanitizerFlags + @(
    "-I$RepositoryRoot", "-I$(Join-Path $RepositoryRoot 'kernel\core\include')",
    '-c', (Join-Path $RepositoryRoot 'kernel\shell\rexx_shell_cmd.cpp'),
    '-o', $AdapterObject)
Invoke-LoggedTool $Gxx.Source $Arguments $CompileLog
$Objects += $AdapterObject

$AllocatorObject = Join-Path $SourceObjectRoot 'rexx_alloc.o'
$Arguments = @('-std=c++14', '-O1', '-g', '-Wall', '-Wextra',
    '-fno-exceptions', '-fno-rtti') + $SanitizerFlags + @(
    "-I$RepositoryRoot", "-I$(Join-Path $RepositoryRoot 'kernel\core\include')",
    "-I$(Join-Path $RepositoryRoot 'kernel\shell')",
    '-c', (Join-Path $RepositoryRoot 'kernel\shell\rexx_alloc.cpp'),
    '-o', $AllocatorObject)
Invoke-LoggedTool $Gxx.Source $Arguments $CompileLog
$Objects += $AllocatorObject

$InvocationGateObject = Join-Path $SourceObjectRoot 'rexx_invocation_gate.o'
$Arguments = @('-std=c++14', '-O1', '-g', '-Wall', '-Wextra',
    '-fno-exceptions', '-fno-rtti') + $SanitizerFlags + @(
    "-I$RepositoryRoot", "-I$(Join-Path $RepositoryRoot 'kernel\core\include')",
    "-I$(Join-Path $RepositoryRoot 'kernel\shell')",
    '-c', (Join-Path $RepositoryRoot 'kernel\shell\rexx_invocation_gate.cpp'),
    '-o', $InvocationGateObject)
Invoke-LoggedTool $Gxx.Source $Arguments $CompileLog
$Objects += $InvocationGateObject

$PrivateStackObject = Join-Path $SourceObjectRoot 'rexx_private_stack.o'
$Arguments = @('-std=c++14', '-O1', '-g', '-Wall', '-Wextra',
    '-fno-exceptions', '-fno-rtti') + $SanitizerFlags + @(
    "-I$RepositoryRoot", "-I$(Join-Path $RepositoryRoot 'kernel\core\include')",
    "-I$(Join-Path $RepositoryRoot 'kernel\shell')",
    '-c', (Join-Path $RepositoryRoot 'kernel\shell\rexx_private_stack.cpp'),
    '-o', $PrivateStackObject)
Invoke-LoggedTool $Gxx.Source $Arguments $CompileLog
$Objects += $PrivateStackObject

$PrivateStackAssemblyObject = Join-Path $SourceObjectRoot 'rexx_private_stack_asm.o'
$Assembler = Get-Command nasm.exe -ErrorAction Stop
Invoke-LoggedTool $Assembler.Source @('-f', 'win64',
    (Join-Path $RepositoryRoot 'kernel\arch\amd64\rexx_private_stack.asm'),
    '-o', $PrivateStackAssemblyObject) $CompileLog
$Objects += $PrivateStackAssemblyObject

$VfsObject = Join-Path $SourceObjectRoot 'rexx_vfs_bridge.o'
$Arguments = @('-std=c++14', '-O1', '-g', '-Wall', '-Wextra',
    '-DGXOS_BARE_METAL', '-DGXOS_REXX_INTEGRATION') + $SanitizerFlags + @(
    "-I$RepositoryRoot", "-I$(Join-Path $RepositoryRoot 'kernel\core\include')",
    '-c', (Join-Path $RepositoryRoot 'kernel\shell\rexx_vfs_bridge.cpp'),
    '-o', $VfsObject)
Invoke-LoggedTool $Gxx.Source $Arguments $CompileLog
$Objects += $VfsObject

$TestObject = Join-Path $SourceObjectRoot 'rexx_recovery3_bridge_test.o'
$Arguments = @('-std=c++14', '-O1', '-g', '-Wall', '-Wextra',
    '-DGXOS_REXX_INTEGRATION') + $SanitizerFlags + @(
    "-I$RepositoryRoot", "-I$(Join-Path $RepositoryRoot 'kernel\core\include')",
    '-c', (Join-Path $RepositoryRoot 'tests\rexx_recovery3_bridge_test.cpp'),
    '-o', $TestObject)
Invoke-LoggedTool $Gxx.Source $Arguments $CompileLog
$Objects += $TestObject

$Executable = Join-Path $OutputRoot 'rexx_recovery3_bridge_test.exe'
$Arguments = @() + $SanitizerFlags + $Objects + @('-o', $Executable)
Invoke-LoggedTool $Gxx.Source $Arguments $CompileLog

$PreviousErrorActionPreference = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
$RunOutput = & $Executable (Join-Path $FixtureRoot 'allowed.rx') (Join-Path $FixtureRoot 'mixed-case.rx') (Join-Path $FixtureRoot 'callback-failure.rx') 2>&1
$RunCode = $LASTEXITCODE
$ErrorActionPreference = $PreviousErrorActionPreference
Add-Content -LiteralPath $RunLog -Value ($RunOutput | ForEach-Object { $_.ToString() })
Get-Content -LiteralPath $RunLog
if ($RunCode -ne 0) { throw "Bridge qualification failed with exit code $RunCode" }

$Summary = [pscustomobject]@{
    schema = 'guidexos.rexx.recovery4.bridge-test.v1'
    result = 'PASS'
    sanitizer = $Sanitizers
    c_units = $CUnits
    vfs_bridge = 'PASS_ON_PRIVATE_STACK: OPEN_READ, last_open_status, bounded path, short read, close'
    address_policy = 'PASS: allow version; reject mixed case, arguments, tabs, NUL, overlong, unsupported environment'
    cli_dispatch = 'PASS: per-VM policy callback yields RC 0 / 127'
    production_runtime = 'DISABLED_RC_127: cumulative callback stack bound unresolved'
    output_root = $OutputRoot
}
$Summary | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $OutputRoot 'summary.json') -Encoding utf8
Write-Output "RECOVERY3_BRIDGE=PASS"
Write-Output "OUTPUT_ROOT=$OutputRoot"
Write-Output "SANITIZER=$Sanitizers"
