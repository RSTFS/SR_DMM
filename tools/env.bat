@echo off

rem ---------------------------------------------------------------------------

rem tools\env.bat - the only place that knows this machine toolchain paths.

rem

rem Every repo script (build / test / regen / verify / pack) calls this instead

rem of hardcoding vcvars32 / ImGui / dump.cs locations. On a new machine either

rem edit the three defaults below or export DMM_VCVARS / DMM_IMGUI / DMM_DUMP

rem before calling the script.

rem

rem On success it leaves: MSVC 32-bit env on PATH, INCLUDE containing the

rem Windows SDK "um" dir, and DMM_VCVARS / DMM_IMGUI / DMM_DUMP resolved.

rem Exit code: 0 ready / 1 toolchain problem (the message says which).

rem ---------------------------------------------------------------------------



if not defined DMM_VCVARS set "DMM_VCVARS=D:\EF\VisualStudio\VC\Auxiliary\Build\vcvars32.bat"

if not defined DMM_IMGUI  set "DMM_IMGUI=D:\RS_TFS\AA\imgui-1.93.1"

if not defined DMM_DUMP   set "DMM_DUMP=D:\RS_TFS\AA\Dump\dmmdzz_dump"



if not exist "%DMM_VCVARS%" (

  echo [ENV] ERROR: vcvars32.bat not found

  echo [ENV]   DMM_VCVARS = %DMM_VCVARS%

  echo [ENV]   fix: set DMM_VCVARS=C:\path\to\VC\Auxiliary\Build\vcvars32.bat

  exit /b 1

)



call "%DMM_VCVARS%" >nul 2>&1

if errorlevel 1 (

  echo [ENV] ERROR: vcvars32.bat returned an error

  echo [ENV]   DMM_VCVARS = %DMM_VCVARS%

  exit /b 1

)



rem vcvars on this box (VS2026 preview) sometimes leaves WindowsSDK_IncludePath

rem empty, so INCLUDE ends up without the SDK "um" dir and cl cannot find

rem windows.h. Rebuild it from WindowsSdkDir and prepend if missing. Idempotent.

if not defined WindowsSDK_IncludePath set "WindowsSDK_IncludePath=%WindowsSdkDir%include\%WindowsSDKVersion%um;%WindowsSdkDir%include\%WindowsSDKVersion%ucrt;%WindowsSdkDir%include\%WindowsSDKVersion%shared;%WindowsSdkDir%include\%WindowsSDKVersion%winrt"

echo %INCLUDE%|find /i "\um" >nul||set "INCLUDE=%WindowsSDK_IncludePath%;%INCLUDE%"



where cl >nul 2>&1

if errorlevel 1 (

  echo [ENV] ERROR: cl.exe not on PATH after vcvars

  echo [ENV]   DMM_VCVARS = %DMM_VCVARS%

  exit /b 1

)

exit /b 0

