@echo off

rem ---------------------------------------------------------------------------

rem test.bat - offline unit tests (no game, no injection, no real process memory)

rem   test.bat        build tests\test_main.cpp and run it

rem Exit codes: 0 all pass / 1 build or assertion failure

rem Toolchain comes from tools\env.bat, same as build.bat (vcvars32 + INCLUDE fix).

rem ---------------------------------------------------------------------------

setlocal

cd /d "%~dp0"

if not exist build mkdir build

if not exist build\obj mkdir build\obj



call "%~dp0tools\env.bat"

if errorlevel 1 ( echo [TEST] FAIL: toolchain not ready & exit /b 1 )



cl /nologo /utf-8 /MT /O2 /std:c++latest /Zc:__cplusplus /EHsc /W3 /WX /Fo:build\obj\ /D_WIN32_WINNT=0x0601 /D_CRT_SECURE_NO_WARNINGS ^
   /I src /I src\core /I src\shared /I src\dll ^
   tests\test_main.cpp src\dll\dm_mem.cpp src\dll\dm_ptr_state.cpp src\dll\dm_discover.cpp src\dll\dm_manifest.cpp src\dll\dm_gate_logic.cpp src\core\dm_diag.cpp ^
   /link /MACHINE:X86 /NODEFAULTLIB:OLDNAMES /SUBSYSTEM:CONSOLE /OUT:build\test_SR_DMM.exe

if errorlevel 1 ( echo [TEST] FAIL: build error & exit /b 1 )



build\test_SR_DMM.exe

if errorlevel 1 ( echo [TEST] FAIL & exit /b 1 )

echo [TEST] PASS

exit /b 0

