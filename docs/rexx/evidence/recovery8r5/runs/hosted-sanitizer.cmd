@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
set "R=D:\gx-r8r5"
cd /d D:\gx-r8r5-evidence
call :run address
if errorlevel 1 exit /b 1
call :run undefined
if errorlevel 1 exit /b 1
exit /b 0
:run
if not exist D:\gx-r8r5-evidence\%1 mkdir D:\gx-r8r5-evidence\%1
cd /d D:\gx-r8r5-evidence\%1 || exit /b 7
clang-cl /nologo /c /TP /O1 /MD /clang:-fsanitize=%1 "%R%\kernel\shell\rexx_invocation_gate.cpp" /Fo:gate.obj
if errorlevel 1 exit /b 2
clang-cl /nologo /TC /std:c11 /O1 /MD /D_CRT_SECURE_NO_WARNINGS /clang:-fsanitize=%1 /I"%R%" "%R%\tests\rexx_recovery8r1_hosted_compile_test.c" "%R%\rexx_lexer.c" "%R%\rexx_parser.c" "%R%\rexx_compiler.c" "%R%\rexx_data_stack.c" "%R%\rexx_vm.c" "%R%\rexx_builtin.c" "%R%\rexx_numeric.c" "%R%\rexx_output.c" "%R%\rexx_os_io.c" "%R%\rexx_cli.c" gate.obj /Fe:hosted.exe
if errorlevel 1 exit /b 3
hosted.exe
if errorlevel 1 exit /b 4
clang-cl /nologo /TC /std:c11 /O1 /MD /D_CRT_SECURE_NO_WARNINGS /clang:-fsanitize=%1 /I"%R%" "%R%\tests\rexx_recovery6_cli_usage_test.c" "%R%\rexx_lexer.c" "%R%\rexx_parser.c" "%R%\rexx_compiler.c" "%R%\rexx_data_stack.c" "%R%\rexx_vm.c" "%R%\rexx_builtin.c" "%R%\rexx_numeric.c" "%R%\rexx_output.c" "%R%\rexx_os_io.c" "%R%\rexx_cli.c" gate.obj /Fe:cli.exe
if errorlevel 1 exit /b 5
cli.exe
if errorlevel 1 exit /b 6
echo PASS %1
exit /b 0
