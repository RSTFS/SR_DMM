#requires -Version 7.0
<#
negtest.ps1 - negative tests: prove the guardrails actually fire.

A gate that never fires looks exactly like a gate that works. So every case here
runs twice: a control that must be green, then a deliberately broken copy that
must go red. If a control fails, the harness is broken; if a broken copy stays
green, the gate is dead. Both are reported as FAIL, with different wording.

Cases
  1  layout-hash lock   patch one feature default in a throwaway copy of src,
                        the offline tests must refuse to pass
  2  encoding gate      a file without BOM / a batch with bare LF must be
                        rejected by tools\ps\encoding-check.ps1
  3  artifact lock      (only with -Full) hold build\SR_DMM.exe open, verify.bat
                        must exit 2 instead of overwriting or pretending

Usage
  negtest.ps1          cases 1-2, about 20 s
  negtest.ps1 -Full    adds case 3, about 90 s (rebuilds the artifacts twice)

Exit codes: 0 every gate behaved / 1 a gate did not fire / 2 setup problem
Nothing here touches tracked files: cases 1-2 work on copies under %TEMP%.
#>
[CmdletBinding()]
param(
    [switch]$Full,
    [string]$RepoRoot = (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $RepoRoot)) {
    Write-Output ('[NEG] FAIL: repo root not found: ' + $RepoRoot)
    exit 2
}
$root = (Resolve-Path -LiteralPath $RepoRoot).Path.TrimEnd('\')
$script:failed = 0
$script:work = Join-Path $env:TEMP ('dmm_neg_' + (Get-Date -Format 'MMdd_HHmmss'))

function Say([string]$s) { Write-Output $s }

function Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) {
        Say ('  [ok]   ' + $name + $(if ($detail) { '   ' + $detail } else { '' }))
    } else {
        $script:failed++
        Say ('  [FAIL] ' + $name + $(if ($detail) { '   ' + $detail } else { '' }))
    }
}

# Run a cmd.exe command line, return exit code and merged output.
function Cmd([string]$cmdline) {
    $out = & cmd.exe /c $cmdline 2>&1 | ForEach-Object { $_.ToString() }
    $code = $LASTEXITCODE
    return [pscustomobject]@{ Code = $code; Out = ($out -join "`n") }
}

function WriteAsciiCrlf([string]$path, [string[]]$lines) {
    [System.IO.File]::WriteAllBytes($path, [System.Text.Encoding]::ASCII.GetBytes(($lines -join "`r`n") + "`r`n"))
}

# ---------------------------------------------------------------------------
# Case 1: layout-hash lock
# A throwaway copy of src + tests, built exactly like test.bat.
# ---------------------------------------------------------------------------
$runCmd = Join-Path $script:work 'run.cmd'

function Build-Throwaway([string]$tag) {
    $dir = Join-Path $script:work $tag
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Path $dir | Out-Null }
    # cd into the throwaway tree and use relative paths on purpose: /Fo:"dir\"
    # ends in a backslash, and the CRT turns that \" into an escaped quote, which
    # silently swallows the rest of the command line.
    $lines = @(
        '@echo off'
        'cd /d "%~1"'
        'if errorlevel 1 exit /b 3'
        ('call "' + $root + '\tools\env.bat"')
        'if errorlevel 1 exit /b 3'
        'if not exist obj mkdir obj'
        ('cl /nologo /utf-8 /MT /O2 /EHsc /W3 /WX /Fo:obj\ /D_WIN32_WINNT=0x0601 /D_CRT_SECURE_NO_WARNINGS ' +
         '/I src /I src\core /I src\shared /I src\dll ' +
         'tests\test_main.cpp src\dll\dm_mem.cpp src\dll\dm_ptr_state.cpp src\core\dm_diag.cpp ' +
         '/link /MACHINE:X86 /NODEFAULTLIB:OLDNAMES /SUBSYSTEM:CONSOLE /OUT:t.exe')
        'if errorlevel 1 exit /b 1'
        't.exe'
        'exit /b %errorlevel%'
    )
    WriteAsciiCrlf $runCmd $lines
    return (Cmd ('call "' + $runCmd + '" "' + $dir + '"'))
}

