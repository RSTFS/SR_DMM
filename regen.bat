@echo off

rem 从 dump.cs 重新生成偏移头，然后重新构建。

setlocal

cd /d %~dp0

call "%~dp0tools\env.bat"

if errorlevel 1 ( echo [ERROR] toolchain not ready & exit /b 1 )

if not exist "%DMM_DUMP%\il2cpp_out\dump.cs" ( echo [ERROR] dump.cs not found under %DMM_DUMP% & exit /b 1 )

set "DUMP=%DMM_DUMP%"

echo === regenerate offsets ===

if exist "%DUMP%\tools\gen_offsets.py" (

  python "%DUMP%\tools\gen_offsets.py" "%DUMP%\il2cpp_out\dump.cs" "src\core"

  if errorlevel 1 ( echo [ERROR] gen_offsets failed & exit /b 1 )

) else ( echo [ERROR] gen_offsets.py not found under %DUMP% & exit /b 1 )

rem gen_offsets.py writes UTF-8 without BOM (and may use CRLF); normalize to BOM + LF

if exist "%~dp0tools\ps\encoding-check.ps1" powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\ps\encoding-check.ps1" >nul 2>&1



echo === verify against dump ===

python "%DUMP%\tools\verify_offsets.py" "%DUMP%\il2cpp_out\dump.cs" | findstr /C:"TOTAL"

echo === build ===

call build.bat %1

exit /b %errorlevel%

