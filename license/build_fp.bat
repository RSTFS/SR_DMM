@echo off

call "%~dp0..\tools\env.bat" >nul 2>&1

cd /d "%~dp0.."

cl /nologo /utf-8 /MT /O2 /EHsc /Fe:build\Fingerprint.exe license\fingerprint.cpp src\core\dm_hwid.cpp crypt32.lib advapi32.lib user32.lib gdi32.lib

if errorlevel 1 ( echo [FAIL] Fingerprint & exit /b 1 )

echo [OK] build\Fingerprint.exe

