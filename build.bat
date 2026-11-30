@echo off
setlocal
cd /d "%~dp0"
if not exist build mkdir build
if not exist build\obj mkdir build\obj
set IMGUI=D:\RS_TFS\AA\imgui-1.93.1
call "D:\EF\VisualStudio\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1

rem vcvars on this box (VS2026 preview) sometimes leaves WindowsSDK_IncludePath empty,
rem so INCLUDE ends up without the SDK "um" dir and cl cannot find windows.h.
rem Rebuild it from WindowsSdkDir and prepend if missing. Idempotent.
if not defined WindowsSDK_IncludePath set "WindowsSDK_IncludePath=%WindowsSdkDir%include\%WindowsSDKVersion%um;%WindowsSdkDir%include\%WindowsSDKVersion%ucrt;%WindowsSdkDir%include\%WindowsSDKVersion%shared;%WindowsSdkDir%include\%WindowsSDKVersion%winrt"
echo %INCLUDE%|find /i "\um" >nul||set "INCLUDE=%WindowsSDK_IncludePath%;%INCLUDE%"

rem _CRT_SECURE_NO_WARNINGS: log/format paths intentionally use the truncated
rem _snprintf / _vsnprintf; the _s variants __fastfail on bad args, which would
rem kill the injected game process. Reason documented in src/core/dm_diag.cpp.

cl /nologo /utf-8 /LD /MT /O2 /EHsc /W3 /WX /Fo:build\obj\ /D_WIN32_WINNT=0x0601 /D_CRT_SECURE_NO_WARNINGS /I src /I src\core /I src\shared src\dll\dm_entry.cpp src\dll\dm_bridge.cpp src\dll\dm_probe.cpp src\dll\dm_hook.cpp src\dll\dm_feature.cpp src\dll\dm_ptr_state.cpp src\dll\dm_mem.cpp src\dll\dm_discover.cpp src\dll\dm_field.cpp src\dll\dm_dump.cpp src\dll\dm_il2cpp.cpp src\dll\dm_fieldmap.cpp src\dll\dm_motion.cpp src\core\dm_diag.cpp /link /MACHINE:X86 /NODEFAULTLIB:OLDNAMES /OUT:build\SR_DMM.dll.tmp /PDB:build\SR_DMM.pdb user32.lib
if errorlevel 1 goto fail

cl /nologo /utf-8 /MT /O2 /EHsc /W3 /WX /Fo:build\obj\ /D_WIN32_WINNT=0x0601 /D_CRT_SECURE_NO_WARNINGS /I src /I src\shared /I "%IMGUI%" /I "%IMGUI%\backends" src\gui\SR_DMM.cpp "%IMGUI%\imgui.cpp" "%IMGUI%\imgui_draw.cpp" "%IMGUI%\imgui_tables.cpp" "%IMGUI%\imgui_widgets.cpp" "%IMGUI%\backends\imgui_impl_win32.cpp" "%IMGUI%\backends\imgui_impl_dx9.cpp" /link /MACHINE:X86 /NODEFAULTLIB:OLDNAMES /SUBSYSTEM:WINDOWS /OUT:build\SR_DMM.exe.tmp d3d9.lib user32.lib gdi32.lib comctl32.lib psapi.lib shell32.lib advapi32.lib dxguid.lib
if errorlevel 1 goto fail

rem 替换 EXE（被占用时输出备用名）
del /f /q build\SR_DMM.exe >nul 2>&1
if exist "build\SR_DMM.exe" goto exe_next
move /y build\SR_DMM.exe.tmp build\SR_DMM.exe >nul
echo [OK] build\SR_DMM.exe
goto dll_step

:exe_next
move /y build\SR_DMM.exe.tmp build\SR_DMM_ui.exe >nul
echo [!] SR_DMM.exe 被占用（程序在跑），已输出 build\SR_DMM_ui.exe

:dll_step
rem 替换 DLL（被占用时输出备用名）
del /f /q build\SR_DMM.dll >nul 2>&1
if exist "build\SR_DMM.dll" goto dll_next
move /y build\SR_DMM.dll.tmp build\SR_DMM.dll >nul
echo [OK] build\SR_DMM.dll
goto done

:dll_next
move /y build\SR_DMM.dll.tmp build\SR_DMM_next.dll >nul
echo [!] SR_DMM.dll 被占用（游戏在跑），已输出 build\SR_DMM_next.dll

:done
exit /b 0

:fail
echo [FAIL] build error
exit /b 1