function New-Throwaway([string]$name) {
    $dir = Join-Path $script:work $name
    New-Item -ItemType Directory -Path $dir -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $root 'src') -Destination (Join-Path $dir 'src') -Recurse
    New-Item -ItemType Directory -Path (Join-Path $dir 'tests') -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $root 'tests\test_main.cpp') -Destination (Join-Path $dir 'tests\test_main.cpp')
    return $dir
}

function Test-Case1 {
    Say '[NEG] 1/2 layout-hash lock'
    # "did the tests run" is not the same as "did it compile": both a compile
    # error and an assertion failure return 1, so look for the banner.
    $ran = { param($r) $r.Out -match 'offline tests' }

    $null = New-Throwaway 'hash_control'
    $r1 = Build-Throwaway 'hash_control'
    if ($r1.Code -eq 3) { Say '  [FAIL] toolchain not ready, cannot run this case'; $script:failed++; return }
    if (-not (& $ran $r1)) { Say '  [FAIL] control copy does not compile'; Say ($r1.Out.Trim()); $script:failed++; return }
    Check 'control copy passes' (($r1.Code -eq 0) -and ($r1.Out -match '0 failed')) 'unmodified src must be green'

    # Perturb one feature default (9 -> 10, still inside 3..15 so the
    # compile-time range asserts stay happy). That moves DmmFeatureFingerprint,
    # therefore DmmLayoutHash, therefore the baseline locked in test_main.cpp.
    $patched = New-Throwaway 'hash_patched'
    $hdr = Join-Path $patched 'src\shared\dm_shared.h'
    $s = [System.IO.File]::ReadAllText($hdr, [System.Text.Encoding]::UTF8)
    $from = 'PC_OFF_MOVE, DMM_MOV_JUMP_VELOCITY, 0, 3, 15, 9, 0)'
    $to   = 'PC_OFF_MOVE, DMM_MOV_JUMP_VELOCITY, 0, 3, 15, 10, 0)'
    if (([regex]::Matches($s, [regex]::Escape($from))).Count -ne 1) {
        Say '  [FAIL] cannot patch the feature table (anchor not found once)'; $script:failed++; return
    }
    $s = $s.TrimStart([char]0xFEFF).Replace($from, $to)
    [System.IO.File]::WriteAllText($hdr, $s, (New-Object System.Text.UTF8Encoding($true)))
    $r2 = Build-Throwaway 'hash_patched'
    if (-not (& $ran $r2)) { Say '  [FAIL] patched copy does not compile - the assert was never reached'; Say ($r2.Out.Trim()); $script:failed++; return }
    $h = [regex]::Match($r2.Out, 'layout hash = (0x[0-9A-Fa-f]{8})')
    $got = $(if ($h.Success) { $h.Groups[1].Value } else { 'n/a' })
    $redForRightReason = ($r2.Code -ne 0) -and ($r2.Out -notmatch '0 failed') -and $h.Success -and ($r2.Out -match 'h == EXPECT_LAYOUT_HASH')
    Check 'changed default turns the tests red' $redForRightReason ('exit=' + $r2.Code + ' hash=' + $got + ' expect 0x2CC4F6D7')
}

