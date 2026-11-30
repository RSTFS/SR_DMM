@echo off
rem negtest.bat - thin shell, logic lives in tools\ps\negtest.ps1
rem   negtest.bat        layout-hash lock + encoding gate      (~20 s)
rem   negtest.bat full   also the locked-artifact case         (~90 s, rebuilds twice)
setlocal
cd /d "%~dp0.."
where pwsh >nul 2>nul
if errorlevel 1 ( echo [NEG] FAIL: pwsh not found & exit /b 1 )
set "ARG="
if /i "%~1"=="full" set "ARG=-Full"
pwsh -NoProfile -NoLogo -ExecutionPolicy Bypass -File "tools\ps\negtest.ps1" -RepoRoot "%~dp0.." %ARG%
exit /b %errorlevel%
