#requires -Version 7.0

<#

encoding-check.ps1 - enforce the encoding / line-ending rules of this repo.



Rules (mirrors .editorconfig):

  src\**\*.cpp, src\**\*.h   UTF-8 with BOM, LF only

  *.bat, *.cmd               no BOM, CRLF only

  *.md, *.tsv, *.ps1         no BOM



Usage:

  pwsh -NoProfile -File tools\ps\encoding-check.ps1 [-RepoRoot <path>]



Exit codes: 0 pass / 1 violation / 2 bad argument

Note: PCRE only, ASCII output - safe inside cmd.exe console.

#>

[CmdletBinding()]

param(

    [string]$RepoRoot = (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))

)



Set-StrictMode -Version Latest

$ErrorActionPreference = 'Stop'



if (-not (Test-Path -LiteralPath $RepoRoot)) {

    Write-Output ("[ENC] FAIL: repo root not found: " + $RepoRoot)

    exit 2

}

$root = (Resolve-Path -LiteralPath $RepoRoot).Path

$root = $root.TrimEnd('\')



$utf8 = New-Object System.Text.UTF8Encoding($false, $true)

$problems = New-Object System.Collections.Generic.List[string]

$checked = 0



function Test-HasBom([byte[]]$b) {

    return ($b.Length -ge 3 -and $b[0] -eq 0xEF -and $b[1] -eq 0xBB -and $b[2] -eq 0xBF)

}



function Get-CrCount([byte[]]$b) {

    $n = 0

    foreach ($x in $b) { if ($x -eq 13) { $n++ } }

    return $n

}



function Get-BareLfCount([byte[]]$b) {

    $n = 0

    for ($i = 0; $i -lt $b.Length; $i++) {

        if ($b[$i] -eq 10 -and ($i -eq 0 -or $b[$i - 1] -ne 13)) { $n++ }

    }

    return $n

}



function Get-FilesByExt([string]$dir, [string[]]$exts, [switch]$recurse) {

    if (-not (Test-Path -LiteralPath $dir)) { return @() }

    return Get-ChildItem -LiteralPath $dir -File -Recurse:$recurse -ErrorAction SilentlyContinue |

           Where-Object { $exts -contains $_.Extension.ToLowerInvariant() }

}



# --- source: UTF-8 BOM + LF ------------------------------------------------

$srcFiles = @(Get-FilesByExt (Join-Path $root 'src') @('.cpp', '.h') -recurse)

foreach ($f in $srcFiles) {

    $checked++

    $b = [System.IO.File]::ReadAllBytes($f.FullName)

    $rel = $f.FullName.Substring($root.Length + 1)

    if (-not (Test-HasBom $b)) { $problems.Add($rel + ': missing UTF-8 BOM'); continue }

    $body = New-Object byte[] ($b.Length - 3)

    [Array]::Copy($b, 3, $body, 0, $body.Length)

    try { $null = $utf8.GetString($body) } catch { $problems.Add($rel + ': not valid UTF-8'); continue }

    $cr = Get-CrCount $body

    if ($cr -gt 0) { $problems.Add($rel + ': contains CR (expect LF only), count=' + $cr) }

}



# --- batch: no BOM + CRLF --------------------------------------------------

$batFiles = @(Get-FilesByExt $root @('.bat', '.cmd')) + @(Get-FilesByExt (Join-Path $root 'tools') @('.bat', '.cmd') -recurse)

foreach ($f in $batFiles) {

    $checked++

    $b = [System.IO.File]::ReadAllBytes($f.FullName)

    $rel = $f.FullName.Substring($root.Length + 1)

    if (Test-HasBom $b) { $problems.Add($rel + ': has BOM (cmd.exe will break on line 1)'); continue }

    $bare = Get-BareLfCount $b

    if ($bare -gt 0) { $problems.Add($rel + ': bare LF without CR, count=' + $bare + ' (expect CRLF)') }

}



# --- docs / scripts: no BOM ------------------------------------------------

$docFiles = @(Get-FilesByExt $root @('.md', '.tsv')) +

            @(Get-FilesByExt (Join-Path $root 'docs') @('.md', '.tsv') -recurse) +

            @(Get-FilesByExt (Join-Path $root 'tools') @('.ps1', '.md') -recurse)

foreach ($f in $docFiles) {

    $checked++

    $b = [System.IO.File]::ReadAllBytes($f.FullName)

    $rel = $f.FullName.Substring($root.Length + 1)

    if (Test-HasBom $b) { $problems.Add($rel + ': has BOM (expect plain UTF-8, no BOM)') }

}



# --- report ----------------------------------------------------------------

$summary = "src=" + $srcFiles.Count + " bat=" + $batFiles.Count + " doc=" + $docFiles.Count

if ($problems.Count -eq 0) {

    Write-Output ("[ENC] PASS  " + $summary + " total=" + $checked)

    exit 0

}

Write-Output ("[ENC] FAIL  " + $summary + " violations=" + $problems.Count)

$show = [Math]::Min($problems.Count, 25)

for ($i = 0; $i -lt $show; $i++) { Write-Output ("  - " + $problems[$i]) }

if ($problems.Count -gt $show) { Write-Output ("  ... and " + ($problems.Count - $show) + " more") }

exit 1

