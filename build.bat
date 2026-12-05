@echo off

setlocal

cd /d "%~dp0"

if not exist build mkdir build

if not exist build\obj mkdir build\obj

rem 工具链路径集中在 tools\env.bat（vcvars32 / INCLUDE 兜底都在里面），换机器只改那一处

python "%~dp0tools\check_hook_rva.py"

if errorlevel 1 ( echo [FAIL] hook RVA guard failed & exit /b 1 )

if exist "%~dp0..\Dump\dmmdzz_dump\il2cpp_out\dump.cs" (

  python "%~dp0tools\gen_offsets.py" > build\offsets_report.txt 2>&1

  findstr /C:"[MISS] 0 /" build\offsets_report.txt >nul && echo [OFFSETS] ok (15/15) || echo [OFFSETS] WARN \u89c1 build\offsets_report.txt

) else ( echo [OFFSETS] SKIP \u65e0 dump.cs )

if exist "%~dp0..\Dump\dmmdzz_dump\il2cpp_out\dump.cs" (
  python "%~dp0tools\gen_manifest.py" --out build\SR_DMM.manifest --game-version dev >nul 2>&1
  if exist build\SR_DMM.manifest ( echo [MANIFEST] ok ) else ( echo [MANIFEST] WARN �߲������� )
) else ( echo [MANIFEST] SKIP �� dump.cs )
python "%~dp0tools\check_wiring.py"

if errorlevel 1 ( echo [FAIL] GUI/DLL wiring check failed & exit /b 1 )

rem ---- 偏移真值门禁（可选）：本地存在 Dump 工具链时才校验，干净克隆不做硬拦截 ----

if exist "%~dp0..\Dump\dmmdzz_dump\tools\verify_offsets.py" (

  python "%~dp0..\Dump\dmmdzz_dump\tools\verify_offsets.py" "%~dp0..\Dump\dmmdzz_dump\il2cpp_out\dump.cs" >nul 2>&1

  if errorlevel 1 ( echo [FAIL] verify_offsets: dump mismatch & exit /b 1 )

) else ( echo [SKIP] Dump 工具链不在，跳过偏移对账 )

if not exist build\o_sh\inline_hook.obj call "%~dp0tools\build_3rd.bat"

call "%~dp0tools\env.bat"

rem ---- 仅当后端=SafetyHook(2) 时才链接 Zydis/SafetyHook，否则 DLL 体积小一半 ----

set "SHOBJ="

findstr /C:"DMM_HOOK_BACKEND 2" src\dll\hook_engine.h >nul 2>&1 && set "SHOBJ=build\o_zyc\*.obj build\o_zyd\*.obj build\o_sh\*.obj"

if defined SHOBJ if not exist build\o_sh\inline_hook.obj call "%~dp0tools\build_3rd.bat"

rem ---- vendored MinHook (编译源码，不用预编译 lib) ----

cl /nologo /c /W0 /MT /O2 /I third_party\minhook\include /I third_party\safetyhook\include /I "D:\CC\zydis-4.1.1\zydis-4.1.1\include" /I "D:\CC\zydis-4.1.1\zydis-4.1.1\dependencies\zycore\include" /I third_party\minhook\src /Fo:build\obj\ third_party\minhook\src\buffer.c third_party\minhook\src\hook.c third_party\minhook\src\trampoline.c third_party\minhook\src\hde\hde32.c third_party\minhook\src\hde\hde64.c >nul 2>&1

if errorlevel 1 ( echo [FAIL] minhook build failed & exit /b 1 )



rem ---- vendored Ed25519 (third-party, compiled with /W0) ----



cl /nologo /c /W0 /MT /O2 /I src\core\ed25519 /Fo:build\obj\ src\core\ed25519\add_scalar.c src\core\ed25519\fe.c src\core\ed25519\ge.c src\core\ed25519\key_exchange.c src\core\ed25519\keypair.c src\core\ed25519\sc.c src\core\ed25519\seed.c src\core\ed25519\sha512.c src\core\ed25519\sign.c src\core\ed25519\verify.c >nul 2>&1



if errorlevel 1 ( echo [FAIL] ed25519 build failed & exit /b 1 )



if errorlevel 1 ( echo [FAIL] toolchain not ready, see [ENV] above & exit /b 1 )

if not exist "%DMM_IMGUI%\imgui.cpp" ( echo [FAIL] ImGui not found: %DMM_IMGUI% & exit /b 1 )

set "IMGUI=%DMM_IMGUI%"



rem _CRT_SECURE_NO_WARNINGS: log/format paths intentionally use the truncated

rem _snprintf / _vsnprintf; the _s variants __fastfail on bad args, which would

rem kill the injected game process. Reason documented in src/core/dm_diag.cpp.



