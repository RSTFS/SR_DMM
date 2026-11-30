@echo off
rem 从 dump.cs 重新生成偏移头，然后重新构建。
setlocal
cd /d %~dp0
set DUMP=..\Dump\dmmdzz_dump
echo === regenerate offsets ===
python "%DUMP%\tools\gen_offsets.py" "%DUMP%\il2cpp_out\dump.cs" "src\core"
if errorlevel 1 ( echo [ERROR] gen_offsets failed & exit /b 1 )
echo === verify against dump ===
python "%DUMP%\tools\verify_offsets.py" "%DUMP%\il2cpp_out\dump.cs" | findstr /C:"TOTAL"
echo === build ===
call build.bat %1
exit /b %errorlevel%
