@echo off

rem 编译签名器到 build\obj（不污染根目录）

setlocal

cd /d "%~dp0.."

if not exist build\obj mkdir build\obj

call "%~dp0env.bat" >nul 2>&1

cl /nologo /O2 /MT /I src\core\ed25519 /Fo:build\obj\ /Fe:tools\sign.exe ^

   tools\signer.c ^

   src\core\ed25519\fe.c src\core\ed25519\ge.c src\core\ed25519\sc.c ^

   src\core\ed25519\sha512.c src\core\ed25519\keypair.c src\core\ed25519\sign.c ^

   src\core\ed25519\verify.c src\core\ed25519\add_scalar.c src\core\ed25519\key_exchange.c

if errorlevel 1 ( echo [FAIL] signer build failed & exit /b 1 )

echo [OK] tools\sign.exe