cl /nologo /utf-8 /LD /MT /O2 /EHsc /W3 /WX /Zc:__cplusplus /std:c++latest /Fo:build\obj\ /D_WIN32_WINNT=0x0601 /D_CRT_SECURE_NO_WARNINGS /I src /I src\core /I src\shared /I third_party\minhook\include /I third_party\safetyhook\include /I "D:\CC\zydis-4.1.1\zydis-4.1.1\include" /I "D:\CC\zydis-4.1.1\zydis-4.1.1\dependencies\zycore\include" src\dll\dm_host.cpp src\dll\dm_bridge.cpp  src\dll\dm_hook.cpp src\dll\dm_feature.cpp src\dll\dm_feature_io.cpp src\dll\dm_patch.cpp src\dll\hook_engine.cpp src\dll\dm_hooktab.cpp src\dll\dm_journal.cpp src\dll\dm_manifest.cpp src\dll\dm_gate.cpp src\dll\dm_gate_logic.cpp src\dll\dm_ldis.cpp src\dll\dm_ptr_state.cpp src\dll\dm_mem.cpp src\dll\dm_discover.cpp src\dll\dm_field.cpp src\dll\dm_probe.cpp src\dll\dm_dump.cpp  src\dll\dm_il2cpp.cpp   src\core\dm_diag.cpp src\core\dm_crc.cpp src\core\dm_guard.cpp src\core\dm_license.cpp src\core\dm_hwid.cpp src\core\dm_ed25519.cpp /link /MACHINE:X86 /NODEFAULTLIB:OLDNAMES  build\obj\add_scalar.obj build\obj\fe.obj build\obj\ge.obj build\obj\key_exchange.obj build\obj\keypair.obj build\obj\sc.obj build\obj\seed.obj build\obj\sha512.obj build\obj\sign.obj build\obj\verify.obj %SHOBJ% /OUT:build\SR_DMM.dll.tmp /PDB:build\SR_DMM.pdb build\obj\buffer.obj build\obj\hook.obj build\obj\trampoline.obj build\obj\hde32.obj build\obj\hde64.obj user32.lib

if errorlevel 1 goto fail



cl /nologo /utf-8 /MT /O2 /EHsc /W3 /WX /Zc:__cplusplus /std:c++latest /Fo:build\obj\ /D_WIN32_WINNT=0x0601 /D_CRT_SECURE_NO_WARNINGS /I src /I src\shared /I "%IMGUI%" /I "%IMGUI%\backends" src\gui\SR_DMM.cpp src\core\dm_license.cpp src\core\dm_hwid.cpp src\core\dm_ed25519.cpp src\core\dm_diag.cpp src\core\dm_crc.cpp src\core\dm_guard.cpp "%IMGUI%\imgui.cpp" "%IMGUI%\imgui_draw.cpp" "%IMGUI%\imgui_tables.cpp" "%IMGUI%\imgui_widgets.cpp" "%IMGUI%\backends\imgui_impl_win32.cpp" "%IMGUI%\backends\imgui_impl_dx9.cpp" /link /MACHINE:X86 /NODEFAULTLIB:OLDNAMES /SUBSYSTEM:WINDOWS  build\obj\add_scalar.obj build\obj\fe.obj build\obj\ge.obj build\obj\key_exchange.obj build\obj\keypair.obj build\obj\sc.obj build\obj\seed.obj build\obj\sha512.obj build\obj\sign.obj build\obj\verify.obj %SHOBJ% /OUT:build\SR_DMM.exe.tmp d3d9.lib user32.lib gdi32.lib comctl32.lib psapi.lib shell32.lib advapi32.lib dxguid.lib

if errorlevel 1 goto fail



rem 替换 EXE（被占用时输出备用名）

del /f /q build\SR_DMM.exe >nul 2>&1

if exist "build\SR_DMM.exe" goto exe_next

move /y build\SR_DMM.exe.tmp build\SR_DMM.exe >nul

if not exist "build\SR_DMM.exe" ( echo [FAIL] move failed: build\SR_DMM.exe.tmp to build\SR_DMM.exe & exit /b 1 )

echo [OK] build\SR_DMM.exe

goto dll_step



:exe_next

move /y build\SR_DMM.exe.tmp build\SR_DMM_ui.exe >nul

if not exist "build\SR_DMM_ui.exe" ( echo [FAIL] move failed: build\SR_DMM.exe.tmp to build\SR_DMM_ui.exe & exit /b 1 )

echo [!] SR_DMM.exe 被占用（程序在跑），已输出 build\SR_DMM_ui.exe



:dll_step

rem 替换 DLL（被占用时输出备用名）

del /f /q build\SR_DMM.dll >nul 2>&1

if exist "build\SR_DMM.dll" goto dll_next

move /y build\SR_DMM.dll.tmp build\SR_DMM.dll >nul

if not exist "build\SR_DMM.dll" ( echo [FAIL] move failed: build\SR_DMM.dll.tmp to build\SR_DMM.dll & exit /b 1 )

echo [OK] build\SR_DMM.dll

goto done



:dll_next

move /y build\SR_DMM.dll.tmp build\SR_DMM_next.dll >nul

if not exist "build\SR_DMM_next.dll" ( echo [FAIL] move failed: build\SR_DMM.dll.tmp to build\SR_DMM_next.dll & exit /b 1 )

echo [!] SR_DMM.dll 被占用（游戏在跑），已输出 build\SR_DMM_next.dll



rem ---- 生成代码段校验值 ----



"%~dp0tools\sign.exe" build\SR_DMM.exe build\SR_DMM.dll







del /f /q build\SR_DMM_ui.exe >nul 2>&1

rem 同步布局哈希基线（仅在不一致时改写）



if exist build\SR_DMM.exe echo [HASH] layout hash 已内置校验



:done

rem ---- 生成代码段校验值 ----

if exist build\SR_DMM.exe "%~dp0tools\sign.exe" build\SR_DMM.exe build\SR_DMM.dll



if errorlevel 1 ( echo [FAIL] 签名失败 & exit /b 1 )

exit /b 0



:fail

echo [FAIL] build error

exit /b 1



rem 随包附带验签库



if exist "..\ed25519-master\ed25519_32.dll" copy /Y "..\ed25519-master\ed25519_32.dll" build\ed25519_32.dll >nul



rem 生成代码段校验值



"%~dp0tools\sign.exe" build\SR_DMM.exe build\SR_DMM.dll



