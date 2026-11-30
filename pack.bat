@echo off
rem ---------------------------------------------------------------------------
rem pack.bat - build the release zip under dist\
rem   pack.bat        requires build\SR_DMM.exe + .dll (run build.bat first)
rem Exit codes: 0 packed / 1 check failed / 2 artifacts missing
rem Version consistency (dm_build.h / exe / dll / README) is enforced here.
rem ---------------------------------------------------------------------------
setlocal
cd /d "%~dp0"
where pwsh >nul 2>nul
if errorlevel 1 (
  echo [PACK] FAIL: pwsh ^(PowerShell 7^) not found
  exit /b 1
)
pwsh -NoProfile -NoLogo -ExecutionPolicy Bypass -File "tools\ps\pack.ps1" -RepoRoot "%~dp0."
exit /b %errorlevel%