# ---------------------------------------------------------------------------
# Case 2: encoding gate
# A synthetic repo root: one clean file must pass, then two violations must be
# reported by name.
# ---------------------------------------------------------------------------
function Test-Case2 {
    Say '[NEG] 2/2 encoding gate'
    $enc = Join-Path $script:work 'enc'
    New-Item -ItemType Directory -Path (Join-Path $enc 'src') -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $enc 'tools') -Force | Out-Null
    $bom = [byte[]](0xEF, 0xBB, 0xBF)
    $body = [System.Text.Encoding]::UTF8.GetBytes("// clean file, BOM + LF`n")
    [System.IO.File]::WriteAllBytes((Join-Path $enc 'src\good.cpp'), ($bom + $body))
    $check = Join-Path $root 'tools\ps\encoding-check.ps1'
    $r1 = Cmd ('pwsh -NoProfile -NoLogo -ExecutionPolicy Bypass -File "' + $check + '" -RepoRoot "' + $enc + '"')
    Check 'clean root passes' (($r1.Code -eq 0) -and ($r1.Out -match '\[ENC\] PASS')) ('exit=' + $r1.Code)

    # violation A: source without BOM.  violation B: batch with bare LF.
    [System.IO.File]::WriteAllBytes((Join-Path $enc 'src\bad.cpp'), [System.Text.Encoding]::UTF8.GetBytes("// no bom`n"))
    [System.IO.File]::WriteAllBytes((Join-Path $enc 'tools\bad.bat'), [System.Text.Encoding]::ASCII.GetBytes("@echo off`necho no crlf`n"))
    $r2 = Cmd ('pwsh -NoProfile -NoLogo -ExecutionPolicy Bypass -File "' + $check + '" -RepoRoot "' + $enc + '"')
    Check 'source without BOM is rejected' (($r2.Code -eq 1) -and ($r2.Out -match 'bad\.cpp: missing UTF-8 BOM')) ('exit=' + $r2.Code)
    Check 'batch with bare LF is rejected' (($r2.Code -eq 1) -and ($r2.Out -match 'bad\.bat: bare LF')) ('exit=' + $r2.Code)
}

# ---------------------------------------------------------------------------
# Case 3 (-Full): locked artifact must make verify fail with exit 2
# ---------------------------------------------------------------------------
function Test-Case3 {
    Say '[NEG] 3/3 locked artifact'
    $exe = Join-Path $root 'build\SR_DMM.exe'
    if (-not (Test-Path -LiteralPath $exe)) {
        Say '  [FAIL] build\SR_DMM.exe missing, run build.bat first'; $script:failed++; return
    }
    $saved = $env:DMM_SKIP_NEG
    $env:DMM_SKIP_NEG = '1'   # the inner verify must not recurse into this suite
    $handle = $null
    try {
        $handle = [System.IO.File]::Open($exe, [System.IO.FileMode]::Open, [System.IO.FileAccess]::ReadWrite, [System.IO.FileShare]::None)
        $r = Cmd ('cd /d "' + $root + '" && verify.bat')
    } finally {
        if ($handle) { $handle.Dispose() }
        if ($null -eq $saved) { Remove-Item Env:\DMM_SKIP_NEG -ErrorAction SilentlyContinue }
        else { $env:DMM_SKIP_NEG = $saved }
    }
    Check 'locked exe makes verify exit 2' (($r.Code -eq 2) -and ($r.Out -match 'SR_DMM_ui\.exe')) ('exit=' + $r.Code)

    Remove-Item -LiteralPath (Join-Path $root 'build\SR_DMM_ui.exe') -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath (Join-Path $root 'build\SR_DMM_next.dll') -ErrorAction SilentlyContinue
    $b = Cmd ('cd /d "' + $root + '" && build.bat')
    $dll = Join-Path $root 'build\SR_DMM.dll'
    Check 'artifacts restored afterwards' (($b.Code -eq 0) -and (Test-Path -LiteralPath $exe) -and (Test-Path -LiteralPath $dll)) ('exit=' + $b.Code)
}

# ---------------------------------------------------------------------------
if (Test-Path -LiteralPath $script:work) { Remove-Item -LiteralPath $script:work -Recurse -Force }
New-Item -ItemType Directory -Path $script:work -Force | Out-Null

try {
    Test-Case1
    Test-Case2
    if ($Full) { Test-Case3 } else { Say '[NEG] 3/3 locked artifact - skipped, use "negtest.bat full"' }
} finally {
    Remove-Item -LiteralPath $script:work -Recurse -Force -ErrorAction SilentlyContinue
}

Say ''
if ($script:failed -eq 0) {
    Say '[NEG] PASS - every gate fired when it was supposed to'
    exit 0
}
Say ('[NEG] FAIL - ' + $script:failed + ' check(s) did not behave')
exit 1
