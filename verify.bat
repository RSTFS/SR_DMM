@echo off

rem ---------------------------------------------------------------------------

rem verify.bat - regression gate. Three steps, nothing else.

rem   verify.bat        build + offline tests

rem   verify.bat full   also regenerate offsets from dump.cs, re-check, rebuild

rem Exit codes: 0 pass / 1 fail / 2 artifact was locked (close the running app)

rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

cd /d "%~dp0"



for /f "tokens=3" %%A in ('findstr /C:"define DMM_VERSION_STR" src\core\dm_build.h') do set VER=%%~A

if not defined VER ( echo [VERIFY] FAIL: cannot read DMM_VERSION_STR & exit /b 1 )

echo [VERIFY] version = %VER%



echo [1/3] build

call build.bat

if errorlevel 1 ( echo [VERIFY] FAIL: build failed & exit /b 2 )

if exist "build\SR_DMM_ui.exe"   ( echo [VERIFY] FAIL: SR_DMM.exe was locked, output went to SR_DMM_ui.exe - close it and rerun & exit /b 2 )

if exist "build\SR_DMM_next.dll" ( echo [VERIFY] FAIL: SR_DMM.dll was locked, output went to SR_DMM_next.dll - close the game and rerun & exit /b 2 )

if not exist "build\SR_DMM.exe" ( echo [VERIFY] FAIL: SR_DMM.exe missing & exit /b 1 )

if not exist "build\SR_DMM.dll" ( echo [VERIFY] FAIL: SR_DMM.dll missing & exit /b 1 )

for %%F in ("build\SR_DMM.exe" "build\SR_DMM.dll") do echo     %%~nxF  %%~zF bytes

findstr /C:"%VER%" "build\SR_DMM.exe" >nul || ( echo [VERIFY] FAIL: exe has no %VER% & exit /b 1 )

findstr /C:"%VER%" "build\SR_DMM.dll" >nul || ( echo [VERIFY] FAIL: dll has no %VER% & exit /b 1 )

rem normalize first: generated headers may come back without BOM, fix then check

if exist "%~dp0tools\ps\encoding-check.ps1" (

  call "%~dp0tools\find_pwsh.bat"

  if errorlevel 1 ( echo [VERIFY] FAIL: pwsh 7 required for encoding check & exit /b 1 )

  call "!PWSH!" -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\ps\encoding-check.ps1"

  if errorlevel 1 ( echo [VERIFY] FAIL: encoding check reported issues & exit /b 1 )

) else ( echo [VERIFY] SKIP encoding check )



echo [2/3] offline tests

call test.bat

if errorlevel 1 ( echo [VERIFY] FAIL: offline tests failed & exit /b 1 )



if /i "%~1"=="full" (

  echo [3/3] offsets

  call regen.bat

  if errorlevel 1 ( echo [VERIFY] FAIL: regen failed & exit /b 1 )

) else (

  echo [3/3] offsets skipped - use "verify.bat full" after a game update

)



echo.

echo [VERIFY] PASS

exit /b 0

