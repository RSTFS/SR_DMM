@echo off
rem ---------------------------------------------------------------------------
rem verify.bat - one-click regression check
rem   verify.bat        build + artifact + version-string + encoding checks
rem   verify.bat full   also run regen.bat (regenerate offsets from dump.cs, rebuild)
rem Exit codes: 0 pass / 1 fail / 2 artifact was locked (close the running app)
rem Encoding check needs PowerShell 7 (pwsh); it is skipped with a warning if absent.
rem ---------------------------------------------------------------------------
setlocal enabledelayedexpansion
cd /d "%~dp0"

for /f "tokens=3" %%A in ('findstr /C:"define DMM_VERSION_STR" src\core\dm_build.h') do set VER=%%~A
if not defined VER ( echo [VERIFY] FAIL: cannot read DMM_VERSION_STR & exit /b 1 )
echo [VERIFY] version = %VER%

echo [1/6] build
call build.bat
if errorlevel 1 ( echo [VERIFY] FAIL: build failed & exit /b 2 )

echo [2/6] artifacts
if exist "build\SR_DMM_ui.exe"   ( echo [VERIFY] FAIL: SR_DMM.exe was locked, output went to SR_DMM_ui.exe - close it and rerun & exit /b 2 )
if exist "build\SR_DMM_next.dll" ( echo [VERIFY] FAIL: SR_DMM.dll was locked, output went to SR_DMM_next.dll - close the game and rerun & exit /b 2 )
if not exist "build\SR_DMM.exe" ( echo [VERIFY] FAIL: SR_DMM.exe missing & exit /b 1 )
if not exist "build\SR_DMM.dll" ( echo [VERIFY] FAIL: SR_DMM.dll missing & exit /b 1 )
for %%F in ("build\SR_DMM.exe" "build\SR_DMM.dll") do echo     %%~nxF  %%~zF bytes

echo [3/6] version string
findstr /C:"%VER%" "build\SR_DMM.exe" >nul || ( echo [VERIFY] FAIL: exe has no %VER% & exit /b 1 )
findstr /C:"%VER%" "build\SR_DMM.dll" >nul || ( echo [VERIFY] FAIL: dll has no %VER% & exit /b 1 )
echo     ok

echo [4/6] encoding
where pwsh >nul 2>nul
if errorlevel 1 (
  echo     WARN: pwsh not found, encoding check skipped
) else (
  rem normalize first: generated headers may come back without BOM, fix then check
  pwsh -NoProfile -NoLogo -ExecutionPolicy Bypass -File "tools\ps\ensure-bom.ps1" -RepoRoot "%~dp0." >nul
  pwsh -NoProfile -NoLogo -ExecutionPolicy Bypass -File "tools\ps\encoding-check.ps1" -RepoRoot "%~dp0."
  if errorlevel 1 ( echo [VERIFY] FAIL: encoding check failed & exit /b 1 )
)

if /i "%~1"=="full" (
  echo [5/6] offsets regen
  call regen.bat
  if errorlevel 1 ( echo [VERIFY] FAIL: regen failed & exit /b 1 )
) else (
  echo [5/6] offsets skipped - use "verify.bat full" after a game update
)

echo [6/6] offline tests
call test.bat
if errorlevel 1 ( echo [VERIFY] FAIL: offline tests failed & exit /b 1 )

rem 负例：证明守门真的会红。DMM_SKIP_NEG 由 negtest 自己设置，防止"锁文件测试
rem 触发 verify、verify 又跑 negtest"的递归。
if defined DMM_SKIP_NEG (
  echo [neg] skipped (DMM_SKIP_NEG)
) else (
  if /i "%~1"=="full" ( call tools\negtest.bat full ) else ( call tools\negtest.bat )
  if errorlevel 1 ( echo [VERIFY] FAIL: negative tests failed & exit /b 1 )
)

echo.
echo [VERIFY] PASS
exit /b 0
