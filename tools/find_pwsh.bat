@echo off

rem find_pwsh.bat - resolve PowerShell 7, set PWSH, exit 1 if missing

set "PWSH="

for %%P in (pwsh.exe) do if not defined PWSH set "PWSH=%%~$PATH:P"

if defined PWSH goto :done

if exist "%LOCALAPPDATA%\Microsoft\WindowsApps\pwsh.exe" set "PWSH=%LOCALAPPDATA%\Microsoft\WindowsApps\pwsh.exe"

if defined PWSH goto :done

if exist "%ProgramFiles%\PowerShell\7\pwsh.exe" set "PWSH=%ProgramFiles%\PowerShell\7\pwsh.exe"

if defined PWSH goto :done

echo [FAIL] pwsh (PowerShell 7) not found; install PowerShell 7 or set PWSH

exit /b 1

:done

exit /b 0

