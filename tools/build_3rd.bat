@echo off

setlocal

cd /d D:\RS_TFS\AA\SR_DMM

call tools\env.bat >nul 2>&1

for %%D in (build\o_zyc build\o_zyd build\o_sh) do if not exist %%D mkdir %%D

set ZD=D:\CC\zydis-4.1.1\zydis-4.1.1

set ZC=%ZD%\dependencies\zycore

set SH=D:\RS_TFS\AA\SR_DMM\third_party\safetyhook

set INC=/I "%ZD%\include" /I "%ZD%\src" /I "%ZC%\include" /I "%SH%\include" /I "%SH%\src"

set DEF=/DZYDIS_STATIC_BUILD /DZYCORE_STATIC_BUILD /D_CRT_SECURE_NO_WARNINGS /D_WIN32_WINNT=0x0601



cl /nologo /c /W0 /MT /O2 %DEF% %INC% /Fo:build\o_zyc\ "%ZC%\src\Zycore.c" "%ZC%\src\Allocator.c" "%ZC%\src\String.c" "%ZC%\src\Vector.c" "%ZC%\src\List.c" "%ZC%\src\Bitset.c" "%ZC%\src\Format.c" > tools\z1.log 2>&1

if errorlevel 1 ( echo FAIL_zycore & exit /b 1 )



cl /nologo /c /W0 /MT /O2 %DEF% %INC% /Fo:build\o_zyd\ "%ZD%\src\Decoder.c" "%ZD%\src\DecoderData.c" "%ZD%\src\Register.c" "%ZD%\src\Utils.c" "%ZD%\src\Zydis.c" "%ZD%\src\SharedData.c" "%ZD%\src\MetaInfo.c" "%ZD%\src\Mnemonic.c" "%ZD%\src\Segment.c" "%ZD%\src\String.c" > tools\z2.log 2>&1

if errorlevel 1 ( echo FAIL_zydis & exit /b 1 )



cl /nologo /c /W0 /MT /O2 /EHsc /std:c++latest %DEF% %INC% /Fo:build\o_sh\ "%SH%\src\allocator.cpp" "%SH%\src\inline_hook.cpp" "%SH%\src\utility.cpp" "%SH%\src\os.windows.cpp" > tools\z3.log 2>&1

if errorlevel 1 ( echo FAIL_sh & exit /b 1 )



echo ALL_OK

