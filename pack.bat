@echo off

rem ---------------------------------------------------------------------------

rem pack.bat - build the release zip under dist\

rem   pack.bat        requires build\SR_DMM.exe + .dll (run build.bat first)

rem Exit codes: 0 packed / 1 check failed / 2 artifacts missing

rem Version consistency (dm_build.h / exe / dll / README) is enforced here.

rem ---------------------------------------------------------------------------

setlocal

cd /d "%~dp0"

call "%~dp0tools\find_pwsh.bat"

if errorlevel 1 ( echo [FAIL] pwsh 7 required for packaging & exit /b 1 )

call "%PWSH%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\ps\pack.ps1" --repo "%~dp0."

if errorlevel 1 ( echo [FAIL] pack failed & exit /b 1 )

exit /b %errorlevel%

